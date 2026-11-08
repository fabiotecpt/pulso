#!/usr/bin/env node
// O servidor de ensaio da ligação remota: o carteiro, em ponto pequeno, no PC.
//
// O Mostrador liga-se a ws://<PC>:8765/tunel, e o browser (ou o curl) pede em
// http://localhost:8080/d/teste/api/estados, que desce pelo túnel. Só usa o que
// vem com o Node. O protocolo: arquitetura.md, ponto 27.3.
//
// ABRE E FECHA A PORTA SOZINHO: ao arrancar, junta à firewall do Windows uma
// regra só para este programa, só para o porto do túnel e só para o IP do
// Mostrador; ao sair, tira-a. Por isso corre num terminal de administrador. Sai
// sozinho ao fim de 60 min, para a porta não ficar aberta por esquecimento.
//
// Não é o servidor verdadeiro: sem TLS, sem contas, e a associação vive em
// memória.

"use strict";

const crypto = require("crypto");
const fs = require("fs");
const http = require("http");
const os = require("os");
const path = require("path");
const { execFileSync } = require("child_process");

// O envelope: a etiqueta é o tipo (1 byte) e o id (4 bytes, big endian).
const PEDIDO = 0x01, INICIO = 0x02, PEDACO = 0x03, FIM = 0x04, INTERROMPIDA = 0x05;
const NAO_ASSOCIADO = 0x10, ASSOCIADO = 0x11, CODIGO = 0x12;

const GUID_DO_WEBSOCKET = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
const LIMITE_DA_RESPOSTA_MS = 20000;
const DURACAO_MAXIMA_MS = 60 * 60 * 1000;
const NOME_DA_REGRA = "Ensaio do tunel do Mostrador";
const REGRA_DE_BLOQUEIO_DO_NODE = "Node.js JavaScript Runtime";

//  Depois do arranque, os registos vão para um ficheiro. Na janela, um clique
//  (a seleção do terminal) pára a escrita, e com ela o programa inteiro.
const FICHEIRO_DE_REGISTOS = path.join(os.tmpdir(), "servidor_de_ensaio.log");
function registar(texto) {
  fs.appendFile(FICHEIRO_DE_REGISTOS, `${new Date().toISOString()} ${texto}
`, () => {});
}

function argumento(nome, omissao) {
  const i = process.argv.indexOf("--" + nome);
  return i >= 0 ? process.argv[i + 1] : omissao;
}

const PORTO_DO_TUNEL = Number(argumento("porto-do-tunel", "8765"));
const PORTO_DO_BROWSER = Number(argumento("porto-do-browser", "8080"));
const IP_DO_MOSTRADOR = argumento("mostrador", "192.168.1.200");
const SEM_FIREWALL = process.argv.includes("--sem-firewall");   // só para ensaiar no próprio PC

// ---------------------------------------------------------------------------
//  A firewall
// ---------------------------------------------------------------------------

function netsh(...args) {
  execFileSync("netsh", ["advfirewall", "firewall", ...args], { stdio: "ignore" });
}

let portaAberta = false;
let bloqueioDesligado = false;

//  O bloqueio que o aviso do Windows cria quando se aceita o Node só nas redes
//  privadas. Numa rede pública, ganha a qualquer permissão, e por isso desliga-se
//  enquanto o ensaio corre. Sem ele o Node não fica aberto: a política das redes
//  públicas continua a barrar tudo o que não tenha regra, e a única é a de baixo.
function bloqueioDoNode(ligado) {
  netsh("set", "rule", `name=${REGRA_DE_BLOQUEIO_DO_NODE}`, "dir=in", "profile=public",
        "new", `enable=${ligado ? "yes" : "no"}`);
}

function abrirPorta() {
  try { netsh("delete", "rule", `name=${NOME_DA_REGRA}`); } catch (e) { /* não havia */ }
  netsh("add", "rule", `name=${NOME_DA_REGRA}`, "dir=in", "action=allow", "protocol=TCP",
        `localport=${PORTO_DO_TUNEL}`, `remoteip=${IP_DO_MOSTRADOR}`, `program=${process.execPath}`);
  portaAberta = true;
  try {
    bloqueioDoNode(false);
    bloqueioDesligado = true;
  } catch (e) { /* não há bloqueio */ }
}

