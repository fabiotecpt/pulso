// O túnel de um Mostrador: um Durable Object por chave (pelo hash dela).
//
// Guarda o WebSocket que o Mostrador abriu e leva-lhe os pedidos do browser,
// um de cada vez, com uma fila curta. Não guarda dados: a resposta passa aos
// pedaços, tal como chega. O envelope é o da documentação da ligacao_remota
// (18): cada mensagem é binária, com o tipo (1 byte) e o id (4, big endian).
// A seguir ao associado (o 11) vai sempre a validade da subscrição (o 15).
//
// Usa a hibernação dos WebSockets: parado, o objeto dorme e não custa nada. O
// ping de 30 em 30 s do Mostrador é a mensagem de texto "p", e a resposta "o"
// dá-a o runtime sem o acordar, guardando a hora. É por essa hora que se sabe
// se o Mostrador ainda lá está: o ping do protocolo respondia-o a borda da
// Cloudflare, e um Mostrador sem energia continuava "Ligado".

import { DurableObject } from "cloudflare:workers";
import { respostaJson } from "./util.js";

const PEDIDO = 0x01, INICIO = 0x02, PEDACO = 0x03, FIM = 0x04, INTERROMPIDA = 0x05;
const NAO_ASSOCIADO = 0x10, ASSOCIADO = 0x11, CODIGO = 0x12, REMOVIDO = 0x13, DESATIVADO = 0x14;
const SUBSCRICAO = 0x15;

const LIMITE_DO_INICIO_MS = 20000;      // até o Mostrador começar a responder
const LIMITE_ENTRE_PEDACOS_MS = 30000;  // entre dois pedaços da mesma resposta
const A_ESPERA_NO_MAXIMO = 3;           // além do que está a correr: o resto leva 429
const SEM_PING_MS = 75000;              // dois pings perdidos e uma folga, como no Mostrador

// O que o browser pode receber do Mostrador. Outro tipo vai como binário para
// descarregar: nada do que vem do aparelho corre nesta origem.
const TIPOS_ACEITES = ["application/json", "text/plain", "text/csv", "application/octet-stream"];

function etiqueta(tipo, id, conteudo = new Uint8Array(0)) {
  const m = new Uint8Array(5 + conteudo.length);
  m[0] = tipo;
  new DataView(m.buffer).setUint32(1, id >>> 0);
  m.set(conteudo, 5);
  return m;
}

// A validade da subscrição (o último segundo em que vale, em UTC; 0, sem),
// que segue sempre o associado. O Worker já a leu na mesma consulta.
function subscricao(segundos) {
  const conteudo = new Uint8Array(8);
  new DataView(conteudo.buffer).setBigInt64(0, BigInt(Math.max(0, Math.floor(Number(segundos) || 0))));
  return etiqueta(SUBSCRICAO, 0, conteudo);
}

function textos(bytes) {
  return new TextDecoder().decode(bytes).split("\0");
}

