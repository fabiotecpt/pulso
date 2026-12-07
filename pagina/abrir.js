// O servidor da página no PC: serve os ficheiros soltos da pasta e passa o /api ao
// Mostrador verdadeiro, para o browser ver tudo na mesma origem (o firmware não tem CORS).
// Sem bibliotecas. Corre-se com:  node abrir.js   (e abre-se http://localhost:8080)
//   --porta=8080            o porto no PC
//   --mostrador=192.168.1.200
//   --mundo=mono_exp        o mundo com que arranca (ver abaixo); muda-se na página, na Configuração
//
// Os mundos: a bancada é monofásica com exportação. Para ensaiar os outros três, o servidor
// transforma as respostas do Mostrador verdadeiro, sem lhe mexer:
//   mono_exp  passa tudo tal como vem (o mundo da bancada)
//   mono      sem exportação: o A− fica parado, e os dados da exportação deixam de existir
//   tri       trifásico sem exportação
//   tri_exp   trifásico com exportação
// No trifásico, as fases fazem-se do total: a energia e a aparente repartem-se por pesos fixos,
// e as tensões das fases 2 e 3 são a da fase 1 com um desvio. Serve para ver a página, e não
// prova nada sobre um contador trifásico.
//
// O sentido: o do Mostrador, ou forçado a importar ou a exportar, para ver os efeitos dos dois na
// página (as bolas ao contrário, o sol, o "rende agora"). A exportar, num trifásico, uma fase injeta
// e as outras duas consomem; o "rende agora" (21024) faz-se com o preço do tarifário atual da energia
// injetada, como o Mostrador o faria. Sem exportação no mundo, a exportar não se aplica.

const http = require('http'), fs = require('fs'), path = require('path'), url = require('url');

const arg = n => { const a = process.argv.find(x => x.startsWith('--' + n + '=')); return a ? a.split('=')[1] : null; };
const PORTA = Number(arg('porta') || 8080);
const MOSTRADOR = arg('mostrador') || '192.168.1.200';
const MUNDOS = ['mono_exp', 'mono', 'tri', 'tri_exp'];
let mundo = MUNDOS.includes(arg('mundo')) ? arg('mundo') : 'mono_exp';
const SENTIDOS = ['mostrador', 'importar', 'exportar'];
let sentido = 'mostrador';
const RAIZ = __dirname;

const TIPOS = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8', '.svg': 'image/svg+xml', '.png': 'image/png', '.ico': 'image/x-icon', '.md': 'text/plain; charset=utf-8' };

// ───────────── o Mostrador atende um pedido de cada vez: aqui também ─────────────
let fila = Promise.resolve();
function aoMostrador(metodo, caminho, corpo, cabecalhos) {
  const tarefa = fila.then(() => new Promise((ok) => {
    const pedido = http.request({ host: MOSTRADOR, port: 80, method: metodo, path: caminho, timeout: 15000,
      headers: corpo ? { 'Content-Type': cabecalhos['content-type'] || 'application/octet-stream', 'Content-Length': corpo.length } : {} }, r => {
      const partes = []; r.on('data', d => partes.push(d));
      r.on('end', () => ok({ codigo: r.statusCode, tipo: r.headers['content-type'] || 'application/octet-stream', corpo: Buffer.concat(partes) }));
      r.on('error', e => ok({ codigo: 502, tipo: 'text/plain; charset=utf-8', corpo: Buffer.from('Resposta cortada: ' + e.message) }));
    });
    pedido.on('timeout', () => pedido.destroy(new Error('sem resposta em 15 s')));
    pedido.on('error', e => ok({ codigo: 502, tipo: 'text/plain; charset=utf-8', corpo: Buffer.from('O Mostrador não respondeu: ' + e.message) }));
    if (corpo) pedido.write(corpo);
    pedido.end();
  }));
  fila = tarefa.catch(() => {});
  return tarefa;
}

