// O Worker do Pulso: as páginas, as contas e a porta do túnel.
//
//   /tunel              o Mostrador liga-se aqui (wss://), com a chave no Bearer
//   /entrar, /criar     a entrada e a criação da conta (com o código do ecrã)
//   /codigo, /reenviar  o código que chegou por email
//   /conta              os dispositivos, as sessões e o email
//   /d/<id>/            a página do dispositivo
//   /d/<id>/api/...     as rotas do Mostrador, pelo túnel (só GET)
//
// O porquê de cada escolha: documentação da ligacao_remota (18), o servidor.

import { Tunel } from "./tunel.js";
import { enviarCodigo } from "./email.js";
import { paginaCodigo, paginaConta, paginaCriar, paginaDispositivo, paginaEntrar, paginaErro } from "./paginas.js";
import {
  COOKIE_DA_SESSAO, COOKIE_DO_PEDIDO, DIA, HORA, MINUTO,
  aleatorio, aparelhoDe, cabecalhosDaPagina, codigoDeSeisAlgarismos, cookie, dentroDoLimite, idCurto, ipDe,
  lerCookie, lerFormulario, normalizarEmail, origemValida, redirecionar, respostaJson, sha256, voltaValida,
} from "./util.js";

export { Tunel };

const DURACAO_DA_SESSAO = 30 * DIA;
const VALIDADE_DO_CODIGO = 10 * MINUTO;
const ESPERA_PARA_REENVIAR = 60 * 1000;
const TENTATIVAS_DO_CODIGO = 5;

// Por hora.
const LIMITE_DE_ENVIOS_POR_EMAIL = 5;
const LIMITE_DE_ENTRADAS_POR_IP = 20;
const LIMITE_DE_CODIGOS_DE_ECRA_POR_IP = 10;
const LIMITE_DE_ADICOES_POR_CONTA = 10;
const LIMITE_DE_PEDIDOS_AO_MOSTRADOR_POR_CONTA = 600;

function html(texto, codigo = 200, extra = {}) {
  return new Response(texto, { status: codigo, headers: cabecalhosDaPagina(extra) });
}

function naoEncontrado() {
  return html(paginaErro("Não encontrado", "Esta página não existe, ou não é sua."), 404);
}

function tunelDe(env, hash) {
  return env.TUNEL.get(env.TUNEL.idFromName(hash));
}

async function estadoDoTunel(env, hash) {
  try {
    const r = await tunelDe(env, hash).fetch("https://tunel/estado");
    return await r.json();
  } catch {
    return { ligado: false, desde: null, versao: null };
  }
}

// ---------------------------------------------------------------------------
//  Sessões
// ---------------------------------------------------------------------------

// A sessão do cookie, se valer. Renova-se com o uso, no máximo uma vez por
// hora, para não escrever na base a cada página.
async function lerSessao(env, pedido) {
  const token = lerCookie(pedido, COOKIE_DA_SESSAO);
  if (!token) return null;
  const hash = await sha256(token);
  const agora = Date.now();
  const s = await env.BD.prepare(
    `SELECT s.id, s.conta_id, s.usada_em, c.email FROM sessoes s JOIN contas c ON c.id = s.conta_id
     WHERE s.hash = ? AND s.expira_em > ?`,
  ).bind(hash, agora).first();
  if (!s) return null;
  if (agora - s.usada_em > HORA) {
    await env.BD.prepare("UPDATE sessoes SET usada_em = ?, expira_em = ? WHERE id = ?")
      .bind(agora, agora + DURACAO_DA_SESSAO, s.id).run();
    s.renovar = cookie(COOKIE_DA_SESSAO, token, DURACAO_DA_SESSAO / 1000);
  }
  return s;
}

async function criarSessao(env, pedido, contaId) {
  const token = aleatorio(32);
  const agora = Date.now();
  await env.BD.prepare(
    "INSERT INTO sessoes (id, hash, conta_id, aparelho, criada_em, usada_em, expira_em) VALUES (?, ?, ?, ?, ?, ?, ?)",
  ).bind(idCurto(12), await sha256(token), contaId, aparelhoDe(pedido), agora, agora, agora + DURACAO_DA_SESSAO).run();
  return cookie(COOKIE_DA_SESSAO, token, DURACAO_DA_SESSAO / 1000);
}