function fecharPorta() {
  if (bloqueioDesligado) {
    bloqueioDesligado = false;
    try {
      bloqueioDoNode(true);
    } catch (e) {
      console.log(`ATENÇÃO: o bloqueio não voltou. À mão: netsh advfirewall firewall set rule name="${REGRA_DE_BLOQUEIO_DO_NODE}" dir=in profile=public new enable=yes`);
    }
  }
  if (!portaAberta) return;
  portaAberta = false;
  try {
    netsh("delete", "rule", `name=${NOME_DA_REGRA}`);
    console.log("porta fechada: a firewall ficou como estava");
  } catch (e) {
    console.log(`ATENÇÃO: a regra não saiu. À mão: netsh advfirewall firewall delete rule name="${NOME_DA_REGRA}"`);
  }
}

function sair(motivo) {
  registar(motivo);
  fecharPorta();   // antes de escrever na janela, que pode estar parada
  console.log(motivo);
  process.exit(0);
}

process.on("SIGINT", () => sair("interrompido"));
process.on("SIGTERM", () => sair("terminado"));
process.on("SIGHUP", () => sair("janela fechada"));   // o Windows avisa quando se fecha o terminal
process.on("exit", fecharPorta);
process.on("uncaughtException", (e) => { console.log(e); sair("erro"); });

// ---------------------------------------------------------------------------
//  O túnel
// ---------------------------------------------------------------------------

const tunel = {
  socket: null,
  pendentes: new Map(),   // id -> função que recebe (tipo, conteudo)
  proximoId: 1,
  codigo: null,
  hashDaChave: null,
  versao: null,
  associadas: new Set(),  // os hashes das chaves associadas
};

function enviarTrama(opcode, dados = Buffer.alloc(0)) {
  // Do servidor para o cliente, as tramas não levam máscara.
  const n = dados.length;
  let cabecalho;
  if (n < 126) {
    cabecalho = Buffer.from([0x80 | opcode, n]);
  } else if (n < 65536) {
    cabecalho = Buffer.alloc(4);
    cabecalho[0] = 0x80 | opcode;
    cabecalho[1] = 126;
    cabecalho.writeUInt16BE(n, 2);
  } else {
    throw new Error("mensagem grande demais");
  }
  tunel.socket.write(Buffer.concat([cabecalho, dados]));
}

function mandar(tipo, id = 0, conteudo = Buffer.alloc(0)) {
  const etiqueta = Buffer.alloc(5);
  etiqueta[0] = tipo;
  etiqueta.writeUInt32BE(id, 1);
  enviarTrama(0x2, Buffer.concat([etiqueta, conteudo]));
}

function aoReceberMensagem(dados) {
  if (dados.length < 5) return;
  const tipo = dados[0];
  const id = dados.readUInt32BE(1);
  const conteudo = dados.subarray(5);
  if (tipo === CODIGO) {
    const validade = conteudo.readUInt32BE(0);
    tunel.codigo = conteudo.subarray(4).toString();
    registar(`código de emparelhamento: ${tunel.codigo} (vale ${validade} s)`);
  } else if (tunel.pendentes.has(id)) {
    tunel.pendentes.get(id)(tipo, conteudo);
  }
}

// Tira as tramas inteiras do que já chegou; devolve o que sobra.
function lerTramas(acumulado, socket) {
  for (;;) {
    if (acumulado.length < 2) return acumulado;
    const opcode = acumulado[0] & 0x0f;
    const comMascara = (acumulado[1] & 0x80) !== 0;
    let n = acumulado[1] & 0x7f;
    let pos = 2;
    if (n === 126) {
      if (acumulado.length < 4) return acumulado;
      n = acumulado.readUInt16BE(2);
      pos = 4;
    } else if (n === 127) {
      if (acumulado.length < 10) return acumulado;
      n = Number(acumulado.readBigUInt64BE(2));
      pos = 10;
    }
    const fimDaMascara = pos + (comMascara ? 4 : 0);
    if (acumulado.length < fimDaMascara + n) return acumulado;
    const dados = Buffer.from(acumulado.subarray(fimDaMascara, fimDaMascara + n));
    if (comMascara) {
      const mascara = acumulado.subarray(pos, fimDaMascara);
      for (let i = 0; i < n; i++) dados[i] ^= mascara[i % 4];
    }
    acumulado = acumulado.subarray(fimDaMascara + n);

    if (opcode === 0x9) enviarTrama(0xa, dados);
    else if (opcode === 0x8) { registar("o Mostrador fechou o túnel"); socket.end(); }
    else if (opcode === 0x2) aoReceberMensagem(dados);
  }
}