// ───────────── o simulador dos mundos ─────────────
const tri = () => mundo.startsWith('tri');
const exporta = () => mundo.endsWith('_exp');
// Os pesos das fases: a energia e a aparente de cada fase são o total vezes o peso.
const PESOS_DO_A_MAIS = [0.5, 0.3, 0.2], PESOS_DO_A_MENOS = [0.2, 0.3, 0.5], PESOS_DA_APARENTE = [0.45, 0.33, 0.22];
// As máximas de cada fase não acontecem ao mesmo tempo: somam mais do que a do total.
const PESOS_DAS_MAXIMAS = [0.61, 0.47, 0.38];
const DESVIO_DA_TENSAO = [0, 13, -8];   // décimas de V, somadas à fase 1

// Os dados que o simulador inventa, cada um a partir de um dado que a bancada tem.
// [número, número de onde vem, como se faz]
const DERIVADOS = [];
const der = (n, fonte, f) => DERIVADOS.push([n, fonte, f]);
const peso = (p) => v => v == null ? null : Math.round(v * p);
const tensao = (d) => v => v == null ? null : v + d;
for (let f = 0; f < 3; f++) {
  // as tensões e correntes do codec_mundo
  if (f) der([108, 110, 112][f], 108, tensao(DESVIO_DA_TENSAO[f]));
  if (f) der([109, 111, 113][f], 109, peso(PESOS_DA_APARENTE[f] / PESOS_DA_APARENTE[0]));
  der(1002 + f, 1001, peso(PESOS_DA_APARENTE[f]));
  der(1006 + f, 1005, peso(PESOS_DA_APARENTE[f]));
  der(28 + f, 22, peso(PESOS_DO_A_MAIS[f])); der(31 + f, 23, peso(PESOS_DO_A_MENOS[f]));
  // os da agregacao_eletrica
  if (f) der(15021 + f, 15021, tensao(DESVIO_DA_TENSAO[f]));
  der(15025 + f, 15024, peso(PESOS_DA_APARENTE[f]));
  if (f) { der(15031 + f, 15031, tensao(DESVIO_DA_TENSAO[f])); der(15034 + f, 15034, tensao(DESVIO_DA_TENSAO[f])); }
  der(15038 + f, 15037, peso(PESOS_DA_APARENTE[f]));
  if (f) for (const [base, o] of [[15240, 40], [15440, 40]]) {   // hoje e 30 dias: mínima, máxima, média da tensão
    const b = base + o * f; der(b, base, tensao(DESVIO_DA_TENSAO[f])); der(b + 2, base + 2, tensao(DESVIO_DA_TENSAO[f])); der(b + 4, base + 4, tensao(DESVIO_DA_TENSAO[f]));
  }
  // a máxima, a média e o sentido da máxima, de hoje e de 30 dias
  for (const base of [15210, 15410]) { const b = base + 40 + 40 * f; der(b, base, peso(PESOS_DAS_MAXIMAS[f])); der(b + 2, base + 2, peso(PESOS_DA_APARENTE[f])); der(b + 3, base + 3, v => v); }
}
// a energia de hoje por fase (o consumo e o excedente, no total e por período): a fase f é o número + 100 × f
for (let f = 0; f < 3; f++) {
  for (const n of [11200, 11201, 11202, 11203, 11209, 11211, 11212, 11213, 11219]) der(n + 100 * (f + 1), n, peso(PESOS_DO_A_MAIS[f]));
  for (const n of [11220, 11221, 11222, 11223, 11229, 11231, 11232, 11233, 11239]) der(n + 100 * (f + 1), n, peso(PESOS_DO_A_MENOS[f]));
  der(124 + f, 123, v => v);   // o fator de potência de cada fase: o do total
  der(15073 + 2 * f, 15071, peso(PESOS_DA_APARENTE[f]));   // o consumo fantasma de cada fase
}
der(114, 109, v => v == null ? null : Math.round(v / PESOS_DA_APARENTE[0]));   // a soma das correntes
// O limite e o limiar do ICP por fase, do limiar do total (a contratada × 1,2 da bancada monofásica): um terço da
// contratada, e o limiar com o 1,3 do trifásico. Como no Mostrador, não existem quando o contador só controla a
// soma das fases (até 6,9 kVA, de fábrica).
const porFase = k => v => v == null || v / 1.2 <= 6900 ? null : Math.round(v / 1.2 / 3 * k);
der(15089, 15090, porFase(1));
der(15091, 15090, porFase(1.3));
const MAPA_DERIVADOS = new Map(DERIVADOS.map(([n, fonte, f]) => [n, { fonte, f }]));