function comCookies(resposta, cookies) {
  for (const c of cookies) if (c) resposta.headers.append("Set-Cookie", c);
  return resposta;
}

// ---------------------------------------------------------------------------
//  O código por email
// ---------------------------------------------------------------------------

async function hashDoCodigo(hashDoPedido, codigo) {
  return sha256(`${hashDoPedido}:${codigo}`);
}

// Cria o pedido, preso a este browser, e envia o código. Numa entrada com um
// email sem conta não se envia nada, mas tudo o resto é igual.
async function iniciarPedido(env, { finalidade, email, contaId = null, codigoEcra = null, volta = null }) {
  const token = aleatorio(32);
  const hash = await sha256(token);
  const codigo = codigoDeSeisAlgarismos();
  const agora = Date.now();
  await env.BD.prepare(
    `INSERT INTO pedidos (hash, finalidade, email, conta_id, codigo_ecra, codigo_hash, tentativas, enviado_em, expira_em, volta)
     VALUES (?, ?, ?, ?, ?, ?, 0, ?, ?, ?)`,
  ).bind(hash, finalidade, email, contaId, codigoEcra, await hashDoCodigo(hash, codigo), agora, agora + VALIDADE_DO_CODIGO, volta).run();
  if (finalidade !== "entrar" || contaId) await enviarCodigo(env, email, codigo, finalidade, `${hash}:${agora}`);
  return cookie(COOKIE_DO_PEDIDO, token, 15 * 60);
}

async function lerPedido(env, pedido) {
  const token = lerCookie(pedido, COOKIE_DO_PEDIDO);
  if (!token) return null;
  const hash = await sha256(token);
  const p = await env.BD.prepare("SELECT * FROM pedidos WHERE hash = ?").bind(hash).first();
  return p;
}

const APAGAR_O_PEDIDO = `${COOKIE_DO_PEDIDO}=; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=0`;

// ---------------------------------------------------------------------------
//  Os dispositivos
// ---------------------------------------------------------------------------

function normalizarCodigoDoEcra(texto) {
  return (texto || "").toUpperCase().replace(/[\s-]/g, "");
}

// A validade da subscrição como desce no túnel: o último segundo em que vale,
// em UTC, ou 0 sem subscrição.
function validadeEmSegundos(validaAte) {
  return validaAte ? Math.floor(validaAte / 1000) : 0;
}