export class Tunel extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.pendentes = new Map();   // id -> função(tipo, conteudo)
    this.proximoId = 1;
    this.aCorrer = false;
    this.fila = [];               // quem espera pela vez
    ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair("p", "o"));
  }

  // Só os abertos: um que se fechou daqui (substituído, ou dado por morto)
  // fica na lista até o runtime o largar.
  socket() {
    const s = this.ctx.getWebSockets().filter((w) => w.readyState === WebSocket.OPEN);
    return s.length > 0 ? s[s.length - 1] : null;
  }

  // A última resposta a um ping, ou a abertura, se ainda não houve nenhum.
  ultimoContacto(ws) {
    const t = this.ctx.getWebSocketAutoResponseTimestamp(ws);
    return t ? t.getTime() : (ws.deserializeAttachment()?.desde ?? Date.now());
  }

  // Sem pings há mais de 75 s: o Mostrador perdeu a energia ou a rede, e
  // ninguém fechou a ligação. Fecha-se daqui, e o último contacto é o do
  // último ping. A marca no anexo impede o fim tardio de reescrever a hora.
  async estado() {
    const s = this.socket();
    if (s && Date.now() - this.ultimoContacto(s) > SEM_PING_MS) {
      const visto = this.ultimoContacto(s);
      const a = s.deserializeAttachment();
      s.serializeAttachment({ ...a, morto: true });
      try { s.close(1001, "sem ping"); } catch {}
      this.falharPendentes();
      if (a) {
        await this.env.BD.batch([
          this.env.BD.prepare("DELETE FROM codigos_ecra WHERE hash_chave = ?").bind(a.hash),
          this.env.BD.prepare("UPDATE dispositivos SET visto_em = ? WHERE hash_chave = ?").bind(visto, a.hash),
        ]);
      }
      return respostaJson(200, { ligado: false, desde: null, versao: a?.versao ?? null });
    }
    const a = s ? s.deserializeAttachment() : null;
    return respostaJson(200, { ligado: s !== null, desde: a?.desde ?? null, versao: a?.versao ?? null });
  }

  async fetch(pedido) {
    const caminho = new URL(pedido.url).pathname;
    if (caminho === "/ligar") return this.ligar(pedido);
    if (caminho === "/pedido") return this.encaminhar(pedido);
    if (caminho === "/estado") return this.estado();
    if (caminho === "/associado") return this.avisar(ASSOCIADO, pedido.headers.get("X-Subscricao"));
    if (caminho === "/removido") return this.avisar(REMOVIDO);
    return respostaJson(404, { erro: "caminho desconhecido" });
  }

  // O Mostrador chega (o Worker já conferiu a chave e diz a situação dela).
  async ligar(pedido) {
    const hash = pedido.headers.get("X-Hash");
    const versao = pedido.headers.get("X-Versao") || null;
    const serie = pedido.headers.get("X-Serie") || null;
    const situacao = pedido.headers.get("X-Situacao");

    // Um túnel por chave: o anterior, se ficou meio aberto, sai.
    for (const antigo of this.ctx.getWebSockets()) {
      try { antigo.serializeAttachment({ ...antigo.deserializeAttachment(), morto: true }); } catch {}
      try { antigo.close(1000, "substituído por uma ligação nova"); } catch {}
    }
    this.falharPendentes();
    await this.env.BD.prepare("DELETE FROM codigos_ecra WHERE hash_chave = ?").bind(hash).run();

    const [cliente, servidor] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(servidor);
    servidor.serializeAttachment({ hash, versao, serie, desde: Date.now() });

    // Removida: diz-se, e fica-se à espera de que o Mostrador feche. Fechar
    // daqui faria um firmware antigo, que não conhece o 13, religar de 5 em 5 s.
    const tipo = situacao === "associado" ? ASSOCIADO : situacao === "removido" ? REMOVIDO : NAO_ASSOCIADO;
    servidor.send(etiqueta(tipo, 0));
    if (tipo === ASSOCIADO) servidor.send(subscricao(pedido.headers.get("X-Subscricao")));
    return new Response(null, { status: 101, webSocket: cliente });
  }

  avisar(tipo, segundosDaSubscricao = null) {
    const s = this.socket();
    if (s) {
      try {
        s.send(etiqueta(tipo, 0));
        if (tipo === ASSOCIADO) s.send(subscricao(segundosDaSubscricao));
      } catch {}
    }
    return respostaJson(200, { avisado: s !== null });
  }

  async webSocketMessage(ws, mensagem) {
    if (typeof mensagem === "string") return;   // não faz parte do protocolo
    const m = new Uint8Array(mensagem);
    if (m.length < 5) return;
    const tipo = m[0];
    const id = new DataView(m.buffer, m.byteOffset).getUint32(1);
    const conteudo = m.subarray(5);

    if (tipo === CODIGO) {
      if (conteudo.length < 10) return;
      const validadeS = new DataView(conteudo.buffer, conteudo.byteOffset).getUint32(0);
      const codigo = new TextDecoder().decode(conteudo.subarray(4, 10));
      if (!/^[A-HJKMNP-Z2346-9]{6}$/.test(codigo)) return;
      const a = ws.deserializeAttachment();
      const expira = Date.now() + Math.min(validadeS, 3600) * 1000;
      await this.env.BD.batch([
        this.env.BD.prepare("DELETE FROM codigos_ecra WHERE hash_chave = ?").bind(a.hash),
        this.env.BD.prepare(
          "INSERT OR REPLACE INTO codigos_ecra (codigo, hash_chave, versao, expira_em, numero_de_serie) VALUES (?, ?, ?, ?, ?)",
        ).bind(codigo, a.hash, a.versao, expira, a.serie ?? null),
      ]);
      return;
    }

    // Desativada em casa: a chave já não existe no Mostrador. O dispositivo
    // passa a removido, como se o dono o tivesse removido no site, para a conta
    // não ficar com um cartão morto; a chave, se voltasse, receberia o 13.
    if (tipo === DESATIVADO) {
      const a = ws.deserializeAttachment();
      await this.env.BD.batch([
        this.env.BD.prepare(
          "UPDATE dispositivos SET estado = 'removido', removido_em = ? WHERE hash_chave = ? AND estado = 'associado'",
        ).bind(Date.now(), a.hash),
        this.env.BD.prepare("DELETE FROM codigos_ecra WHERE hash_chave = ?").bind(a.hash),
      ]);
      return;
    }
    this.pendentes.get(id)?.(tipo, conteudo);
  }

  async webSocketClose(ws, codigo) {
    await this.caiu(ws);
    try { ws.close(codigo === 1005 ? 1000 : codigo, "fechado"); } catch {}
  }

  async webSocketError(ws) {
    await this.caiu(ws);
  }

  // O fim de uma ligação substituída, ou já dada por morta, pode chegar muito
  // depois (uns 16 min, quando o Mostrador cai sem fechar): não mexe em nada,
  // porque a base já é da ligação nova, ou já tem a hora certa.
  async caiu(ws) {
    const a = ws.deserializeAttachment();
    if (!a || a.morto) return;
    const atual = this.socket();
    if (atual !== null && atual !== ws) return;
    this.falharPendentes();
    await this.env.BD.batch([
      this.env.BD.prepare("DELETE FROM codigos_ecra WHERE hash_chave = ?").bind(a.hash),
      this.env.BD.prepare("UPDATE dispositivos SET visto_em = ? WHERE hash_chave = ?").bind(Date.now(), a.hash),
    ]);
  }

  falharPendentes() {
    for (const f of [...this.pendentes.values()]) f(INTERROMPIDA, new Uint8Array(0));
  }

  // Um pedido de cada vez: o Mostrador também só atende um, e o que esgota a
  // RAM dele são as rajadas.
  async esperarVez() {
    if (!this.aCorrer) {
      this.aCorrer = true;
      return true;
    }
    if (this.fila.length >= A_ESPERA_NO_MAXIMO) return false;
    await new Promise((r) => this.fila.push(r));
    return true;
  }

  libertarVez() {
    const seguinte = this.fila.shift();
    if (seguinte) seguinte();
    else this.aCorrer = false;
  }

  async encaminhar(pedido) {
    const caminho = pedido.headers.get("X-Caminho");
    if (!this.socket()) return respostaJson(503, { erro: "o Mostrador não está ligado" });
    if (!(await this.esperarVez())) {
      return respostaJson(429, { erro: "pedidos demais a este Mostrador; tente daqui a pouco" });
    }
    const ws = this.socket();
    if (!ws) {
      this.libertarVez();
      return respostaJson(503, { erro: "o Mostrador não está ligado" });
    }

    const id = this.proximoId;
    this.proximoId = (this.proximoId % 0xffffffff) + 1;

    return new Promise((responder) => {
      let controlador = null;
      let acabou = false;
      let relogio = null;

      const acabar = () => {
        if (acabou) return;
        acabou = true;
        clearTimeout(relogio);
        this.pendentes.delete(id);
        this.libertarVez();
      };
      const armar = (ms, aoExpirar) => {
        clearTimeout(relogio);
        relogio = setTimeout(aoExpirar, ms);
      };

      armar(LIMITE_DO_INICIO_MS, () => {
        acabar();
        responder(respostaJson(504, { erro: "o Mostrador não respondeu a tempo" }));
      });

      this.pendentes.set(id, (tipo, conteudo) => {
        if (acabou) return;
        if (tipo === INICIO && controlador === null) {
          const v = new DataView(conteudo.buffer, conteudo.byteOffset, conteudo.length);
          const codigo = v.getUint16(0);
          const [tipoMime, ficheiro] = textos(conteudo.subarray(10));
          const corpo = new ReadableStream({
            start: (c) => { controlador = c; },
            cancel: () => acabar(),
          });
          const base = (tipoMime || "").split(";")[0].trim().toLowerCase();
          const cabecalhos = {
            "Content-Type": TIPOS_ACEITES.includes(base) ? tipoMime : "application/octet-stream",
            "Content-Security-Policy": "default-src 'none'; sandbox",
            "X-Content-Type-Options": "nosniff",
            "Cache-Control": "no-store",
          };
          if (ficheiro) {
            const nome = ficheiro.replace(/[^A-Za-z0-9._-]/g, "_").slice(0, 100);
            cabecalhos["Content-Disposition"] = `attachment; filename="${nome}"`;
          }
          responder(new Response(corpo, { status: codigo >= 200 && codigo <= 599 ? codigo : 502, headers: cabecalhos }));
          armar(LIMITE_ENTRE_PEDACOS_MS, () => {
            controlador.error(new Error("o Mostrador parou a meio"));
            acabar();
          });
        } else if (tipo === PEDACO && controlador) {
          controlador.enqueue(conteudo.slice());
          armar(LIMITE_ENTRE_PEDACOS_MS, () => {
            controlador.error(new Error("o Mostrador parou a meio"));
            acabar();
          });
        } else if (tipo === FIM) {
          if (controlador) controlador.close();
          else responder(respostaJson(502, { erro: "resposta vazia" }));
          acabar();
        } else if (tipo === INTERROMPIDA) {
          if (controlador) controlador.error(new Error("a resposta não chegou inteira"));
          else responder(respostaJson(502, { erro: "a ligação ao Mostrador caiu" }));
          acabar();
        }
      });

      try {
        const endereco = new TextEncoder().encode("G" + caminho + "\0");
        ws.send(etiqueta(PEDIDO, id, endereco));
      } catch {
        acabar();
        responder(respostaJson(503, { erro: "o Mostrador não está ligado" }));
      }
    });
  }
}