// Os dados da exportação: sem ela, deixam de existir.
function eDeExportacao(n) {
  if ([23, 31, 32, 33, 116, 118, 120, 122, 172, 174, 176, 178, 21024, 21101, 21201, 21203, 21204, 21205, 21009].includes(n)) return true;
  if (n === 11101 || n === 11102) return true;
  if (n >= 11200 && n <= 13999) { const r = n % 100; if (r >= 20 && r < 60) return true; }   // o excedente e o cancelado das grandezas
  if (n === 11141 || n === 11142 || n === 11144) return true;
  return false;
}
// Os que só existem no trifásico.
function eDasFases(n) { return MAPA_DERIVADOS.has(n); }

// O preço da energia injetada no tarifário atual, para o "rende agora" do sentido forçado: em €/kWh, já sem o
// IVA e com o IVA descontado (contasExcedentePorHora, no firmware). Lê-se do Mostrador, de 30 em 30 s.
const precoDoExcedente = { valor: null, lidoEm: 0 };
async function lerPrecoDoExcedente() {
  if (Date.now() - precoDoExcedente.lidoEm < 30000) return;
  precoDoExcedente.lidoEm = Date.now();
  try {
    const r = await aoMostrador('GET', '/api/descarregar?nome=tarifarios_local.json');
    const t = r.codigo === 200 ? (JSON.parse(r.corpo.toString('utf8')).tarifarios || []).find(t => t.atual_excedente && t.excedente) : null;
    const x = t && t.excedente.tipo === 'fixo' ? t.excedente.fixo : null;
    if (!x) { precoDoExcedente.valor = null; return; }
    const iva = x.iva_pct || 0, semIva = x.iva_incluido ? x.valor * 100 / (100 + iva) : x.valor;
    precoDoExcedente.valor = semIva - semIva * iva / 100;
  } catch (e) { precoDoExcedente.valor = null; }
}

