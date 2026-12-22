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
    agora: '<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3 2"/>',
    armazenamento: '<ellipse cx="12" cy="5.5" rx="8" ry="3"/><path d="M4 5.5v13c0 1.66 3.58 3 8 3s8-1.34 8-3v-13"/><path d="M4 12c0 1.66 3.58 3 8 3s8-1.34 8-3"/>',
    recolher: '<path d="M11 17l-5-5 5-5M18 17l-5-5 5-5"/>', expandir: '<path d="M13 17l5-5-5-5M6 17l5-5-5-5"/>',
    info: '<circle cx="12" cy="12" r="9"/><path d="M12 11v5M12 8h.01"/>',
    mais: '<circle cx="12" cy="12" r="9"/><path d="M12 8v8M8 12h8"/>', menos: '<circle cx="12" cy="12" r="9"/><path d="M8 12h8"/>',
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
  // A aparente: até 9999 VA de potência contratada, tudo em VA; acima disso, tudo em kVA com três casas,
  // para os valores se compararem uns com os outros e se lerem até à unidade.
  P.uniAparente = () => M.kva != null && M.kva * 1000 > 9999 ? 'kVA' : 'VA';
  P.aparente = va => va == null ? '—' : P.uniAparente() === 'kVA' ? P.num(va / 1000, 3, 3) : P.num(va);
  P.potencia = w => Math.abs(w) >= 10000 ? P.num(w / 1000, 1) + ' kW' : P.num(w) + ' W';

  // ───────────── a API ─────────────
  async function pedir(caminho, opcoes = {}) {
    let r;
    try { r = await fetch(caminho, { cache: 'no-store', ...opcoes }); }
    catch (e) { throw new Error('Sem resposta do aparelho'); }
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

  // Os estados pela forma compacta, até LOTE números por pedido. Devolve { v: {n: valor}, inexistentes: Set,
  // nascimentos: {n: ISO} }: o nascimento é o instante em que o valor foi obtido, nos dados que o declaram.
  // O Mostrador aceita endereços até 512 caracteres: 64 números de 5 algarismos cabem. Só no PC o lote
  // é de 32, porque o simulador do abrir.js junta a cada pedido os números de onde inventa outros.
  const LOTE = () => P.pc ? 32 : 64;
  api.estados = async (numeros) => {
    const ns = [...new Set(numeros)], v = {}, inex = new Set(), nasc = {}, n = LOTE();
    for (let i = 0; i < ns.length; i += n) {
      const j = await api.json('/api/estados?forma=compacta&tempo=iso&numeros=' + ns.slice(i, i + n).join(','));
      acertar(j.agoraIso); Object.assign(v, j.valores); Object.assign(nasc, j.nascimentos || {}); (j.inexistentes || []).forEach(n => inex.add(n));
    }
    return { v, inexistentes: inex, nascimentos: nasc };
  };
  // A descrição de cada dado (o rótulo, a unidade, as casas, as opções), pedida uma vez por número.
  const catalogo = new Map();
  api.descrever = async (numeros) => {
    const falta = [...new Set(numeros)].filter(n => !catalogo.has(n));
    for (let i = 0, n = LOTE(); i < falta.length; i += n) {
      const j = await api.json('/api/estados?forma=descritiva&numeros=' + falta.slice(i, i + n).join(','));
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
  // A subscrição vem com ele: a subscricaoAtiva (18022), sem valor conta como inativa, e a
  // subscricaoValidaAteEmUtc (18021), em ISO. É a mesma em casa e pelo servidor (a subscrição, nas gerais).
  const M = { pronto: false, tri: false, exporta: true, kva: null, ciclo: 'diario', regiao: 'continente', opcao: null, versao: '',
    subscricao: false, subscricaoAte: null, icp: { exportacao: false, soASoma: true, somaAte: 6900 } };
  P.mundo = M;
  const NUMEROS_DO_MUNDO = [9001, 9002, 9003, 9004, 9006, 3006, 10007, 8001, 18021, 18022, 15008, 15009, 15017];
  async function lerMundo() {
    await api.descrever(NUMEROS_DO_MUNDO);
    const { v } = await api.estados(NUMEROS_DO_MUNDO);
    Object.assign(M, { pronto: !!v[9001], tri: v[9002] === 'trifasico', exporta: !!v[9003], kva: v[9004] == null ? null : v[9004] / 1000,
      // A opção do tarifário atual vem do firmware no feminino ("tri_horaria"); a página usa a forma dos
      // tarifários ("tri_horario") em todo o lado, e traduz-se aqui, uma vez.
      ciclo: v[9006] || 'diario', regiao: v[3006] || 'continente', opcao: v[10007] ? String(v[10007]).replace(/_horaria$/, '_horario') : null, versao: v[8001] || '',
      subscricao: v[18022] === true, subscricaoAte: v[18021] || null,
      icp: { exportacao: v[15008] === true, soASoma: v[15009] !== false, somaAte: v[15017] ?? 6900 } });
    return M;
  }
  // O limite de cada fase no ICP, do Mostrador (limiteDoIcpPorFase, 15089): não existe quando as fases não
  // contam. Para outras contratadas, as regras vêm do motor (placa_na_pagina.js).
  P.LIMITE_POR_FASE = 15089;
  // A aparente de uma série (0 é o total, 1 a 3 as fases), como o contador a trata: a consumir e a injetar em
  // separado, sem nunca as somar. Mostra-se só o consumo, ou o maior dos dois sentidos se o contador controlar a
  // exportação; a casa que só injeta mostra o que injeta. conta é a parte que se compara com a contratada.
  // x são os valores dos NUMEROS_DA_APARENTE. O total vem dos dois valores do contador; num que não os dê, das fases.
  P.NUMEROS_DA_APARENTE = [177, 178, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008];
  P.aparenteAgora = (x, f) => {
    const da = i => x[1005 + i] == null ? null : x[1001 + i] < 0 ? [0, x[1005 + i]] : [x[1005 + i], 0];
    let s = da(f);
    if (!f && x[177] != null) s = [x[177], x[178] || 0];
    else if (!f && M.tri && [1, 2, 3].every(da)) s = [1, 2, 3].map(da).reduce((a, b) => [a[0] + b[0], a[1] + b[1]]);
    if (!s) return { va: null, conta: null, injeta: false };
    const injeta = M.icp.exportacao ? s[1] > s[0] : !s[0] && s[1] > 0;
    return { va: s[injeta ? 1 : 0], conta: M.icp.exportacao ? Math.max(...s) : s[0], injeta };
  };
  // O que conta para a contratada, para um ⓘ: o nome do controlo é o rótulo do 15008, o mesmo da Configuração
  // (quem o mostrar pede antes a descrição dele).
  P.textoDoQueConta = () => {
    const r = (P.descricao(15008) || {}).rotulo, nome = r ? `«${r}»` : 'controlo da exportação';
    return M.icp.exportacao
      ? `Contam a potência consumida e a injetada, porque o ${nome} está ligado. O contador vigia cada uma em separado, e mostra-se a maior.`
      : `Conta só a potência consumida, porque o ${nome} está desligado: o contador não corta a luz pela potência injetada.`;
  };
  // O sentido de um máximo publicado (o sentidoDaAparente, no número seguinte ao da origem), em texto. Só se
  // diz com o controlo da exportação ligado: sem ele, o máximo é sempre do consumo.
  P.sentidoDoMaximo = s => !M.exporta || !M.icp.exportacao || !s ? null : s === 'injetada' ? 'a injetar' : 'a consumir';
  // O sentido da aparente de agora (P.aparenteAgora), em texto. A injetar diz-se sempre; a consumir, só com o
  // controlo da exportação ligado, porque sem ele é o caso de sempre.
  P.sentidoAgora = a => !M.exporta || !a.va ? null : a.injeta ? 'a injetar' : M.icp.exportacao ? 'a consumir' : null;
  // Quando aconteceu um máximo, pelo nascimento dele: só a hora se foi hoje, e o dia e a hora se não.
  P.quandoDoMaximo = iso => {
    if (!iso) return null;
    const ms = Date.parse(iso), hora = P.horaLegal(ms, { hour: '2-digit', minute: '2-digit' });
    const dia = o => P.horaLegal(o, { year: 'numeric', month: '2-digit', day: '2-digit' });
    // O dia e o mês pedem-se em separado: juntos, o pt-PT escreve 17/11, e não 17 nov.
    return dia(ms) === dia(P.agoraUtc() * 1000) ? `às ${hora}` : `${P.horaLegal(ms, { day: 'numeric' })} ${P.horaLegal(ms, { month: 'short' })}, ${hora}`;
  };
  // A bolinha do "Ao vivo": diz a idade da leitura sem mostrar números. Pisca quando chega uma leitura nova
  // do contador (muda o nascimento da potenciaAtiva, 1001), fica cinzenta quando a leitura tem mais de
  // IDADE_MAXIMA_S, e vermelha quando o Mostrador não responde (falhou).
  P.aoVivo = () => {
    const IDADE_MAXIMA_S = 30, ponto = h('span', { class: 'ponto-vivo' }), texto = h('span', {}, 'Ao vivo');
    const el = h('span', { class: 'vivo' }, ponto, texto);
    let ultimo = null;
    el.leu = nascimento => {
      const idade = nascimento ? P.agoraUtc() - Date.parse(nascimento) / 1000 : Infinity;
      ponto.classList.remove('parado');
      ponto.classList.toggle('velho', idade > IDADE_MAXIMA_S);
      texto.textContent = idade > IDADE_MAXIMA_S ? 'Sem leituras novas' : 'Ao vivo';
      if (nascimento && nascimento !== ultimo) {
        ultimo = nascimento;
        ponto.classList.remove('pisca'); void ponto.offsetWidth; ponto.classList.add('pisca');
      }
    };
    el.falhou = () => { ponto.classList.remove('velho'); ponto.classList.add('parado'); texto.textContent = 'Sem resposta'; };
    return el;
  };
  P.lerMundo = lerMundo;
  // O fuso da região, para a hora legal no browser (a conversão provisória: a página, nas gerais).
  P.fuso = () => ({ madeira: 'Atlantic/Madeira', acores: 'Atlantic/Azores' })[M.regiao] || 'Europe/Lisbon';

  // ───────────── a subscrição ─────────────
  // O que a subscrição dá, num sítio só: o balão de cada marca lê esta lista.
  P.FUNCIONALIDADES_DA_SUBSCRICAO = [
    'A comparação com as ofertas do mercado',
    'A potência contratada recomendada',
    'Os intervalos de mais de 31 dias de uma vez',
    'A cópia de segurança automática dos dados'
  ];
  // Só no PC, o simulador pode forçá-la ativa ou inativa, para ensaiar; de resto, manda o Mostrador.
  P.subscricaoForcada = () => P.pc ? P.ler('sim.subscricao', 'mostrador') : 'mostrador';
  P.subAtiva = () => { const f = P.subscricaoForcada(); return f === 'mostrador' ? M.subscricao : f === 'ativa'; };
  // A marca: "Subscrição ativa até …" ou "Subscrição inativa", com o balão das funcionalidades.
  P.marcaDaSubscricao = () => {
    const ativa = P.subAtiva(), ate = ativa && P.subscricaoForcada() === 'mostrador' && M.subscricaoAte ? Date.parse(M.subscricaoAte) : null;
    const texto = ativa ? 'Subscrição ativa' + (ate ? ' até ' + new Date(ate).toLocaleDateString('pt-PT', { timeZone: P.fuso() }) : '') : 'Subscrição inativa';
    const balao = h('div', { class: 'balao', role: 'tooltip' },
      h('b', {}, ativa ? 'Com a sua subscrição' : 'Com a subscrição'),
      h('ul', {}, P.FUNCIONALIDADES_DA_SUBSCRICAO.map(f => h('li', {}, f))),
      ativa ? null : h('span', {}, 'Subscreva em pulso.fabiotec.pt.'));
    const b = h('button', { type: 'button', class: 'marca-sub com-balao' + (ativa ? ' ativa' : ''), 'aria-expanded': 'false',
      onclick: e => { e.stopPropagation(); const aberto = b.getAttribute('aria-expanded') === 'true'; b.setAttribute('aria-expanded', String(!aberto)); } },
      texto, P.svg('info', 15), balao);
    return b;
  };
  // Um ⓘ com um balão de explicação, com o mesmo comportamento da marca: abre ao passar ou com um toque.
  // abaixo: o balão abre para baixo do título (num cartão do topo da página, para cima sairia do ecrã);
  // fundo: abre por baixo do cartão (para uma linha no fundo dele).
  // solto: abre por baixo do ⓘ, preso ao ecrã e não à página (dentro de uma tabela, que o cortava).
  P.botaoInfo = (texto, { abaixo = false, fundo = false, solto = false } = {}) => {
    const balao = h('div', { class: 'balao' + (abaixo ? ' abaixo' : '') + (fundo ? ' fundo' : '') + (solto ? ' solto' : ''), role: 'tooltip' }, texto);
    // O balão abre para o lado onde cabe: o que sairia pela esquerda da secção (para trás da barra) vira-se.
    const prender = () => {
      const s = b.getBoundingClientRect();
      balao.style.top = s.bottom + 4 + 'px'; balao.style.left = Math.max(8, Math.min(s.left, innerWidth - balao.offsetWidth - 8)) + 'px';
    };
    const virar = () => solto ? prender() : requestAnimationFrame(() => {
      balao.classList.remove('vira');
      const limite = (document.getElementById('main') || document.body).getBoundingClientRect().left;
      if (balao.getBoundingClientRect().left < limite + 4) balao.classList.add('vira');
    });
    const b = h('button', { type: 'button', class: 'info com-balao', 'aria-label': 'Informação', 'aria-expanded': 'false', onmouseenter: virar, onfocus: virar,
      onclick: e => { e.stopPropagation(); b.setAttribute('aria-expanded', String(b.getAttribute('aria-expanded') !== 'true')); virar(); } },
      P.svg('info', 16), balao);
    if (solto) b.prenderBalao = prender;
    return b;
  };
  // Um balão solto à vista acompanha o ⓘ quando a página ou a tabela deslizam.
  document.addEventListener('scroll', () => document.querySelectorAll('.balao.solto').forEach(x => { if (x.offsetWidth) x.parentNode.prenderBalao(); }), { capture: true, passive: true });
  // O que é o ponto de orvalho: no Resumo e no Ambiente.
  P.TEXTO_DO_ORVALHO = 'Quando uma parede ou um vidro está abaixo desta temperatura, a humidade do ar condensa nele.';
  // O que é o consumo fantasma, com as horas da janela (as duas incluídas: 3 e 4 é das 03:00 às 04:59).
  // A janela pode ser a qualquer hora: não se diz se é noite ou dia.
  // Sem valor, o Mostrador ainda não correu uma janela inteira: só a ativa serve, e não se reconstrói.
  P.textoDoFantasma = (ini, fim, semValor) => {
    const hh = n => String(n).padStart(2, '0');
    return (ini == null || fim == null ? 'O consumo mais baixo da casa. ' : `O consumo mais baixo, medido entre as ${hh(ini)}:00 e as ${hh(fim)}:59. `)
      + 'É o que gastam os aparelhos que nunca se desligam: o frigorífico, o router e tudo o que fica em espera.'
      + (semValor ? ' Ainda não foi medido.' : '');
  };
  // Um toque fora fecha o balão aberto (no telemóvel não há rato para o tirar).
  document.addEventListener('click', () => document.querySelectorAll('.com-balao[aria-expanded="true"]').forEach(b => b.setAttribute('aria-expanded', 'false')));

  // ───────────── só no PC: o simulador do abrir.js ─────────────
  P.pc = null;
  async function lerSimulador() {
    try { const r = await fetch('/simular', { cache: 'no-store' }); if (r.ok) P.pc = await r.json(); } catch (e) { P.pc = null; }
  }
  P.mudarMundo = async (m) => {
    await fetch('/simular?mundo=' + encodeURIComponent(m), { method: 'POST' });
    await lerSimulador(); await lerMundo(); abrir(atual, true);
  };
  // O sentido: o do Mostrador, ou forçado a importar ou a exportar (o abrir.js troca o sinal).
  P.mudarSentido = async (s) => {
    await fetch('/simular?sentido=' + encodeURIComponent(s), { method: 'POST' });
    await lerSimulador(); abrir(atual, true);
  };
  P.SENTIDOS = { mostrador: 'O do aparelho', importar: 'A importar', exportar: 'A exportar' };
  P.MAX_DIAS_SEM_SUBSCRICAO = 31;
  // Ver como num telemóvel: a página abre-se dentro de si própria, numa moldura do tamanho de um
  // telemóvel, para as regras de largura do CSS valerem como lá. Só no PC, e guarda-se neste browser.
  P.TAMANHOS_DE_TELEMOVEL = [[360, 780, 'Pequeno'], [390, 844, 'Médio'], [430, 932, 'Grande']];
  P.telemovel = () => P.ler('sim.telemovel', null);
  P.deitado = () => P.ler('sim.deitado', false);
  P.dentroDaMoldura = window.top !== window;
  P.mudarTelemovel = (tam) => { P.guardar('sim.telemovel', tam); window.top.location.reload(); };
  function montarMoldura(tam) {
    const deitado = P.deitado(), [l, a] = deitado ? [tam[1], tam[0]] : tam;
    const ir = h('iframe', { src: location.pathname + location.search + location.hash, title: 'A página num telemóvel', class: 'telemovel-ecra', style: `width:${l}px;height:${a}px` });
    // A secção aberta lá dentro fica no endereço de fora, para um recarregar voltar a ela.
    ir.addEventListener('load', () => { try { ir.contentWindow.addEventListener('hashchange', () => history.replaceState(null, '', ir.contentWindow.location.hash)); } catch (e) {} });
    document.body.replaceChildren(h('div', { class: 'telemovel-fundo' },
      h('div', { class: 'telemovel-barra' }, P.svg('telemovel', 18), h('b', {}, 'Como num telemóvel'),
        h('div', { class: 'choice' }, P.TAMANHOS_DE_TELEMOVEL.map(t => h('button', { type: 'button', 'aria-pressed': String(t[0] === tam[0]), onclick: () => P.mudarTelemovel(t) }, `${t[2]}, ${t[0]} × ${t[1]}`))),
        h('div', { class: 'choice' }, [[false, 'De pé'], [true, 'Deitado']].map(([d, rot]) => h('button', { type: 'button', 'aria-pressed': String(d === deitado),
          onclick: () => { P.guardar('sim.deitado', d); P.mudarTelemovel(tam); } }, rot))),
        h('button', { class: 'btn sm', onclick: () => P.mudarTelemovel(null) }, 'Voltar ao ecrã inteiro')),
      h('div', { class: 'telemovel-caixa' }, ir)));
    // Num ecrã mais baixo do que o telemóvel, a moldura encolhe para caber inteira; lá dentro, as medidas não mudam.
    const caixa = document.querySelector('.telemovel-caixa'), barra = document.querySelector('.telemovel-barra');
    const caber = () => { const k = Math.min(1, (innerHeight - barra.offsetHeight - 52) / (a + 24), (innerWidth - 28) / (l + 24));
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
  // Um temporizador ou um ouvinte que morre quando a secção fecha. A vista é a da secção que o pede: uma
  // secção que já fechou enquanto esperava pelo Monitor não arma temporizadores na secção que a substituiu.
  P.cada = (ms, fn, vista) => {
    if (vista && !vista.isConnected) return null;
    const id = setInterval(fn, ms); limpezas.push(() => clearInterval(id)); return id;
  };
  P.aoFechar = fn => limpezas.push(fn);

  // A barra recolhida mostra só os ícones; por extenso, os ícones e os nomes. Fica guardada neste browser.
  // No telemóvel abre por cima da secção, começa sempre recolhida e fecha ao escolher uma.
  // Um telemóvel deitado é largo, mas baixo: conta também como telemóvel.
  const larguraDeTelemovel = matchMedia('(max-width:640px), (max-height:480px)'), noTelemovel = () => larguraDeTelemovel.matches;
  let abertaNoTelemovel = false;
  P.barraAberta = () => noTelemovel() ? abertaNoTelemovel : P.ler('barra', true);
  P.mudarBarra = aberta => { if (noTelemovel()) abertaNoTelemovel = aberta; else P.guardar('barra', aberta); desenharBarra(); };
  larguraDeTelemovel.addEventListener('change', () => { abertaNoTelemovel = false; desenharBarra(); });
  // No telemóvel, um toque na secção fecha a barra aberta por cima dela.
  document.getElementById('main')?.addEventListener('click', () => { if (noTelemovel() && abertaNoTelemovel) P.mudarBarra(false); });
  // Um botão da barra: o ícone e o nome; recolhida, o nome fica só na dica.
  const itemDaBarra = (rotulo, icone, onclick, extra = {}) => h('button', { title: rotulo, 'aria-label': rotulo, onclick, ...extra },
    P.svg(icone, 22), h('span', { class: 'lab' }, rotulo));
  function botao(s) {
    return itemDaBarra(s.rotulo, s.icone, () => { location.hash = s.id; if (noTelemovel()) P.mudarBarra(false); }, { 'aria-current': atual === s.id ? 'page' : null });
  }
  function desenharBarra() {
    const cima = SECCOES.filter(s => !s.fundo), baixo = SECCOES.filter(s => s.fundo);
    const [, rot, ico] = TEMAS.find(t => t[0] === P.tema());
    const i = TEMAS.findIndex(t => t[0] === P.tema()), aberta = P.barraAberta(), app = document.querySelector('.app');
    if (!app) return;   // a moldura do telemóvel (só no PC) substituiu a página
    app.classList.toggle('barra-aberta', aberta);
    troca(document.getElementById('rail'),
      h('div', { class: 'marca' }, h('span', { class: 'nome' }, 'Pulso'), P.svg('pulso', 24)),
      itemDaBarra(aberta ? 'Recolher a barra' : 'Abrir a barra', aberta ? 'recolher' : 'expandir', () => P.mudarBarra(!aberta), { class: 'alternar', 'aria-expanded': String(aberta) }),
      cima.map(botao),
      h('div', { class: 'fundo' }, baixo.map(botao),
        // Só no PC: ver a página como num telemóvel, ou voltar ao ecrã inteiro.
        P.pc ? itemDaBarra(P.dentroDaMoldura ? 'Ecrã inteiro' : 'Telemóvel', 'telemovel', () => P.mudarTelemovel(P.dentroDaMoldura ? null : P.TAMANHOS_DE_TELEMOVEL[1])) : null,
        itemDaBarra('Tema: ' + rot, ico, () => P.mudarTema(TEMAS[(i + 1) % 3][0]))));
  }

  // Os avisos do que o simulador do PC está a mudar: o mundo e o sentido.
  P.avisosDoSimulador = () => !P.pc ? null : [
    P.pc.mundo !== 'mono_exp' ? h('span', { class: 'aviso-mundo', title: 'Simulado pelo abrir.js: os dados das fases e da exportação são inventados a partir da bancada' }, 'Mundo simulado: ' + P.nomeDoMundo(P.pc.mundo)) : null,
    P.pc.sentido && P.pc.sentido !== 'mostrador' ? h('span', { class: 'aviso-mundo', title: 'Forçado pelo abrir.js' }, 'Sentido forçado: ' + P.SENTIDOS[P.pc.sentido].toLowerCase()) : null];
  // O título de cada secção, com os avisos do simulador.
  // O título da secção; o "Ao vivo" (P.aoVivo), quando a secção o tem, vai ao lado dele, como [titulo, vivo].
  P.cabeca = (titulo, sub, ...direita) => h('div', { class: 'cabeca' },
    h('div', { class: 't' }, h('h2', {}, titulo), sub ? h('small', {}, sub) : null),
    h('div', { class: 'row' }, direita, P.avisosDoSimulador()));
  P.nomeDoMundo = m => ({ mono: 'monofásico sem exportação', mono_exp: 'monofásico com exportação', tri: 'trifásico sem exportação', tri_exp: 'trifásico com exportação' })[m] || m;
  // A roda que cresce com a leitura: andar(fração de 0 a 1). Sem fração, gira.
  P.roda = (texto = 'A ler') => {
    const el = h('div', { class: 'leitura', role: 'status' });
    el.innerHTML = '<svg viewBox="0 0 60 60" width="60" height="60" aria-hidden="true"><circle cx="30" cy="30" r="25"/><circle class="cheio" cx="30" cy="30" r="25" pathLength="100" transform="rotate(-90 30 30)"/></svg>';
    const rot = h('span', {}, texto + '…'); el.append(rot);
    el.andar = f => { const pc = Math.round(f * 100); el.querySelector('.cheio').style.strokeDasharray = pc + ' 100'; rot.textContent = `${texto}: ${pc} %`; };
    el.andar(0);
    return el;
  };
  P.carregar = (texto = 'A ler…') => h('div', { class: 'carregar' }, texto);
  P.falha = e => h('div', { class: 'falha', role: 'alert' }, 'Não foi possível ler os dados. ', h('span', { style: 'font-weight:400' }, e && e.message || String(e)));

  async function abrir(id, forcar) {
    const s = SECCOES.find(x => x.id === id) || SECCOES[0];
    if (s.id === atual && !forcar) return;
    limpezas.forEach(f => { try { f(); } catch (e) {} }); limpezas = [];
    atual = s.id; desenharBarra();
    document.title = s.rotulo + ' · Pulso';
    // Cada abertura tem a sua vista. A secção anterior pode ainda estar à espera do Monitor: o que ela
    // acrescentar depois cai na vista antiga, que já não está na página, e não se mistura com esta.
    const v = h('div', { class: 'inner', id: 'view' }); document.getElementById('view').replaceWith(v);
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
    // Se o mundo mudar (só no simulador do PC: no contador não muda em execução), a secção reabre-se para ele.
    setInterval(async () => {
      const antes = M.tri + '|' + M.exporta;
      try { await lerMundo(); } catch (e) { return; }
      if (M.tri + '|' + M.exporta !== antes) abrir(atual, true);
    }, 60000);
    const ir = () => abrir(location.hash.slice(1) || 'resumo');
    window.addEventListener('hashchange', ir); ir();
  };
  return P;
})();