const servidorDoTunel = http.createServer((pedido, resposta) => {
  resposta.writeHead(426);
  resposta.end();
});

servidorDoTunel.on("upgrade", (pedido, socket, inicio) => {
  const autorizacao = pedido.headers.authorization || "";
  const chaveWs = pedido.headers["sec-websocket-key"];
  if (!autorizacao.startsWith("Bearer ") || !chaveWs) {
    socket.end("HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\n\r\n");
    registar("recusado: sem chave");
    return;
  }
  // Como no servidor verdadeiro: só se guarda o hash, e a chave não se escreve.
  tunel.hashDaChave = crypto.createHash("sha256").update(autorizacao.slice(7)).digest("hex");
  tunel.versao = pedido.headers["x-mostrador-versao"] || "?";
  const aceite = crypto.createHash("sha1").update(chaveWs + GUID_DO_WEBSOCKET).digest("base64");
  socket.write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n" +
               `Sec-WebSocket-Accept: ${aceite}\r\n\r\n`);

  tunel.socket = socket;
  tunel.codigo = null;
  registar(`túnel aberto: versão ${tunel.versao}, chave com o hash ${tunel.hashDaChave.slice(0, 12)}…`);
  mandar(tunel.associadas.has(tunel.hashDaChave) ? ASSOCIADO : NAO_ASSOCIADO);

  let acumulado = Buffer.from(inicio);
  socket.on("data", (dados) => { acumulado = lerTramas(Buffer.concat([acumulado, dados]), socket); });
  const caiu = () => {
    if (tunel.socket !== socket) return;
    tunel.socket = null;
    registar("túnel fechado");
    for (const f of [...tunel.pendentes.values()]) f(INTERROMPIDA, Buffer.alloc(0));
  };
  socket.on("close", caiu);
  socket.on("error", caiu);
  //  Os sockets do http ficam meio abertos quando o outro lado fecha: sem isto,
  //  o "close" nunca chega.
  socket.on("end", () => { socket.end(); caiu(); });
});

// ---------------------------------------------------------------------------
//  O lado do browser
// ---------------------------------------------------------------------------

function pedir(metodo, endereco, corpo, aoReceber) {
  const id = tunel.proximoId++;
  const limite = setTimeout(() => { tunel.pendentes.delete(id); aoReceber(null, Buffer.alloc(0)); },
                            LIMITE_DA_RESPOSTA_MS);
  tunel.pendentes.set(id, (tipo, conteudo) => {
    if (tipo === FIM || tipo === INTERROMPIDA) { clearTimeout(limite); tunel.pendentes.delete(id); }
    aoReceber(tipo, conteudo);
  });
  mandar(PEDIDO, id, Buffer.concat([Buffer.from(metodo + endereco + "\0"), corpo]));
  return id;
}

function responderJson(resposta, codigo, objeto) {
  resposta.writeHead(codigo, { "Content-Type": "application/json; charset=utf-8" });
  resposta.end(JSON.stringify(objeto, null, 1));
}

function encaminhar(resposta, metodo, endereco, corpo) {
  if (!tunel.socket) return responderJson(resposta, 503, { erro: { codigo: 503, descricao: "sem túnel aberto" } });
  pedir(metodo, endereco, corpo, (tipo, conteudo) => {
    if (tipo === INICIO) {
      const codigo = conteudo.readUInt16BE(0);
      const tamanho = Number(conteudo.readBigInt64BE(2));
      const tipoMime = conteudo.subarray(10).toString().split("\0")[0];
      const cabecalhos = { "Content-Type": tipoMime };
      if (tamanho >= 0) cabecalhos["Content-Length"] = tamanho;
      resposta.writeHead(codigo, cabecalhos);
    } else if (tipo === PEDACO) {
      resposta.write(conteudo);
    } else if (tipo === FIM) {
      resposta.end();
    } else if (tipo === INTERROMPIDA) {
      registar("resposta interrompida");
      resposta.destroy();
    } else if (tipo === null) {
      if (!resposta.headersSent) responderJson(resposta, 504, { erro: { codigo: 504, descricao: "o Mostrador não respondeu" } });
      else resposta.destroy();
    }
  });
}