function simularEstados(corpoTexto, pedidos) {
  let j; try { j = JSON.parse(corpoTexto); } catch (e) { return corpoTexto; }
  const valorDe = (n) => {
    if (j.valores) return j.valores[n];
    const d = j.dados && j.dados.find(x => x.numero === n); return d ? d.valor : undefined;
  };
  const muda = {};       // número → { existe, valor }
  const fontes = new Map();
  for (const [n, { fonte, f }] of MAPA_DERIVADOS) { const v = valorDe(fonte); if (v !== undefined) fontes.set(n, f(v)); }
  // os números do mundo
  muda[9002] = { existe: true, valor: tri() ? 'trifasico' : 'monofasico', texto: tri() ? 'Trifásico (1)' : 'Monofásico (0)' };
  muda[9003] = { existe: true, valor: exporta(), texto: exporta() ? 'Sim' : 'Não' };
  if (tri()) for (const [n, v] of fontes) muda[n] = { existe: true, valor: v };
  if (!exporta()) {
    const p = valorDe(1001); if (p != null) muda[1001] = { existe: true, valor: Math.abs(p) };
    const a = valorDe(121), e = valorDe(122); if (a != null || e != null) muda[121] = { existe: true, valor: Math.max(a || 0, e || 0) };
    const sa = valorDe(177), se = valorDe(178); if (sa != null || se != null) muda[177] = { existe: true, valor: Math.max(sa || 0, se || 0) };
  }
  // o sentido forçado: o sinal da ativa e, no trifásico, o das fases
  if (sentido !== 'mostrador') {
    const p = valorDe(1001);
    if (p != null) {
      const alvo = sentido === 'exportar' && exporta() ? -Math.abs(p || 1500) : Math.abs(p);
      muda[1001] = { existe: true, valor: alvo };
      // A aparente acompanha a ativa: cada fase com o fator de potência da bancada, e nunca abaixo da ativa.
      // Cada sentido soma as fases que estão nele, sem descontar as do outro.
      const s = valorDe(1005), razao = s && p ? Math.max(1, s / Math.abs(p)) : 1 / 0.95;
      const fases = !tri() ? [alvo] : alvo < 0 ? [alvo * 1.3, -alvo * 0.2, -alvo * 0.1] : PESOS_DA_APARENTE.map(w => alvo * w);
      const ap = fases.map(v => Math.round(Math.abs(v) * razao)), soma = sentidoDe => ap.reduce((t, a, f) => t + (sentidoDe(fases[f]) ? a : 0), 0);
      if (tri()) fases.forEach((v, f) => { muda[1002 + f] = { existe: true, valor: Math.round(v) }; muda[1006 + f] = { existe: true, valor: ap[f] }; });
      muda[1005] = { existe: true, valor: ap.reduce((t, a) => t + a, 0) };
      muda[177] = { existe: true, valor: soma(v => v >= 0) }; muda[178] = { existe: true, valor: soma(v => v < 0) };
      // milésimos de €/h: os W × €/kWh, sem IVA e com o IVA descontado, como nas contas do dinheiro
      if (alvo < 0) muda[21024] = { existe: true, valor: precoDoExcedente.valor == null ? null : Math.round(-alvo * precoDoExcedente.valor) };
    }
  }
  const existeNoMundo = (n) =>!((!exporta() && eDeExportacao(n)) || (!tri() && eDasFases(n)));
  if (j.valores) {
    const inex = new Set(j.inexistentes || []);
    for (const k of Object.keys(j.valores)) {
      const n = Number(k);
      if (!existeNoMundo(n)) { j.valores[k] = null; inex.add(n); continue; }
      if (muda[n]) { j.valores[k] = muda[n].valor; inex.delete(n); }
      // um derivado nasce quando nasceu a fonte dele (a hora de uma máxima, por exemplo)
      const d = tri() && MAPA_DERIVADOS.get(n);
      if (d && j.nascimentos && j.nascimentos[d.fonte]) j.nascimentos[k] = j.nascimentos[d.fonte];
    }
    j.inexistentes = [...inex].sort((a, b) => a - b);
  } else if (j.dados) {
    for (const d of j.dados) {
      if (!existeNoMundo(d.numero)) { d.existe = false; d.valor = null; d.texto = null; continue; }
      const m = muda[d.numero]; if (!m) continue;
      d.existe = true; d.valor = m.valor;
      d.texto = m.texto || (m.valor == null ? null : String(m.valor));
    }
    if (pedidos.ocultar) j.dados = j.dados.filter(d => d.existe);
  }
  // os números que só se pediram por causa das fontes saem
  if (pedidos.extra.length) {
    if (j.valores) for (const n of pedidos.extra) { delete j.valores[n]; if (j.nascimentos) delete j.nascimentos[n]; }
    if (j.dados) j.dados = j.dados.filter(d => !pedidos.extra.includes(d.numero));
  }
  return JSON.stringify(j);
}

