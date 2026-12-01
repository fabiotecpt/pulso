// O núcleo da página: a moldura (a barra de ícones e a secção aberta), o tema, o acesso à API,
// o mundo em vigor e as peças que as secções partilham. Cada secção vive no seu ficheiro e
// regista-se aqui com Pulso.seccao({...}); nenhuma secção chama outra.
'use strict';
const Pulso = (() => {
  const P = {};
  document.documentElement.lang = 'pt-PT';

  // ───────────── peças do DOM ─────────────
  function h(tag, attrs, ...kids) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v == null || v === false) continue;
      if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
      else if (k === 'class') e.className = v;
      else if (k === 'style' && typeof v === 'object') Object.assign(e.style, v);
      else e.setAttribute(k, v === true ? '' : v);
    }
    for (const k of kids.flat(9)) { if (k == null || k === false) continue; e.append(k.nodeType ? k : document.createTextNode(String(k))); }
    return e;
  }
  const add = (el, ...kids) => { for (const k of kids.flat(9)) if (k != null && k !== false) el.append(k); return el; };
  const troca = (el, ...kids) => { el.replaceChildren(); return add(el, ...kids); };
  P.h = h; P.add = add; P.troca = troca;

  // ───────────── os ícones ─────────────
  const ICON = {
    agora: '<path d="M2 12h4l2.5-6 4 12 3-9 2 3H22"/>',
    energia: '<path d="M13 2 4 14h7l-1 8 9-12h-7z"/>',
    tensao: '<path d="M2 12c2.5-6 5-6 7.5 0s5 6 7.5 0 3.5-4 5-2"/>',
    potencia: '<path d="M4 17a8 8 0 1 1 16 0"/><path d="m12 17 4-5"/><circle cx="12" cy="17" r="1"/>',
    custos: '<path d="M17 6.5A6.5 6.5 0 1 0 17 17.5"/><path d="M4 10h9M4 14h9"/>',
    tarifarios: '<path d="M20.6 13.4 13.4 20.6a2 2 0 0 1-2.8 0L3 13V3h10l7.6 7.6a2 2 0 0 1 0 2.8z"/><circle cx="7.5" cy="7.5" r="1.5"/>',
    ambiente: '<path d="M10 14V5a2 2 0 1 1 4 0v9a4 4 0 1 1-4 0z"/><path d="M12 9v6"/>',
    contador: '<rect x="4" y="3" width="16" height="18" rx="2"/><rect x="7" y="6" width="10" height="5" rx="1"/><path d="M8 15h.01M12 15h.01M16 15h.01M8 18h8"/>',
    config: '<circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06A1.65 1.65 0 0 0 4.68 15a1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06A1.65 1.65 0 0 0 9 4.68a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06A1.65 1.65 0 0 0 19.4 9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/>',
    sol: '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/>',
    lua: '<path d="M21 12.8A9 9 0 1 1 11.2 3a7 7 0 0 0 9.8 9.8z"/>',
    auto: '<circle cx="12" cy="12" r="9"/><path d="M12 3a9 9 0 0 1 0 18z" fill="currentColor"/>',
    antes: '<path d="m15 18-6-6 6-6"/>', depois: '<path d="m9 18 6-6-6-6"/>',
    pulso: '<path d="M2 12h4l2.5-6 4 12 3-9 2 3H22"/>',
    telemovel: '<rect x="6" y="2" width="12" height="20" rx="2.5"/><path d="M11 18h2"/>'
  };
  P.svg = (n, tam = 20) => {
    const s = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    s.setAttribute('viewBox', '0 0 24 24'); s.setAttribute('width', tam); s.setAttribute('height', tam);
    s.setAttribute('fill', 'none'); s.setAttribute('stroke', 'currentColor'); s.setAttribute('stroke-width', '1.9');
    s.setAttribute('stroke-linecap', 'round'); s.setAttribute('stroke-linejoin', 'round'); s.setAttribute('aria-hidden', 'true');
    s.innerHTML = ICON[n] || ''; return s;
  };

  // ───────────── o armazenamento do browser (só conveniências deste aparelho) ─────────────
  P.ler = (k, def) => { try { const v = JSON.parse(localStorage.getItem('pulso.' + k)); return v == null ? def : v; } catch (e) { return def; } };
  P.guardar = (k, v) => { try { localStorage.setItem('pulso.' + k, JSON.stringify(v)); } catch (e) {} };

  // ───────────── os números ─────────────
  // Só algarismos e a vírgula; nunca o sinal menos (quem mostra diz "injetada" ou "a receber").
  P.num = (v, casas = 0, minCasas) => v == null || !isFinite(v) ? '—' :
    Math.abs(v).toLocaleString('pt-PT', { minimumFractionDigits: minCasas ?? casas, maximumFractionDigits: casas });
  P.kwh = wh => P.num(wh / 1000, 1);                       // os kWh com 1 casa
  P.eur = (centimos) => P.num(centimos / 100, 2, 2) + ' €';
  P.potencia = w => Math.abs(w) >= 10000 ? P.num(w / 1000, 1) + ' kW' : P.num(w) + ' W';

  // ───────────── a API ─────────────
  async function pedir(caminho, opcoes = {}) {
    let r;
    try { r = await fetch(caminho, { cache: 'no-store', ...opcoes }); }
    catch (e) { throw new Error('Sem resposta do Mostrador'); }
    if (!r.ok) { const t = await r.text().catch(() => ''); throw new Error(`${r.status}: ${t.slice(0, 200) || r.statusText}`); }
    return r;
  }
  const api = {};
  api.json = async c => (await pedir(c)).json();
  api.texto = async c => (await pedir(c)).text();
  api.binario = async c => new Uint8Array(await (await pedir(c)).arrayBuffer());
  api.post = async (c, corpo, tipo = 'application/json') => (await pedir(c, { method: 'POST', body: corpo, headers: { 'Content-Type': tipo } })).text();

  // O relógio do Mostrador: a página conta o tempo pelo dele, e não pelo do aparelho.
  let desvioDoRelogio = 0;
  const acertar = iso => { if (iso) desvioDoRelogio = Date.parse(iso) - Date.now(); };
  P.agoraUtc = () => Math.floor((Date.now() + desvioDoRelogio) / 1000);

  // Os estados pela forma compacta, até 64 números por pedido. Devolve { v: {n: valor}, inexistentes: Set }.
  api.estados = async (numeros) => {
    const ns = [...new Set(numeros)], v = {}, inex = new Set();
    for (let i = 0; i < ns.length; i += 64) {
      const j = await api.json('/api/estados?forma=compacta&tempo=iso&numeros=' + ns.slice(i, i + 64).join(','));
      acertar(j.agoraIso); Object.assign(v, j.valores); (j.inexistentes || []).forEach(n => inex.add(n));
    }
    return { v, inexistentes: inex };
  };
  // A descrição de cada dado (o rótulo, a unidade, as casas, as opções), pedida uma vez por número.
  const catalogo = new Map();
  api.descrever = async (numeros) => {
    const falta = [...new Set(numeros)].filter(n => !catalogo.has(n));
    for (let i = 0; i < falta.length; i += 64) {
      const j = await api.json('/api/estados?forma=descritiva&numeros=' + falta.slice(i, i + 64).join(','));
      for (const d of j.dados) catalogo.set(d.numero, d);
    }
    return numeros.map(n => catalogo.get(n));
  };
  P.descricao = n => catalogo.get(n);
  // Um valor escrito pela linha dele: as casas e a unidade; uma opção pelo rótulo.
  P.textoDe = (n, valor, { unidade = true } = {}) => {
    const d = catalogo.get(n); if (valor == null) return '—';
    if (!d) return String(valor);
    if (d.tipo === 'booleano') return valor ? 'Sim' : 'Não';
    if (d.tipo === 'opcao') { const o = (d.opcoes || []).find(o => o.texto === valor); return o ? o.rotulo : (d.valor === valor && d.texto ? d.texto.replace(/ \(\d+\)$/, '') : String(valor)); }
    if (typeof valor !== 'number') return String(valor);
    const casas = d.decimais || 0, x = valor / Math.pow(10, casas);
    // Aqui o sinal conta (o sinal da STA em dBm), e escreve-se com o menos tipográfico.
    return (x < 0 ? '−' : '') + P.num(x, casas, casas) + (unidade && d.unidade ? ' ' + d.unidade : '');
  };
  P.api = api;

  // ───────────── o mundo em vigor ─────────────
  // O que o Mostrador sabe do contador: decide o que cada gráfico mostra (a página, nas gerais).
  const M = { pronto: false, tri: false, exporta: true, kva: null, ciclo: 'diario', regiao: 'continente', opcao: null, versao: '' };
  P.mundo = M;
  const NUMEROS_DO_MUNDO = [9001, 9002, 9003, 9004, 9006, 3006, 10007, 8001];
  async function lerMundo() {
    await api.descrever(NUMEROS_DO_MUNDO);
    const { v } = await api.estados(NUMEROS_DO_MUNDO);
    Object.assign(M, { pronto: !!v[9001], tri: v[9002] === 'trifasico', exporta: !!v[9003], kva: v[9004] == null ? null : v[9004] / 1000,
      ciclo: v[9006] || 'diario', regiao: v[3006] || 'continente', opcao: v[10007] || null, versao: v[8001] || '' });
    return M;
  }
  P.lerMundo = lerMundo;
  // O fuso da região, para a hora legal no browser (a conversão provisória: a página, nas gerais).
  P.fuso = () => ({ madeira: 'Atlantic/Madeira', acores: 'Atlantic/Azores' })[M.regiao] || 'Europe/Lisbon';

  // ───────────── só no PC: o simulador do abrir.js e a subscrição simulada ─────────────
  P.pc = null;
  async function lerSimulador() {
    try { const r = await fetch('/simular', { cache: 'no-store' }); if (r.ok) P.pc = await r.json(); } catch (e) { P.pc = null; }
  }
  P.mudarMundo = async (m) => {
    await fetch('/simular?mundo=' + encodeURIComponent(m), { method: 'POST' });
    await lerSimulador(); await lerMundo(); abrir(atual, true);
  };
  // A subscrição ainda não existe no Mostrador (pendente na ligacao_remota): até lá, simula-se aqui.
  P.subAtiva = () => P.ler('sim.subscricao', 'ativa') === 'ativa';
  P.MAX_DIAS_SEM_SUBSCRICAO = 31;
  // Ver como num telemóvel: a página abre-se dentro de si própria, numa moldura do tamanho de um
  // telemóvel, para as regras de largura do CSS valerem como lá. Só no PC, e guarda-se neste browser.
  P.TAMANHOS_DE_TELEMOVEL = [[360, 780, 'Pequeno'], [390, 844, 'Médio'], [430, 932, 'Grande']];
  P.telemovel = () => P.ler('sim.telemovel', null);
  P.dentroDaMoldura = window.top !== window;
  P.mudarTelemovel = (tam) => { P.guardar('sim.telemovel', tam); window.top.location.reload(); };
  function montarMoldura(tam) {
    const [l, a] = tam;
    const ir = h('iframe', { src: location.pathname + location.search + location.hash, title: 'A página num telemóvel', class: 'telemovel-ecra', style: `width:${l}px;height:${a}px` });
    // A secção aberta lá dentro fica no endereço de fora, para um recarregar voltar a ela.
    ir.addEventListener('load', () => { try { ir.contentWindow.addEventListener('hashchange', () => history.replaceState(null, '', ir.contentWindow.location.hash)); } catch (e) {} });
    document.body.replaceChildren(h('div', { class: 'telemovel-fundo' },
      h('div', { class: 'telemovel-barra' }, P.svg('telemovel', 18), h('b', {}, 'Como num telemóvel'),
        h('div', { class: 'choice' }, P.TAMANHOS_DE_TELEMOVEL.map(t => h('button', { type: 'button', 'aria-pressed': String(t[0] === l), onclick: () => P.mudarTelemovel(t) }, `${t[2]}, ${t[0]} × ${t[1]}`))),
        h('button', { class: 'btn sm', onclick: () => P.mudarTelemovel(null) }, 'Voltar ao ecrã inteiro')),
      h('div', { class: 'telemovel-caixa' }, ir)));
    // Num ecrã mais baixo do que o telemóvel, a moldura encolhe para caber inteira; lá dentro, as medidas não mudam.
    const caixa = document.querySelector('.telemovel-caixa'), barra = document.querySelector('.telemovel-barra');
    const caber = () => { const k = Math.min(1, (innerHeight - barra.offsetHeight - 52) / (a + 24));
      caixa.style.transform = `scale(${k})`; caixa.style.transformOrigin = 'top center'; caixa.style.marginBottom = `${(a + 24) * (k - 1)}px`; };
    addEventListener('resize', caber); caber();
  }

  // ───────────── o tema ─────────────
  const TEMAS = [['auto', 'Automático', 'auto'], ['light', 'Claro', 'sol'], ['dark', 'Escuro', 'lua']];
  P.TEMAS = TEMAS;
  P.tema = () => P.ler('tema', 'auto');
  function aplicarTema() {
    const t = P.tema(), r = document.documentElement;
    if (t === 'auto') delete r.dataset.theme; else r.dataset.theme = t;
    document.dispatchEvent(new CustomEvent('pulso:tema'));
  }
  P.mudarTema = t => { P.guardar('tema', t); aplicarTema(); desenharBarra(); };
  matchMedia('(prefers-color-scheme: dark)').addEventListener('change', () => document.dispatchEvent(new CustomEvent('pulso:tema')));
  // As cores das variáveis CSS, para os gráficos.
  P.cor = nome => getComputedStyle(document.documentElement).getPropertyValue('--' + nome).trim();

  // ───────────── as secções e a moldura ─────────────
  const SECCOES = [];
  P.seccao = s => SECCOES.push(s);
  let atual = null, limpezas = [];
  // Um temporizador ou um ouvinte que morre quando a secção fecha.
  P.cada = (ms, fn) => { const id = setInterval(fn, ms); limpezas.push(() => clearInterval(id)); return id; };
  P.aoFechar = fn => limpezas.push(fn);

  function botao(s) {
    return h('button', { 'aria-current': atual === s.id ? 'page' : null, title: s.rotulo, 'aria-label': s.rotulo,
      onclick: () => { location.hash = s.id; } }, P.svg(s.icone, 22), h('span', { class: 'lab' }, s.curto || s.rotulo));
  }
  function desenharBarra() {
    const cima = SECCOES.filter(s => !s.fundo), baixo = SECCOES.filter(s => s.fundo);
    const [, rot, ico] = TEMAS.find(t => t[0] === P.tema());
    const i = TEMAS.findIndex(t => t[0] === P.tema());
    troca(document.getElementById('rail'),
      h('div', { class: 'marca', title: 'Pulso' }, P.svg('pulso', 26)),
      cima.map(botao),
      h('div', { class: 'fundo' }, baixo.map(botao),
        // Só no PC: ver a página como num telemóvel, ou voltar ao ecrã inteiro.
        P.pc ? h('button', { title: P.dentroDaMoldura ? 'Voltar ao ecrã inteiro' : 'Ver como num telemóvel', 'aria-label': P.dentroDaMoldura ? 'Voltar ao ecrã inteiro' : 'Ver como num telemóvel',
          onclick: () => P.mudarTelemovel(P.dentroDaMoldura ? null : P.TAMANHOS_DE_TELEMOVEL[1]) }, P.svg('telemovel', 20), h('span', { class: 'lab' }, P.dentroDaMoldura ? 'Inteiro' : 'Telemóvel')) : null,
        h('button', { title: 'Tema: ' + rot + ' (mudar)', 'aria-label': 'Tema: ' + rot, onclick: () => P.mudarTema(TEMAS[(i + 1) % 3][0]) },
          P.svg(ico, 20), h('span', { class: 'lab' }, rot))));
  }

  // O título de cada secção, com o aviso do mundo simulado.
  P.cabeca = (titulo, sub, ...direita) => h('div', { class: 'cabeca' },
    h('div', { class: 't' }, h('h2', {}, titulo), sub ? h('small', {}, sub) : null),
    h('div', { class: 'row' }, direita,
      P.pc && P.pc.mundo !== 'mono_exp' ? h('span', { class: 'aviso-mundo', title: 'Simulado pelo abrir.js: os dados das fases e da exportação são inventados a partir da bancada' }, 'Mundo simulado: ' + P.nomeDoMundo(P.pc.mundo)) : null));
  P.nomeDoMundo = m => ({ mono: 'monofásico sem exportação', mono_exp: 'monofásico com exportação', tri: 'trifásico sem exportação', tri_exp: 'trifásico com exportação' })[m] || m;
  P.carregar = (texto = 'A ler do Mostrador…') => h('div', { class: 'carregar' }, texto);
  P.falha = e => h('div', { class: 'falha', role: 'alert' }, 'Não foi possível ler do Mostrador. ', h('span', { style: 'font-weight:400' }, e && e.message || String(e)));

  async function abrir(id, forcar) {
    const s = SECCOES.find(x => x.id === id) || SECCOES[0];
    if (s.id === atual && !forcar) return;
    limpezas.forEach(f => { try { f(); } catch (e) {} }); limpezas = [];
    atual = s.id; desenharBarra();
    document.title = s.rotulo + ' · Pulso';
    const v = document.getElementById('view'); v.replaceChildren();
    document.getElementById('main').scrollTop = 0;
    try { await s.abrir(v); } catch (e) { console.error(e); add(v, P.falha(e)); }
  }
  P.reabrir = () => abrir(atual, true);

  P.arrancar = async () => {
    aplicarTema(); desenharBarra();
    const v = document.getElementById('view'); troca(v, P.carregar());
    await lerSimulador();
    if (P.pc && P.telemovel() && !P.dentroDaMoldura) { aplicarTema(); return montarMoldura(P.telemovel()); }
    if (P.pc) desenharBarra();
    try { await lerMundo(); } catch (e) { troca(v, P.falha(e)); }
    // O mundo relê-se de minuto a minuto: a opção tarifária muda quando muda o tarifário atual.
    setInterval(() => lerMundo().catch(() => {}), 60000);
    const ir = () => abrir(location.hash.slice(1) || 'agora');
    window.addEventListener('hashchange', ir); ir();
  };
  return P;
})();