// Vários pedidos de uma vez, para ver a fila de 4 e o 429 do Mostrador.
function rajada(resposta, quantos) {
  if (!tunel.socket) return responderJson(resposta, 503, { erro: "sem túnel aberto" });
  const resultados = [];
  for (let i = 0; i < quantos; i++) {
    const r = { codigo: null, bytes: 0, inteira: false };
    resultados.push(r);
    r.id = pedir("G", "/api/estados?tarefa=agregacao_energia&forma=compacta", Buffer.alloc(0), (tipo, conteudo) => {
      if (tipo === INICIO) r.codigo = conteudo.readUInt16BE(0);
      else if (tipo === PEDACO) r.bytes += conteudo.length;
      else {
        r.inteira = tipo === FIM;
        if (--faltam === 0) responderJson(resposta, 200, resultados);
      }
    });
  }
  let faltam = quantos;
}

const servidorDoBrowser = http.createServer((pedido, resposta) => {
  const partes = [];
  pedido.on("data", (d) => partes.push(d));
  pedido.on("end", () => {
    const corpo = Buffer.concat(partes);
    const url = new URL(pedido.url, "http://localhost");
    if (url.pathname === "/estado") {
      responderJson(resposta, 200, { aberto: tunel.socket !== null, versao: tunel.versao, codigo: tunel.codigo,
                                     associada: tunel.associadas.has(tunel.hashDaChave) });
    } else if (url.pathname === "/associar") {
      if (!tunel.socket || !tunel.codigo || (url.searchParams.get("codigo") || "").toUpperCase() !== tunel.codigo) {
        return responderJson(resposta, 400, { erro: "código errado" });
      }
      tunel.associadas.add(tunel.hashDaChave);
      tunel.codigo = null;   // serve uma só vez
      mandar(ASSOCIADO);
      responderJson(resposta, 200, { associada: true });
    } else if (url.pathname === "/desassociar") {
      tunel.associadas.delete(tunel.hashDaChave);
      if (tunel.socket) mandar(NAO_ASSOCIADO);
      responderJson(resposta, 200, { associada: false });
    } else if (url.pathname === "/rajada") {
      rajada(resposta, Number(url.searchParams.get("n") || "8"));
    } else if (url.pathname === "/parar") {
      responderJson(resposta, 200, { nota: "a sair, e a fechar a porta" });
      setTimeout(() => sair("parado por /parar"), 200);
    } else if (url.pathname.startsWith("/d/teste/")) {
      encaminhar(resposta, pedido.method === "POST" ? "P" : "G", pedido.url.slice("/d/teste".length), corpo);
    } else {
      responderJson(resposta, 404, { erro: "caminhos: /d/teste/api/…, /estado, /associar?codigo=, /desassociar, /rajada?n=, /parar" });
    }
  });
});

// ---------------------------------------------------------------------------
//  O arranque
// ---------------------------------------------------------------------------

if (!SEM_FIREWALL) {
  try {
    abrirPorta();
  } catch (e) {
    console.log("Não consegui abrir a porta: este terminal tem de ser de administrador. Nada foi alterado.");
    process.exit(1);
  }
  console.log(`porta ${PORTO_DO_TUNEL} aberta, só para o ${IP_DO_MOSTRADOR}; fecha-se ao sair (Ctrl+C), e sai sozinho ao fim de 60 min`);
}

setTimeout(() => sair("passaram 60 min"), DURACAO_MAXIMA_MS);
//  Sem a firewall, só no próprio PC: à escuta na rede, o Windows mostraria o aviso.
servidorDoTunel.listen(PORTO_DO_TUNEL, SEM_FIREWALL ? "127.0.0.1" : "0.0.0.0");
servidorDoBrowser.listen(PORTO_DO_BROWSER, "127.0.0.1", () => {
  console.log(`à espera: túnel em ws://<este PC>:${PORTO_DO_TUNEL}/tunel; browser em http://localhost:${PORTO_DO_BROWSER}/d/teste/api`);
  console.log(`os registos vão para ${FICHEIRO_DE_REGISTOS}`);
});