// Os registos: as famílias trifásicas fazem-se das monofásicas.
const be16 = (b, o) => b.readUInt16BE(o), be32 = (b, o) => b.readUInt32BE(o);
// A aparente de um registo (a importada, a exportada e os segundos a importar, em 4 B), vezes um peso.
// O formato está no motor_eletrico.h. Sem exportação no mundo, vai toda para a importada.
const ESCALOES_VA = [[7800, 55000, 500], [7000, 15000, 50], [5000, 5000, 5], [0, 0, 1]];
const lerVa = c => { const e = ESCALOES_VA.find(x => c >= x[0]); return e[1] + (c - e[0]) * e[2]; };
const codigoVa = va => { const e = ESCALOES_VA.find(x => va >= x[1]); return Math.min(8190, e[0] + Math.round((va - e[1]) / e[2])); };
function pesarAparente(x, p) {
  let i = lerVa(x >>> 19), e = lerVa((x >>> 6) & 0x1FFF), seg = x & 0x3F;
  if (!exporta()) { if (seg === 63) i = Math.max(i, e); else { i += e; seg = 60; } e = 0; }
  return ((codigoVa(i * p) << 19) | (codigoVa(e * p) << 6) | seg) >>> 0;
}
function simularRegistos(familia, cru) {
  const SEM16 = 0xFFFF, SEM32 = 0xFFFFFFFF;
  if (familia === 'energia') {
    if (exporta()) return cru;
    // sem exportação, o A− fica parado no primeiro valor conhecido
    const out = Buffer.from(cru); let fixo = null;
    for (let o = 0; o + 8 <= out.length; o += 8) { const m = be32(out, o + 4); if (m === SEM32) continue; if (fixo == null) fixo = m; out.writeUInt32BE(fixo, o + 4); }
    return out;
  }
  if (familia === 'tri_energia') {
    const n = cru.length / 8, out = Buffer.alloc(n * 24, 0xFF); let fixo = null;
    for (let i = 0; i < n; i++) {
      const p = be32(cru, i * 8); let m = be32(cru, i * 8 + 4);
      if (!exporta() && m !== SEM32) { if (fixo == null) fixo = m; m = fixo; }
      for (let f = 0; f < 3; f++) {
        if (p !== SEM32) out.writeUInt32BE(Math.round(p * PESOS_DO_A_MAIS[f]), i * 24 + f * 4);
        if (m !== SEM32) out.writeUInt32BE(Math.round(m * PESOS_DO_A_MENOS[f]), i * 24 + 12 + f * 4);
      }
    }
    return out;
  }
  if ((familia === 'mono_eletrico' || familia === 'mono_extremos') && !exporta()) {
    const out = Buffer.from(cru), tam = familia === 'mono_eletrico' ? 6 : 8;
    for (let o = tam - 4; o + 4 <= out.length; o += tam) if (be32(out, o) !== SEM32) out.writeUInt32BE(pesarAparente(be32(out, o), 1), o);
    return out;
  }
  if (familia === 'tri_eletrico') {
    const n = cru.length / 6, out = Buffer.alloc(n * 18, 0xFF);
    for (let i = 0; i < n; i++) {
      const v = be16(cru, i * 6), s = be32(cru, i * 6 + 2);
      for (let f = 0; f < 3; f++) {
        if (v !== SEM16) out.writeUInt16BE(v + DESVIO_DA_TENSAO[f], i * 18 + f * 2);
        if (s !== SEM32) out.writeUInt32BE(pesarAparente(s, PESOS_DA_APARENTE[f]), i * 18 + 6 + f * 4);
      }
    }
    return out;
  }
  if (familia === 'tri_extremos') {
    const n = cru.length / 8, out = Buffer.alloc(n * 28, 0xFF);
    for (let i = 0; i < n; i++) {
      const vmin = be16(cru, i * 8), vmax = be16(cru, i * 8 + 2), s = be32(cru, i * 8 + 4);
      for (let f = 0; f < 3; f++) {
        if (vmin !== SEM16) out.writeUInt16BE(vmin + DESVIO_DA_TENSAO[f], i * 28 + f * 4);
        if (vmax !== SEM16) out.writeUInt16BE(vmax + DESVIO_DA_TENSAO[f], i * 28 + f * 4 + 2);
        if (s !== SEM32) out.writeUInt32BE(pesarAparente(s, PESOS_DA_APARENTE[f] * 1.1), i * 28 + 12 + f * 4);
      }
      if (s !== SEM32) out.writeUInt32BE(pesarAparente(s, 1), i * 28 + 24);
    }
    return out;
  }
  return cru;
}
const FONTE_DA_FAMILIA = { tri_energia: 'energia', tri_eletrico: 'mono_eletrico', tri_extremos: 'mono_extremos' };