// Associa à conta o Mostrador que está a mostrar este código. Nulo se o código
// não vale (errado ou expirado: não se distingue).
//
// O mesmo aparelho, com uma chave nova, na mesma conta (reconhece-se pelo
// número de série): o cartão novo herda o nome e a subscrição. O antigo passa
// a removido e fica assim, para a chave velha continuar a receber o 13. Noutra
// conta não se herda nada: um aparelho vendido não leva a subscrição de quem
// pagou. Não basta o número, que se pode copiar: é preciso a sessão da conta
// e o código que está no ecrã.
async function associar(env, contaId, codigoEcra, nome) {
  const agora = Date.now();
  const c = await env.BD.prepare("SELECT * FROM codigos_ecra WHERE codigo = ? AND expira_em > ?")
    .bind(normalizarCodigoDoEcra(codigoEcra), agora).first();
  if (!c) return null;
  const jaExiste = await env.BD.prepare("SELECT id FROM dispositivos WHERE hash_chave = ?").bind(c.hash_chave).first();
  if (jaExiste) return null;
  const antigo = c.numero_de_serie
    ? await env.BD.prepare(
      `SELECT id, nome, estado, hash_chave FROM dispositivos WHERE conta_id = ? AND numero_de_serie = ?
       ORDER BY associado_em DESC LIMIT 1`,
    ).bind(contaId, c.numero_de_serie).first()
    : null;
  const id = idCurto(12);
  const operacoes = [
    env.BD.prepare(
      `INSERT INTO dispositivos (id, hash_chave, conta_id, nome, estado, versao, visto_em, associado_em, numero_de_serie)
       VALUES (?, ?, ?, ?, 'associado', ?, ?, ?, ?)`,
    ).bind(id, c.hash_chave, contaId, nome || antigo?.nome || "Mostrador", c.versao, agora, agora, c.numero_de_serie),
    env.BD.prepare("DELETE FROM codigos_ecra WHERE hash_chave = ?").bind(c.hash_chave),
  ];
  if (antigo) {
    operacoes.push(
      env.BD.prepare("UPDATE dispositivos SET estado = 'removido', removido_em = ? WHERE id = ? AND estado = 'associado'")
        .bind(agora, antigo.id),
      env.BD.prepare("UPDATE subscricoes SET dispositivo_id = ?, alterada_em = ? WHERE dispositivo_id = ?")
        .bind(id, agora, antigo.id),
    );
  }
  await env.BD.batch(operacoes);
  // A chave velha, se ainda estiver ligada, sai como numa remoção.
  if (antigo?.estado === "associado") await tunelDe(env, antigo.hash_chave).fetch("https://tunel/removido");
  const s = await env.BD.prepare("SELECT valida_ate FROM subscricoes WHERE dispositivo_id = ?").bind(id).first();
  await tunelDe(env, c.hash_chave).fetch("https://tunel/associado", {
    headers: { "X-Subscricao": String(validadeEmSegundos(s?.valida_ate)) },
  });
  return id;
}

function nomeValido(texto, omissao = null) {
  const n = (texto || "").trim().replace(/\s+/g, " ").slice(0, 40);
  return n || omissao;
}

async function dispositivoDaConta(env, contaId, id) {
  return env.BD.prepare("SELECT * FROM dispositivos WHERE id = ? AND conta_id = ? AND estado = 'associado'")
    .bind(id, contaId).first();
}

// ---------------------------------------------------------------------------
//  O túnel: o Mostrador chega
// ---------------------------------------------------------------------------

async function abrirTunel(pedido, env) {
  if (pedido.headers.get("Upgrade")?.toLowerCase() !== "websocket") return new Response(null, { status: 426 });
  const autorizacao = pedido.headers.get("Authorization") || "";
  const chave = autorizacao.startsWith("Bearer ") ? autorizacao.slice(7) : "";
  if (!/^[0-9a-f]{64}$/.test(chave)) return new Response(null, { status: 401 });

  const hash = await sha256(chave);
  const versao = (pedido.headers.get("X-Mostrador-Versao") || "").slice(0, 32) || null;
  const serieLida = (pedido.headers.get("X-Mostrador-Serie") || "").toLowerCase();
  const serie = /^[0-9a-f]{12}$/.test(serieLida) ? serieLida : null;
  // A subscrição vem na mesma leitura: a ligação não custa mais nada.
  const d = await env.BD.prepare(
    `SELECT d.id, d.estado, s.valida_ate FROM dispositivos d
     LEFT JOIN subscricoes s ON s.dispositivo_id = d.id WHERE d.hash_chave = ?`,
  ).bind(hash).first();
  const situacao = d ? d.estado : "livre";
  if (d && d.estado === "associado") {
    await env.BD.prepare("UPDATE dispositivos SET versao = ?, visto_em = ?, numero_de_serie = COALESCE(?, numero_de_serie) WHERE id = ?")
      .bind(versao, Date.now(), serie, d.id).run();
  }
  return tunelDe(env, hash).fetch("https://tunel/ligar", {
    headers: {
      Upgrade: "websocket", "X-Hash": hash, "X-Versao": versao || "", "X-Serie": serie || "", "X-Situacao": situacao,
      "X-Subscricao": String(validadeEmSegundos(d?.valida_ate)),
    },
  });
}

// ---------------------------------------------------------------------------
//  As páginas e os formulários
// ---------------------------------------------------------------------------

