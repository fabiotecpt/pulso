#!/usr/bin/env node
// Um Mostrador a fingir, para ensaiar o servidor sem a placa: abre o túnel com
// uma chave, mostra o código de emparelhamento e responde aos pedidos com um
// JSON que diz o que lhe pediram. Só usa o que vem com o Node.
//
// Uso:  node ferramentas/mostrador_simulado.js <ws://localhost:8787/tunel> [chave] [série]
// Sem chave, gera uma descartável e escreve-a. Escrever "desativar" + Enter
// faz o que o Mostrador faz ao desativar em casa: manda o 14 e fecha. O
// protocolo: documentação da ligacao_remota (18).

import crypto from "node:crypto";
import http from "node:http";
import https from "node:https";

const PEDIDO = 0x01, INICIO = 0x02, PEDACO = 0x03, FIM = 0x04;
const NAO_ASSOCIADO = 0x10, ASSOCIADO = 0x11, CODIGO = 0x12, REMOVIDO = 0x13, SUBSCRICAO = 0x15;
const ALFABETO = "ABCDEFGHJKMNPQRSTUVWXYZ2346789";

const endereco = new URL(process.argv[2] || "ws://localhost:8787/tunel");
const chave = process.argv[3] || crypto.randomBytes(32).toString("hex");
if (!process.argv[3]) console.log(`chave descartável: ${chave}`);
// O número de série (o MAC de fábrica): o mesmo com outra chave é o mesmo
// aparelho emparelhado de novo.
const serie = process.argv[4] || "a0b1c2d3e4f5";

function trama(opcode, dados) {
  // Do cliente para o servidor, com máscara.
  const mascara = crypto.randomBytes(4);
  const n = dados.length;
  const cab = n < 126 ? Buffer.from([0x80 | opcode, 0x80 | n])
    : Buffer.concat([Buffer.from([0x80 | opcode, 0x80 | 126]), Buffer.from([n >> 8, n & 255])]);
  const corpo = Buffer.from(dados);
  for (let i = 0; i < n; i++) corpo[i] ^= mascara[i % 4];
  return Buffer.concat([cab, mascara, corpo]);
}

function mensagem(tipo, id, conteudo = Buffer.alloc(0)) {
  const e = Buffer.alloc(5);
  e[0] = tipo;
  e.writeUInt32BE(id, 1);
  return trama(0x2, Buffer.concat([e, conteudo]));
}

const modulo = endereco.protocol === "wss:" ? https : http;
const pedido = modulo.request({
  host: endereco.hostname,
  port: endereco.port || (endereco.protocol === "wss:" ? 443 : 80),
  path: endereco.pathname,
  headers: {
    Connection: "Upgrade",
    Upgrade: "websocket",
    "Sec-WebSocket-Version": "13",
    "Sec-WebSocket-Key": crypto.randomBytes(16).toString("base64"),
    Authorization: `Bearer ${chave}`,
    "X-Mostrador-Versao": "simulado",
    "X-Mostrador-Serie": serie,
  },
});

pedido.on("response", (r) => {
  console.log(`recusado: HTTP ${r.statusCode}`);
  process.exit(1);
});

pedido.on("upgrade", (_r, socket) => {
  console.log("túnel aberto");
  let acumulado = Buffer.alloc(0);
  const enviar = (b) => socket.write(b);
  // O ping é o texto "p" (o servidor responde "o"), como no Mostrador.
  setInterval(() => enviar(trama(0x1, Buffer.from("p"))), 30000);
  process.stdin.on("data", (linha) => {
    if (linha.toString().trim() !== "desativar") return;
    enviar(mensagem(0x14, 0));
    console.log("desativado: mandou o 14");
    setTimeout(() => { socket.end(trama(0x8, Buffer.alloc(0))); process.exit(0); }, 300);
  });

  socket.on("data", (d) => {
    acumulado = Buffer.concat([acumulado, d]);
    for (;;) {
      if (acumulado.length < 2) return;
      const opcode = acumulado[0] & 0x0f;
      let n = acumulado[1] & 0x7f, pos = 2;
      if (n === 126) { if (acumulado.length < 4) return; n = acumulado.readUInt16BE(2); pos = 4; }
      if (acumulado.length < pos + n) return;
      const dados = acumulado.subarray(pos, pos + n);
      acumulado = acumulado.subarray(pos + n);
      if (opcode === 0x8) { console.log("o servidor fechou"); process.exit(0); }
      if (opcode !== 0x2 || dados.length < 5) continue;
      const tipo = dados[0], id = dados.readUInt32BE(1), conteudo = dados.subarray(5);
      if (tipo === NAO_ASSOCIADO) {
        const codigo = [...crypto.randomBytes(6)].map((b) => ALFABETO[b % 30]).join("");
        const v = Buffer.alloc(4);
        v.writeUInt32BE(600);
        enviar(mensagem(CODIGO, 0, Buffer.concat([v, Buffer.from(codigo)])));
        console.log(`não associado: código de emparelhamento ${codigo}`);
      } else if (tipo === ASSOCIADO) {
        console.log("associado");
      } else if (tipo === SUBSCRICAO && conteudo.length >= 8) {
        const ate = Number(conteudo.readBigInt64BE(0));
        console.log(`subscrição: ${ate ? `válida até ${new Date(ate * 1000).toISOString()}` : "sem"}`);
      } else if (tipo === REMOVIDO) {
        console.log("removido: a chave apagar-se-ia, e o túnel fechava");
        socket.end(trama(0x8, Buffer.alloc(0)));
        process.exit(0);
      } else if (tipo === PEDIDO) {
        const [caminho] = conteudo.subarray(1).toString().split("\0");
        console.log(`pedido ${id}: ${String.fromCharCode(conteudo[0])} ${caminho}`);
        const corpo = Buffer.from(JSON.stringify({ simulado: true, caminho, id }));
        const inicio = Buffer.alloc(10);
        inicio.writeUInt16BE(200, 0);
        inicio.writeBigInt64BE(-1n, 2);
        enviar(mensagem(INICIO, id, Buffer.concat([inicio, Buffer.from("application/json; charset=utf-8\0\0")])));
        enviar(mensagem(PEDACO, id, corpo));
        enviar(mensagem(FIM, id));
      }
    }
  });
  socket.on("close", () => { console.log("túnel fechado"); process.exit(0); });
});

pedido.end();
