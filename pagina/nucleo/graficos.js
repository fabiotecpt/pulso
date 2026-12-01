// As peças dos gráficos: o ECharts com as cores do tema, e o seletor do intervalo
// (o dia, a semana, o mês ou um intervalo à escolha, até 31 dias sem a subscrição).
'use strict';
(() => {
  const P = Pulso, h = P.h;

  // Um gráfico num elemento. Redesenha-se ao mudar o tema e ao mudar o tamanho; morre com a secção.
  P.grafico = (el, construir) => {
    if (!window.echarts) { P.troca(el, h('p', { class: 'note' }, 'O ECharts não carregou (sem internet?).')); return { definir() {} }; }
    let g = echarts.init(el, null, { renderer: 'canvas' }), ultimo = null;
    const desenhar = () => { if (ultimo) g.setOption(construir(ultimo), true); };
    const aoTema = () => desenhar();
    document.addEventListener('pulso:tema', aoTema);
    const ro = new ResizeObserver(() => g.resize()); ro.observe(el);
    P.aoFechar(() => { document.removeEventListener('pulso:tema', aoTema); ro.disconnect(); g.dispose(); });
    return {
      definir(dados) { ultimo = dados; desenhar(); },
      // Muda só as séries (sem refazer o gráfico): para os valores ao vivo.
      atualizar(opcoes) { g.setOption(opcoes); },
      echarts: g
    };
  };

  // A base comum: as letras, as linhas e o tooltip do tema.
  P.base = () => {
    const c = P.cor;
    return {
      animationDuration: 500, animationEasing: 'cubicOut',
      textStyle: { fontFamily: 'Manrope, system-ui, sans-serif', color: c('muted') },
      grid: { left: 8, right: 12, top: 28, bottom: 8, containLabel: true },
      tooltip: { trigger: 'axis', backgroundColor: c('surface'), borderColor: c('line'), textStyle: { color: c('fg'), fontSize: 12 },
        axisPointer: { type: 'line', lineStyle: { color: c('faint'), type: 'dashed' } }, confine: true },
      legend: { show: false }
    };
  };
  P.eixoTempo = (desde, ate) => ({
    type: 'time', min: desde * 1000, max: ate * 1000,
    axisLine: { lineStyle: { color: P.cor('line') } }, axisTick: { show: false },
    axisLabel: { color: P.cor('muted'), hideOverlap: true, formatter: P.rotuloDoTempo(ate - desde) },
    splitLine: { show: false }
  });
  P.eixoValor = (extra = {}) => ({
    type: 'value', axisLine: { show: false }, axisTick: { show: false },
    axisLabel: { color: P.cor('muted'), formatter: v => P.num(v, 1).replace(/,0$/, '') },
    splitLine: { lineStyle: { color: P.cor('line'), type: 'dashed' } }, ...extra
  });
  // As horas no fuso da região, e não no do aparelho.
  P.horaLegal = (ms, opcoes) => new Date(ms).toLocaleString('pt-PT', { timeZone: P.fuso(), ...opcoes });
  P.rotuloDoTempo = (duracao) => ms => duracao <= 2 * 86400 ? P.horaLegal(ms, { hour: '2-digit', minute: '2-digit' })
    : P.horaLegal(ms, { day: 'numeric', month: 'short' });
  // Aproximar: com dois dedos no telemóvel, ou com a roda e o Shift no computador (a roda sozinha desce a página).
  P.zoom = () => [{ type: 'inside', throttle: 50, zoomOnMouseWheel: 'shift', moveOnMouseWheel: false, preventDefaultMouseMove: false }];
  P.legenda = itens => h('div', { class: 'legenda' }, itens.filter(Boolean).map(([rot, cor, tracejado]) =>
    h('span', {}, h('i', { style: tracejado ? `background:none;border-top:2px dashed ${P.cor(cor)};height:0;border-radius:0` : `background:${P.cor(cor)}` }), rot)));

  // Agrupa registos em baldes de 'passo' segundos: cada valor reduz-se com a sua função.
  P.agrupar = (regs, passo, campos) => {
    const m = new Map();
    for (const r of regs) {
      if (r.vazio) continue;
      const k = Math.floor(r.utc / passo) * passo;
      let b = m.get(k); if (!b) { b = { utc: k, n: {} }; for (const c in campos) b[c] = null; m.set(k, b); }
      for (const [c, [f, red]] of Object.entries(campos)) {
        const x = f(r); if (x == null) continue;
        if (red === 'media') { b[c] = (b[c] || 0) + x; b.n[c] = (b.n[c] || 0) + 1; }
        else if (red === 'min') b[c] = b[c] == null ? x : Math.min(b[c], x);
        else if (red === 'max') b[c] = b[c] == null ? x : Math.max(b[c], x);
        else b[c] = (b[c] || 0) + x;
      }
    }
    const out = [...m.values()].sort((a, b) => a.utc - b.utc);
    for (const b of out) for (const [c, [, red]] of Object.entries(campos)) if (red === 'media' && b[c] != null) b[c] /= b.n[c];
    return out;
  };
  // A resolução de um intervalo: mais pontos num dia, menos num mês.
  P.resolucao = (duracao, minimo) => Math.max(minimo, duracao <= 86400 ? minimo : duracao <= 3 * 86400 ? 900 : duracao <= 8 * 86400 ? 1800 : 3600);
  // Um balde vazio parte a linha, para uma lacuna não parecer um valor.
  P.comLacunas = (baldes, passo, f) => {
    const out = []; let ant = null;
    for (const b of baldes) { if (ant != null && b.utc - ant > passo * 1.5) out.push([ant * 1000 + passo * 500, null]); out.push([b.utc * 1000, f(b)]); ant = b.utc; }
    return out;
  };

  // Uma área entre a mínima e a máxima: duas séries empilhadas, a de baixo invisível.
  // pontos = [[ms, min, max], ...]; um null parte a área.
  P.banda = (pilha, cor, pontos, { opacidade = 0.18, eixo = 0, nome = 'Extremos' } = {}) => [
    { type: 'line', name: nome + ' (mín.)', stack: pilha, yAxisIndex: eixo, symbol: 'none', lineStyle: { opacity: 0 }, silent: true, tooltip: { show: false },
      data: pontos.map(([t, a]) => [t, a]), z: 1 },
    { type: 'line', name: nome, stack: pilha, yAxisIndex: eixo, symbol: 'none', lineStyle: { opacity: 0 }, areaStyle: { color: P.cor(cor), opacity: opacidade }, silent: true, tooltip: { show: false },
      data: pontos.map(([t, a, b]) => [t, a == null || b == null ? null : b - a]), z: 1 }
  ];
  // Uma linha horizontal fina, com o rótulo à direita.
  P.linhaFixa = (valor, rotulo, cor = 'faint') => ({ silent: true, symbol: 'none', lineStyle: { color: P.cor(cor), type: 'dashed', width: 1 },
    label: { color: P.cor(cor), fontSize: 10, formatter: rotulo, position: 'insideEndTop' }, data: [{ yAxis: valor }] });

  // ───────────── o seletor do intervalo ─────────────
  // Uma linha com o Dia, a Semana, o Mês e À escolha, e as setas para andar para trás e para a frente.
  // Sem a subscrição, um intervalo à escolha vai até 31 dias (a subscrição, nas gerais).
  P.intervalo = ({ chave, aoMudar, modos = ['dia', 'semana', 'mes', 'escolha'], inicial = 'dia' }) => {
    const H = P.hora;
    const s = P.ler('intervalo.' + chave, null) || { modo: inicial, fim: null };
    if (!modos.includes(s.modo)) s.modo = inicial;
    const el = h('div', { class: 'intervalo' });
    let de = null, ate = null;
    const calcular = () => {
      const agora = P.agoraUtc();
      let fim = s.fim && s.fim < agora ? s.fim : null;   // null = até agora
      if (s.modo === 'dia') { de = H.inicioDoDia(fim ? fim - 1 : agora); ate = H.somarDias(de, 1); }
      else if (s.modo === 'semana') { ate = fim || H.somarDias(H.inicioDoDia(agora), 1); de = H.somarDias(ate, -7); }
      else if (s.modo === 'mes') { de = H.inicioDoMes(fim ? fim - 1 : agora); ate = H.somarMeses(de, 1); }
      else { de = s.de || H.somarDias(H.inicioDoDia(agora), -6); ate = s.ate || H.somarDias(H.inicioDoDia(agora), 1); }
      return { de, ate, ateAgora: Math.min(ate, agora), modo: s.modo };
    };
    const andar = (n) => {
      const { de, ate } = calcular();
      if (s.modo === 'dia') s.fim = H.somarDias(de, n + 1);
      else if (s.modo === 'semana') s.fim = H.somarDias(ate, 7 * n);
      else if (s.modo === 'mes') s.fim = H.somarMeses(de, n + 1);
      if (s.fim >= P.agoraUtc()) s.fim = null;
      mudou();
    };
    const dataIso = utc => { const p = H.partes(utc); return `${p.ano}-${String(p.mes).padStart(2, '0')}-${String(p.dia).padStart(2, '0')}`; };
    const deIso = t => { const [a, m, d] = t.split('-').map(Number); return H.meiaNoite(a, m, d); };
    let erro = null;
    const rotulo = ({ de, ate }) => {
      const f = (u, o) => P.horaLegal(u * 1000, o);
      if (s.modo === 'dia') return f(de, { weekday: 'long', day: 'numeric', month: 'long' });
      if (s.modo === 'mes') return f(de + 43200, { month: 'long', year: 'numeric' });
      return f(de, { day: 'numeric', month: 'short' }) + ' a ' + f(ate - 1, { day: 'numeric', month: 'short', year: 'numeric' });
    };
    function desenhar() {
      const r = calcular();
      const botoes = h('div', { class: 'tabs', role: 'tablist' }, modos.map(m => h('button', { role: 'tab', 'aria-selected': String(s.modo === m),
        onclick: () => { s.modo = m; s.fim = null; mudou(); } }, { dia: 'Dia', semana: '7 dias', mes: 'Mês', escolha: 'À escolha' }[m])));
      const nav = s.modo === 'escolha' ? (() => {
        const a = h('input', { type: 'date', value: dataIso(r.de), 'aria-label': 'De' }), b = h('input', { type: 'date', value: dataIso(r.ate - 1), 'aria-label': 'Até' });
        const aplicar = () => { if (!a.value || !b.value) return; s.de = deIso(a.value); s.ate = H.somarDias(deIso(b.value), 1); mudou(); };
        a.onchange = aplicar; b.onchange = aplicar;
        return h('div', { class: 'nav' }, a, h('span', { class: 'note' }, 'a'), b);
      })() : h('div', { class: 'nav' },
        h('button', { class: 'btn ico sm', title: 'Antes', 'aria-label': 'Antes', onclick: () => andar(-1) }, P.svg('antes', 16)),
        h('span', { class: 'rot' }, rotulo(r)),
        h('button', { class: 'btn ico sm', title: 'Depois', 'aria-label': 'Depois', disabled: !s.fim, onclick: () => andar(1) }, P.svg('depois', 16)));
      P.troca(el, botoes, nav, erro ? h('span', { class: 'tag mau' }, erro) : null);
    }
    function mudou() {
      P.guardar('intervalo.' + chave, s);
      const r = calcular(), dias = Math.round((r.ate - r.de) / 86400);
      erro = dias > P.MAX_DIAS_SEM_SUBSCRICAO && !P.subAtiva() ? `Sem a subscrição, até ${P.MAX_DIAS_SEM_SUBSCRICAO} dias de cada vez` : dias < 1 ? 'O fim tem de ser depois do início' : null;
      desenhar();
      if (!erro) aoMudar(r);
    }
    return { el, iniciar: mudou, atual: calcular };
  };
})();