async function tratar(pedido, env) {
  const url = new URL(pedido.url);
  const caminho = url.pathname;
  const metodo = pedido.method;

  if (caminho === "/tunel") return abrirTunel(pedido, env);

  if (metodo === "POST" && !origemValida(pedido)) {
    return html(paginaErro("Pedido recusado", "O formulário não veio desta página. Volte a tentar."), 403);
  }

  const sessao = await lerSessao(env, pedido);
  const renovar = sessao?.renovar;

  // --- a entrada -------------------------------------------------------------

  if (caminho === "/") return redirecionar(sessao ? "/conta" : "/entrar");

  if (caminho === "/entrar" && metodo === "GET") {
    const volta = voltaValida(url.searchParams.get("volta"));
    if (sessao) return redirecionar(volta || "/conta");
    return html(paginaEntrar({ volta }));
  }

  if (caminho === "/entrar" && metodo === "POST") {
    const f = await lerFormulario(pedido);
    const volta = voltaValida(f.get("volta"));
    const email = normalizarEmail(f.get("email"));
    if (!email) return html(paginaEntrar({ email: f.get("email"), volta, erro: "Escreva um email válido." }), 400);
    if (!(await dentroDoLimite(env, `entrar-ip:${ipDe(pedido)}`, LIMITE_DE_ENTRADAS_POR_IP)) ||
        !(await dentroDoLimite(env, `envios:${email}`, LIMITE_DE_ENVIOS_POR_EMAIL))) {
      return html(paginaEntrar({ email, volta, erro: "Pedidos demais. Tente outra vez daqui a uma hora." }), 429);
    }
    const conta = await env.BD.prepare("SELECT id FROM contas WHERE email = ?").bind(email).first();
    const c = await iniciarPedido(env, { finalidade: "entrar", email, contaId: conta?.id ?? null, volta });
    return redirecionar("/codigo", [c]);
  }

  if (caminho === "/criar" && metodo === "GET") {
    return html(paginaCriar({}));
  }

  if (caminho === "/criar" && metodo === "POST") {
    const f = await lerFormulario(pedido);
    const email = normalizarEmail(f.get("email"));
    const codigoEcra = normalizarCodigoDoEcra(f.get("codigo_ecra"));
    if (!email) return html(paginaCriar({ email: f.get("email"), codigoEcra, erro: "Escreva um email válido." }), 400);
    if (!(await dentroDoLimite(env, `ecra-ip:${ipDe(pedido)}`, LIMITE_DE_CODIGOS_DE_ECRA_POR_IP))) {
      return html(paginaCriar({ email, codigoEcra, erro: "Tentativas demais. Tente outra vez daqui a uma hora." }), 429);
    }
    // O código do ecrã confere-se ANTES de se enviar o email: sem um Mostrador
    // à frente, o formulário não serve para mandar emails a ninguém.
    const c = await env.BD.prepare("SELECT codigo FROM codigos_ecra WHERE codigo = ? AND expira_em > ?")
      .bind(codigoEcra, Date.now()).first();
    if (!c) {
      return html(paginaCriar({ email, codigoEcra, erro: "Código inválido ou expirado; veja o que está agora no ecrã." }), 400);
    }
    if (!(await dentroDoLimite(env, `envios:${email}`, LIMITE_DE_ENVIOS_POR_EMAIL))) {
      return html(paginaCriar({ email, codigoEcra, erro: "Pedidos demais. Tente outra vez daqui a uma hora." }), 429);
    }
    const conta = await env.BD.prepare("SELECT id FROM contas WHERE email = ?").bind(email).first();
    const ck = await iniciarPedido(env, { finalidade: "criar", email, contaId: conta?.id ?? null, codigoEcra });
    return redirecionar("/codigo", [ck]);
  }

  if (caminho === "/codigo" && metodo === "GET") {
    const p = await lerPedido(env, pedido);
    if (!p) return redirecionar(sessao ? "/conta" : "/entrar");
    const info = url.searchParams.has("reenviado") ? "Enviámos um código novo." : "";
    return html(paginaCodigo({ email: p.email, finalidade: p.finalidade, info, reenviarEm: p.enviado_em + ESPERA_PARA_REENVIAR }));
  }

  if (caminho === "/codigo" && metodo === "POST") {
    const p = await lerPedido(env, pedido);
    if (!p) return redirecionar("/entrar");
    const f = await lerFormulario(pedido);
    const codigo = (f.get("codigo") || "").replace(/\D/g, "");
    const mostrar = (erro, codigoHttp = 400) =>
      html(paginaCodigo({ email: p.email, finalidade: p.finalidade, erro, reenviarEm: p.enviado_em + ESPERA_PARA_REENVIAR }), codigoHttp);

    if (Date.now() > p.expira_em || p.tentativas >= TENTATIVAS_DO_CODIGO) {
      return mostrar("Este código já não vale, peça outro.");
    }
    const certo = (await hashDoCodigo(p.hash, codigo)) === p.codigo_hash && (p.finalidade !== "entrar" || p.conta_id);
    if (!certo) {
      const tentativas = p.tentativas + 1;
      await env.BD.prepare("UPDATE pedidos SET tentativas = ? WHERE hash = ?").bind(tentativas, p.hash).run();
      const restam = TENTATIVAS_DO_CODIGO - tentativas;
      return mostrar(restam > 0 ? `Código errado, ${restam === 1 ? "resta 1 tentativa" : `restam ${restam} tentativas`}.`
                                : "Este código já não vale, peça outro.");
    }
    await env.BD.prepare("DELETE FROM pedidos WHERE hash = ?").bind(p.hash).run();

    if (p.finalidade === "entrar") {
      const s = await criarSessao(env, pedido, p.conta_id);
      return redirecionar(voltaValida(p.volta) || "/conta", [s, APAGAR_O_PEDIDO]);
    }

    if (p.finalidade === "criar") {
      let contaId = (await env.BD.prepare("SELECT id FROM contas WHERE email = ?").bind(p.email).first())?.id;
      if (!contaId) {
        contaId = idCurto(16);
        await env.BD.prepare("INSERT INTO contas (id, email, criada_em) VALUES (?, ?, ?)").bind(contaId, p.email, Date.now()).run();
      }
      const id = await associar(env, contaId, p.codigo_ecra, null);
      const s = await criarSessao(env, pedido, contaId);
      return redirecionar(id ? "/conta?msg=adicionado" : "/conta?msg=ecra_expirou", [s, APAGAR_O_PEDIDO]);
    }

    if (p.finalidade === "mudar_email") {
      if (!sessao || sessao.conta_id !== p.conta_id) return redirecionar("/entrar", [APAGAR_O_PEDIDO]);
      const ocupado = await env.BD.prepare("SELECT id FROM contas WHERE email = ?").bind(p.email).first();
      if (ocupado && ocupado.id !== p.conta_id) return redirecionar("/conta?msg=email_ocupado", [APAGAR_O_PEDIDO]);
      await env.BD.prepare("UPDATE contas SET email = ? WHERE id = ?").bind(p.email, p.conta_id).run();
      return redirecionar("/conta?msg=email", [APAGAR_O_PEDIDO]);
    }
    return redirecionar("/entrar", [APAGAR_O_PEDIDO]);
  }

  if (caminho === "/reenviar" && metodo === "POST") {
    const p = await lerPedido(env, pedido);
    if (!p) return redirecionar("/entrar");
    const agora = Date.now();
    if (agora < p.enviado_em + ESPERA_PARA_REENVIAR) return redirecionar("/codigo");
    if (!(await dentroDoLimite(env, `envios:${p.email}`, LIMITE_DE_ENVIOS_POR_EMAIL))) {
      return html(paginaCodigo({ email: p.email, finalidade: p.finalidade, erro: "Pedidos demais. Tente outra vez daqui a uma hora.",
                                 reenviarEm: agora + HORA }), 429);
    }
    const codigo = codigoDeSeisAlgarismos();
    await env.BD.prepare("UPDATE pedidos SET codigo_hash = ?, tentativas = 0, enviado_em = ?, expira_em = ? WHERE hash = ?")
      .bind(await hashDoCodigo(p.hash, codigo), agora, agora + VALIDADE_DO_CODIGO, p.hash).run();
    if (p.finalidade !== "entrar" || p.conta_id) await enviarCodigo(env, p.email, codigo, p.finalidade, `${p.hash}:${agora}`);
    return redirecionar("/codigo?reenviado=1");
  }

  // --- daqui para baixo, só com sessão --------------------------------------

  const doDispositivo = caminho.match(/^\/d\/([a-z0-9]{12})\/(.*)$/);
  if (!sessao) {
    if (doDispositivo && metodo === "GET" && doDispositivo[2] === "") {
      return redirecionar(`/entrar?volta=${encodeURIComponent(`/d/${doDispositivo[1]}/`)}`);
    }
    if (doDispositivo) return respostaJson(401, { erro: "sem sessão" });
    if (caminho.startsWith("/conta") || caminho === "/sair") return redirecionar("/entrar");
    return naoEncontrado();
  }

  const resposta = await tratarComSessao(pedido, env, url, sessao, doDispositivo);
  return comCookies(resposta, [renovar]);
}