async function passarApi(req, res, corpo) {
  const u = url.parse(req.url, true);
  let caminho = req.url;
  const simula = mundo !== 'mono_exp' || sentido !== 'mostrador';
  let pedidos = null, familia = null;

  if (simula && u.pathname === '/api/estados' && (u.query.formato || 'json') === 'json') {
    // pedem-se também as fontes dos derivados, e sem o ocultar, que se aplica aqui
    const q = { ...u.query }; pedidos = { extra: [], ocultar: q.ocultar === '1' }; delete q.ocultar;
    if (q.numeros) {
      const ns = q.numeros.split(',').map(Number), set = new Set(ns);
      for (const n of ns) { const d = MAPA_DERIVADOS.get(n); if (d && !set.has(d.fonte)) { set.add(d.fonte); pedidos.extra.push(d.fonte); } }
      if ([1001, 1002, 1003, 1004, 21024].some(n => ns.includes(n)) && !set.has(1001)) { set.add(1001); pedidos.extra.push(1001); }
      if (ns.includes(1001) || ns.includes(121)) for (const x of [121, 122, 177, 178, 1005, 1001]) if (!set.has(x)) { set.add(x); pedidos.extra.push(x); }
      q.numeros = [...set].join(',');
    }
    caminho = u.pathname + '?' + new URLSearchParams(q).toString();
  }
  if (simula && u.pathname === '/api/ler') {
    familia = u.query.familia;
    if (tri() && FONTE_DA_FAMILIA[familia]) caminho = u.pathname + '?' + new URLSearchParams({ ...u.query, familia: FONTE_DA_FAMILIA[familia] }).toString();
    else if (tri() && ['mono_eletrico', 'mono_extremos'].includes(familia)) familia = 'vazio';
    else if (!tri() && ['tri_energia', 'tri_eletrico', 'tri_extremos'].includes(familia)) familia = 'vazio';
  }

  // O Mostrador às vezes não responde a um pedido (corta-o, ou não o aceita): um GET tenta-se outra vez.
  let r = await aoMostrador(req.method, caminho, corpo, req.headers);
  if (r.codigo === 502 && req.method === 'GET') r = await aoMostrador(req.method, caminho, corpo, req.headers);
  let saida = r.corpo;
  if (r.codigo === 200 && pedidos && sentido === 'exportar') await lerPrecoDoExcedente();
  if (r.codigo === 200 && pedidos) saida = Buffer.from(simularEstados(r.corpo.toString('utf8'), pedidos), 'utf8');
  if (r.codigo === 200 && familia === 'vazio') saida = Buffer.alloc(r.corpo.length, 0xFF);
  else if (r.codigo === 200 && familia) saida = simularRegistos(familia, r.corpo);
  if (r.codigo === 200 && simula && tri() && u.pathname === '/api/ficheiros' && (u.query.formato || 'json') === 'json')
    saida = Buffer.from(r.corpo.toString('utf8').replace(/"mono-(eletrico|extremos)-/g, '"tri-$1-'), 'utf8');
  res.writeHead(r.codigo, { 'Content-Type': r.tipo, 'Cache-Control': 'no-store', 'X-Mundo': mundo });
  res.end(saida);
}

// ───────────── o servidor ─────────────
function servirFicheiro(req, res) {
  let p = decodeURIComponent(url.parse(req.url).pathname);
  if (p === '/') p = '/index.html';
  const f = path.normalize(path.join(RAIZ, p));
  if (!f.startsWith(RAIZ + path.sep)) { res.writeHead(403); return res.end(); }
  fs.readFile(f, (e, dados) => {
    if (e) { res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' }); return res.end('Não existe: ' + p); }
    res.writeHead(200, { 'Content-Type': TIPOS[path.extname(f).toLowerCase()] || 'application/octet-stream', 'Cache-Control': 'no-cache' });
    res.end(dados);
  });
}

http.createServer((req, res) => {
  const partes = [];
  req.on('data', d => partes.push(d));
  req.on('end', async () => {
    const corpo = partes.length ? Buffer.concat(partes) : null;
    const u = url.parse(req.url, true);
    try {
      if (u.pathname === '/simular') {
        // GET diz o mundo; POST ?mundo=… muda-o. Só existe no PC: a página só mostra a escolha quando o encontra.
        if (req.method === 'POST' && MUNDOS.includes(u.query.mundo)) { mundo = u.query.mundo; console.log('Mundo:', mundo); }
        if (req.method === 'POST' && SENTIDOS.includes(u.query.sentido)) { sentido = u.query.sentido; console.log('Sentido:', sentido); }
        res.writeHead(200, { 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store' });
        return res.end(JSON.stringify({ mundo, mundos: MUNDOS, sentido, sentidos: SENTIDOS, mostrador: MOSTRADOR }));
      }
      if (u.pathname.startsWith('/api')) return await passarApi(req, res, corpo);
      servirFicheiro(req, res);
    } catch (e) {
      res.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' }); res.end(String(e && e.stack || e));
    }
  });
}).listen(PORTA, () => {
  console.log(`A página em http://localhost:${PORTA}  (o /api vai para ${MOSTRADOR}; mundo: ${mundo})`);
});