async function tratarComSessao(pedido, env, url, sessao, doDispositivo) {
  const caminho = url.pathname;
  const metodo = pedido.method;
  const contaId = sessao.conta_id;

  if (caminho === "/sair" && metodo === "POST") {
    await env.BD.prepare("DELETE FROM sessoes WHERE id = ?").bind(sessao.id).run();
    return redirecionar("/entrar", [`${COOKIE_DA_SESSAO}=; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=0`]);
  }

  const mostrarConta = async (extra = {}, codigoHttp = 200) => {
    const conta = { email: sessao.email };
    const lista = (await env.BD.prepare(
      "SELECT * FROM dispositivos WHERE conta_id = ? AND estado = 'associado' ORDER BY associado_em",
    ).bind(contaId).all()).results;
    const estados = await Promise.all(lista.map((d) => estadoDoTunel(env, d.hash_chave)));
    const dispositivos = lista.map((d, i) => ({ ...d, ligado: estados[i].ligado, desde: estados[i].desde,
                                                versao: estados[i].versao || d.versao }));
    const sessoes = (await env.BD.prepare(
      "SELECT id, aparelho, usada_em FROM sessoes WHERE conta_id = ? AND expira_em > ? ORDER BY usada_em DESC",
    ).bind(contaId, Date.now()).all()).results;
    return html(paginaConta({ conta, dispositivos, sessoes, sessaoAtual: sessao.id, ...extra }), codigoHttp);
  };

  if (caminho === "/conta" && metodo === "GET") {
    return mostrarConta({ mensagem: url.searchParams.get("msg") || "" });
  }

  if (caminho === "/conta/dispositivos" && metodo === "POST") {
    const f = await lerFormulario(pedido);
    const codigoEcra = normalizarCodigoDoEcra(f.get("codigo_ecra"));
    const nome = nomeValido(f.get("nome"));
    if (!(await dentroDoLimite(env, `adicionar:${contaId}`, LIMITE_DE_ADICOES_POR_CONTA))) {
      return mostrarConta({ erroAdicionar: "Tentativas demais. Tente outra vez daqui a uma hora.", codigoAdicionar: codigoEcra,
                            nomeAdicionar: f.get("nome") || "" }, 429);
    }
    const id = await associar(env, contaId, codigoEcra, nome);
    if (!id) {
      return mostrarConta({ erroAdicionar: "Código inválido ou expirado; veja o que está agora no ecrã.",
                            codigoAdicionar: codigoEcra, nomeAdicionar: f.get("nome") || "" }, 400);
    }
    return redirecionar("/conta?msg=adicionado");
  }

  const acaoNoDispositivo = caminho.match(/^\/conta\/d\/([a-z0-9]{12})\/(nome|remover)$/);
  if (acaoNoDispositivo && metodo === "POST") {
    const d = await dispositivoDaConta(env, contaId, acaoNoDispositivo[1]);
    if (!d) return naoEncontrado();
    if (acaoNoDispositivo[2] === "nome") {
      const f = await lerFormulario(pedido);
      const nome = nomeValido(f.get("nome"));
      if (nome) await env.BD.prepare("UPDATE dispositivos SET nome = ? WHERE id = ?").bind(nome, d.id).run();
      return redirecionar("/conta?msg=nome");
    }
    // Removido fica para sempre: a chave dele recebe sempre o 13.
    await env.BD.prepare("UPDATE dispositivos SET estado = 'removido', removido_em = ? WHERE id = ?").bind(Date.now(), d.id).run();
    await tunelDe(env, d.hash_chave).fetch("https://tunel/removido");
    return redirecionar("/conta?msg=removido");
  }

  const terminar = caminho.match(/^\/conta\/sessoes\/([a-z0-9]{12})\/terminar$/);
  if (terminar && metodo === "POST") {
    await env.BD.prepare("DELETE FROM sessoes WHERE id = ? AND conta_id = ? AND id != ?").bind(terminar[1], contaId, sessao.id).run();
    return redirecionar("/conta?msg=terminada");
  }

  if (caminho === "/conta/sessoes/terminar-outras" && metodo === "POST") {
    await env.BD.prepare("DELETE FROM sessoes WHERE conta_id = ? AND id != ?").bind(contaId, sessao.id).run();
    return redirecionar("/conta?msg=terminadas");
  }

  if (caminho === "/conta/email" && metodo === "POST") {
    const f = await lerFormulario(pedido);
    const email = normalizarEmail(f.get("email"));
    if (!email) return redirecionar("/conta");
    if (!(await dentroDoLimite(env, `envios:${email}`, LIMITE_DE_ENVIOS_POR_EMAIL))) return redirecionar("/conta");
    const c = await iniciarPedido(env, { finalidade: "mudar_email", email, contaId });
    return redirecionar("/codigo", [c]);
  }

  if (doDispositivo) {
    const d = await dispositivoDaConta(env, contaId, doDispositivo[1]);
    if (!d) return doDispositivo[2] === "" ? naoEncontrado() : respostaJson(404, { erro: "dispositivo desconhecido" });

    if (doDispositivo[2] === "") {
      if (metodo !== "GET") return respostaJson(405, { erro: "só GET" });
      return html(paginaDispositivo({ d, estado: await estadoDoTunel(env, d.hash_chave) }));
    }

    // Pelo túnel: só leitura, para já. A escrita espera pelos papéis.
    if (metodo !== "GET") return respostaJson(405, { erro: "à distância, só leitura (GET)" });
    const resto = `/${doDispositivo[2]}`;
    if (resto !== "/api" && !resto.startsWith("/api/")) return respostaJson(404, { erro: "só as rotas /api" });
    if (!(await dentroDoLimite(env, `api:${contaId}`, LIMITE_DE_PEDIDOS_AO_MOSTRADOR_POR_CONTA))) {
      return respostaJson(429, { erro: "pedidos demais nesta hora" });
    }
    return tunelDe(env, d.hash_chave).fetch("https://tunel/pedido", { headers: { "X-Caminho": resto + url.search } });
  }

  return naoEncontrado();
}

// ---------------------------------------------------------------------------
//  A limpeza, uma vez por dia
// ---------------------------------------------------------------------------

async function limpar(env) {
  const agora = Date.now();
  await env.BD.batch([
    env.BD.prepare("DELETE FROM pedidos WHERE expira_em < ?").bind(agora - HORA),
    env.BD.prepare("DELETE FROM codigos_ecra WHERE expira_em < ?").bind(agora),
    env.BD.prepare("DELETE FROM sessoes WHERE expira_em < ?").bind(agora),
    env.BD.prepare("DELETE FROM limites WHERE janela < ?").bind(Math.floor(agora / HORA) - 24),
  ]);
}

export default {
  async fetch(pedido, env) {
    try {
      return await tratar(pedido, env);
    } catch (e) {
      console.log(`erro: ${e.stack}`);
      return html(paginaErro("Erro", "Alguma coisa correu mal do nosso lado. Tente outra vez daqui a pouco."), 500);
    }
  },
  async scheduled(evento, env) {
    await limpar(env);
  },
};
