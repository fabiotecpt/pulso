// As peças dos gráficos: o ECharts com as cores do tema, e o seletor do intervalo
// (o dia, a semana, o mês ou um intervalo à escolha, até 31 dias sem a subscrição).
'use strict';
(() => {
  const P = Pulso, h = P.h;

  // Um gráfico num elemento. Redesenha-se ao mudar o tema e ao mudar o tamanho; morre com a secção.
  // Enquanto se lê, o gráfico antigo esbate-se e uma roda cresce por cima dele (aLer, com a fração de
  // 0 a 1); o novo aparece a desvanecer, sem as linhas a andarem para o lado.
  P.grafico = (el, construir) => {
    if (!window.echarts) { P.troca(el, h('p', { class: 'note' }, 'O ECharts não carregou (sem internet?).')); return { definir() {} }; }
    let g = echarts.init(el, null, { renderer: 'canvas' }), ultimo = null;
    // Nos gráficos em degraus (o eixo com SEM_SALTAR), o balão fica junto à linha do ponteiro. No gráfico ligado,
    // o que não tem o rato por cima, o ECharts punha-o no ponto de dados mais perto, e saltava de ponto em ponto.
    const comPosicao = o => {
      if (!o.tooltip || o.xAxis?.axisPointer !== P.SEM_SALTAR) return o;
      o.tooltip = { ...o.tooltip, position: (rato, ps, dom, rect, { contentSize: [w, a], viewSize: [W, H] }) => {
        const x = horaDoPonteiro == null ? rato[0] : g.convertToPixel({ xAxisIndex: 0 }, horaDoPonteiro);
        return [x + 16 + w > W ? Math.max(0, x - 16 - w) : x + 16, Math.max(0, Math.min(rato[1] - a / 2, H - a))];
      } };
      return o;
    };
    const desenhar = () => { if (ultimo) g.setOption(comPosicao(construir(ultimo)), true); };
    const tela = el.firstElementChild, aviso = h('div', { class: 'por-cima', hidden: true }), dica = h('div', { class: 'dica-roda', 'aria-hidden': 'true' });
    tela.classList.add('tela'); el.append(aviso, dica);
    const anel = P.roda(), tapar = (...c) => { P.troca(aviso, ...c); aviso.hidden = false; tela.classList.add('esbatida'); };
    // Ao aproximar, o eixo passa das datas para as horas, e a secção pode trocar os dados por outros mais finos.
    let aoAproximar = () => {}, esperaDoZoom = null;
    g.on('datazoom', () => { clearTimeout(esperaDoZoom); esperaDoZoom = setTimeout(() => {
      if (g.isDisposed()) return;
      const z = g.getOption().dataZoom[0], de = z.startValue / 1000, ate = z.endValue / 1000;
      g.setOption({ xAxis: { axisLabel: { formatter: P.rotuloDoTempo(ate - de) } } });
      aoAproximar(de, ate); }, 120); });
    // A roda do rato desce a página, e só com o Shift aproxima: o ECharts não chega a ver a roda sozinha.
    let sumir = null;
    const avisar = t => { dica.textContent = t; dica.classList.add('vista'); clearTimeout(sumir); sumir = setTimeout(() => dica.classList.remove('vista'), 1400); };
    const aRoda = e => { if (e.shiftKey) return; e.stopPropagation(); avisar('Use Shift + roda para aproximar'); };
    for (const ev of ['wheel', 'mousewheel']) el.addEventListener(ev, aRoda, { capture: true, passive: true });
    // Um dedo desce a página; o aviso aparece só da primeira vez em cada gráfico.
    let avisou = false;
    el.addEventListener('touchmove', e => { if (e.touches.length === 1 && !avisou) { avisou = true; avisar('Use dois dedos para aproximar'); } }, { capture: true, passive: true });
    // A hora do ponteiro, que chega antes do balão: é a que o balão dos gráficos em degraus usa.
    g.on('updateAxisPointer', e => { const v = (e.axesInfo || []).find(a => a.axisDim === 'x')?.value; if (v != null) horaDoPonteiro = v; });
    const aoTema = () => desenhar();
    document.addEventListener('pulso:tema', aoTema);
    const ro = new ResizeObserver(() => g.resize()); ro.observe(el);
    P.aoFechar(() => { document.removeEventListener('pulso:tema', aoTema); ro.disconnect(); g.dispose(); });
    return {
      definir(dados) {
        const primeira = !ultimo; ultimo = dados; aviso.hidden = true;
        if (primeira) { tela.classList.remove('esbatida'); return desenhar(); }
        tela.classList.add('apagada');
        setTimeout(() => { if (g.isDisposed()) return; desenhar(); tela.classList.remove('esbatida', 'apagada'); }, 180);
      },
      // Troca os dados por outros mais finos, sem mexer no que está à vista. As séries levam id. O balão
      // troca-se com elas: o antigo lia os valores e o passo de antes.
      refinar(novos) {
        ultimo = { ...ultimo, ...novos };
        const o = comPosicao(construir(ultimo));
        g.setOption({ series: o.series, ...(o.tooltip ? { tooltip: o.tooltip } : {}) });
      },
      aLer(fracao) { if (aviso.hidden || !anel.isConnected) tapar(anel); anel.andar(fracao); },
      falhou(e) { tapar(P.falha(e)); },
      // O intervalo à vista, em segundos UTC, quando se aproxima ou se afasta.
      aoAproximar(f) { aoAproximar = f; },
      // Muda só as séries (sem refazer o gráfico): para os valores ao vivo.
      atualizar(opcoes) { g.setOption(opcoes); },
      echarts: g
    };
  };

  // A base comum: as letras, as linhas e o tooltip do tema.
  P.base = () => {
    const c = P.cor;
    return {
      animation: false,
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
    axisLabel: { color: P.cor('muted'), hideOverlap: true, showMaxLabel: false,
      // o fundo, mesmo invisível, é o que faz o espaço contar quando se escondem as horas que se tocam
      padding: [0, 5], backgroundColor: 'transparent', formatter: P.rotuloDoTempo(ate - desde) },
    splitLine: { show: false }
  });
  P.eixoValor = (extra = {}) => ({
    type: 'value', axisLine: { show: false }, axisTick: { show: false },
    axisLabel: { color: P.cor('muted'), formatter: v => P.num(v, 1).replace(/,0$/, '') },
    splitLine: { lineStyle: { color: P.cor('line'), type: 'dashed' } }, ...extra
  });
  // As horas no fuso da região, e não no do aparelho.
  P.horaLegal = (ms, opcoes) => new Date(ms).toLocaleString('pt-PT', { timeZone: P.fuso(), ...opcoes });
  // Até dois dias, as horas; até cinco, a data à meia-noite e a hora no resto do dia; daí para cima, a data.
  P.rotuloDoTempo = (duracao) => ms => {
    const hora = P.horaLegal(ms, { hour: '2-digit', minute: '2-digit' });
    return duracao <= 2 * 86400 || (duracao <= 5 * 86400 && hora !== '00:00') ? hora : P.horaLegal(ms, { day: 'numeric', month: 'short' });
  };
  // Aproximar: com dois dedos no telemóvel, ou com a roda e o Shift no computador (a roda sozinha desce a página),
  // até um mínimo de 15 minutos à vista.
  P.zoom = () => [{ type: 'inside', throttle: 50, zoomOnMouseWheel: 'shift', moveOnMouseWheel: false, preventDefaultMouseMove: false, minValueSpan: 900000, filterMode: 'none' }];
  // Cada item: [rótulo, cor, forma]; a forma é true (ou 'tracejado') para uma linha tracejada, 'linha' para
  // uma linha cheia, 'area' para um sombreado como o dos extremos, e nada para um quadrado cheio. As linhas
  // ficam a meio da altura das letras, e não no pé delas (onde pareciam um sublinhado).
  const AMOSTRAS = {
    linha: c => `background:none;border-top:2px solid ${c};height:0;border-radius:0;width:14px;vertical-align:middle`,
    tracejado: c => `background:none;border-top:2px dashed ${c};height:0;border-radius:0;width:14px;vertical-align:middle`,
    area: c => `background:${c};opacity:.3`
  };
  // O tamanho de um bloco, para as legendas: "ao minuto", "em 5 min", "em 1 h".
  P.duracaoDoBloco = s => s === 60 ? 'ao minuto' : s < 3600 ? `em ${s / 60} min` : `em ${s / 3600} h`;
  P.legenda = itens => h('div', { class: 'legenda' }, itens.filter(Boolean).map(([rot, cor, forma]) =>
    h('span', {}, h('i', { style: (AMOSTRAS[forma === true ? 'tracejado' : forma] || (c => `background:${c}`))(P.cor(cor)) }), rot)));
  // Nos gráficos em degraus, o ponteiro fica onde está o cursor (o eixo leva SEM_SALTAR), e o balão diz o bloco
  // dessa hora. Sem isso, o ECharts saltava para o ponto mais perto, que, na metade direita de um degrau, é o
  // início do seguinte. O balão recebe sempre a hora desse ponto: a do ponteiro guarda-se do evento dele.
  P.SEM_SALTAR = { snap: false };
  let horaDoPonteiro = null;
  P.blocoDoCursor = (ps, passo) => { const ms = horaDoPonteiro ?? ps[0]?.axisValue; return ms == null ? null : Math.floor(ms / 1000 / passo) * passo; };
  // Um bloco com as duas pontas ("17/12, 10:00 a 10:15"): cada intervalo marca-se pelo início, e só a hora
  // dele deixava em dúvida se era o que começa ou o que acaba. comData: false tira o dia.
  P.blocoEmTexto = (t, passo, comData = true) => P.horaLegal(t * 1000, { ...(comData ? { day: 'numeric', month: 'short' } : {}), hour: '2-digit', minute: '2-digit' })
    + ' a ' + P.horaLegal((t + passo) * 1000, { hour: '2-digit', minute: '2-digit' });
  // O balão das grandezas com extremos: o bloco, a negrito, e uma tabela com a mínima, a média e a máxima lado a
  // lado, os nomes por cima e a média a negrito. Cada linha: [rótulo, ...valores, pela ordem das colunas], já com
  // a unidade; o rótulo pode faltar (uma grandeza só), e um valor que falta fica em branco (o ponto de orvalho só
  // tem média). As colunas mudam onde não há mínima (a Potência: a média e a máxima).
  // A tabela leva o tamanho de letra do balão e nada das tabelas da página (a largura, as linhas, o espaço).
  P.balaoDosExtremos = (bloco, linhas, colunas = ['Mínima', 'Média', 'Máxima']) => {
    const comRotulo = linhas.some(l => l[0]), td = 'border:0;padding:0 0 0 14px;text-align:right;vertical-align:baseline;white-space:nowrap';
    const c = (x, primeira) => `<td style="${td};${primeira ? 'padding-left:0;text-align:left' : ''}">${x ?? ''}</td>`;
    const rot = x => comRotulo ? c(x, true) : '';
    return `<b>${bloco}</b><table style="border-collapse:collapse;width:auto;font-size:inherit;line-height:inherit;margin-top:2px">` +
      `<tr style="opacity:.7">${rot('')}${colunas.map((x, i) => c(x, !comRotulo && !i)).join('')}</tr>` +
      linhas.map(([r, ...v]) => `<tr>${rot(r)}${colunas.map((col, i) => c(col === 'Média' && v[i] != null ? `<b>${v[i]}</b>` : v[i], !comRotulo && !i)).join('')}</tr>`).join('') + '</table>';
  };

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
  // pontos = [[ms, min, max], ...]; um null parte a área. O empilhamento soma sempre à de baixo
  // (stackStrategy 'all'): com o de fábrica, uma mínima negativa fazia a área nascer no zero.
  // Cada extremo vale para o bloco inteiro (passo, em s): a área desenha-se em degraus, como a média, e a
  // média de um bloco fica sempre entre a mínima e a máxima dele.
  const EMPILHAR = { stackStrategy: 'all' };
  P.banda = (pilha, cor, pontos, { passo, opacidade = 0.18, eixo = 0, nome = 'Extremos' } = {}) => (pontos = P.patamares(pontos, passo), [
    { type: 'line', step: 'end', name: nome + ' (mín.)', stack: pilha, ...EMPILHAR, yAxisIndex: eixo, symbol: 'none', lineStyle: { opacity: 0 }, silent: true, tooltip: { show: false },
      data: pontos.map(([t, a]) => [t, a]), z: 1 },
    { type: 'line', step: 'end', name: nome, stack: pilha, ...EMPILHAR, yAxisIndex: eixo, symbol: 'none', lineStyle: { opacity: 0 }, areaStyle: { color: P.cor(cor), opacity: opacidade }, silent: true, tooltip: { show: false },
      data: pontos.map(([t, a, b]) => [t, a == null || b == null ? null : b - a]), z: 1 }
  ]);
  // Os pontos de uma série em degraus (step 'end'), cada valor a ocupar o seu bloco: o último antes de uma
  // lacuna, e o último de todos, ganham um ponto no fim do bloco, para o degrau ter a largura toda; o null
  // da lacuna passa para esse mesmo instante. pontos = [[ms, valores...], ...], como os do comLacunas.
  P.patamares = (pontos, passo) => {
    const nulo = p => p.slice(1).every(x => x == null), out = [];
    pontos.forEach((p, i) => {
      if (nulo(p)) { if (out.length) out.push([out[out.length - 1][0], ...p.slice(1)]); return; }
      out.push(p);
      const seg = pontos[i + 1];
      if (!seg || nulo(seg)) out.push([p[0] + passo * 1000, ...p.slice(1)]);
    });
    return out;
  };
  // Uma linha horizontal fina, com o rótulo à direita.
  P.linhaFixa = (valor, rotulo, cor = 'faint') => ({ silent: true, symbol: 'none', lineStyle: { color: P.cor(cor), type: 'dashed', width: 1 },
    label: { color: P.cor(cor), fontSize: 10, formatter: rotulo, position: 'insideEndTop' }, data: [{ yAxis: valor }] });

  // ───────────── o seletor do intervalo ─────────────
  // Uma linha com o Dia, a Semana, o Mês e À escolha, e as setas para andar para trás e para a frente.
  // Quem tem registos ao minuto junta a hora e as 12 horas nos modos.
  // Sem a subscrição, um intervalo à escolha vai até 31 dias (a subscrição, nas gerais).
  P.intervalo = ({ chave, aoMudar, modos = ['dia', 'semana', 'mes', 'escolha'], inicial = 'dia' }) => {
    const H = P.hora;
    const s = P.ler('intervalo.' + chave, null) || { modo: inicial, fim: null };
    if (!modos.includes(s.modo)) s.modo = inicial;
    const el = h('div', { class: 'intervalo' });
    const HORAS = { hora: 3600, meiodia: 43200 };
    let de = null, ate = null;
    const calcular = () => {
      const agora = P.agoraUtc();
      let fim = s.fim && s.fim < agora ? s.fim : null;   // null = até agora
      if (HORAS[s.modo]) { ate = fim || Math.ceil(agora / 300) * 300; de = ate - HORAS[s.modo]; }
      else if (s.modo === 'dia') { de = H.inicioDoDia(fim ? fim - 1 : agora); ate = H.somarDias(de, 1); }
      else if (s.modo === 'semana') { ate = fim || H.somarDias(H.inicioDoDia(agora), 1); de = H.somarDias(ate, -7); }
      else if (s.modo === 'mes') { de = H.inicioDoMes(fim ? fim - 1 : agora); ate = H.somarMeses(de, 1); }
      else { de = s.de || H.somarDias(H.inicioDoDia(agora), -6); ate = s.ate || H.somarDias(H.inicioDoDia(agora), 1); }
      return { de, ate, ateAgora: Math.min(ate, agora), modo: s.modo };
    };
    const andar = (n) => {
      const { de, ate } = calcular();
      if (HORAS[s.modo]) s.fim = ate + n * HORAS[s.modo];
      else if (s.modo === 'dia') s.fim = H.somarDias(de, n + 1);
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
      if (HORAS[s.modo]) return f(de, { day: 'numeric', month: 'short' }) + ', ' + f(de, { hour: '2-digit', minute: '2-digit' }) + ' às ' + f(ate, { hour: '2-digit', minute: '2-digit' });
      if (s.modo === 'dia') return f(de, { weekday: 'long', day: 'numeric', month: 'long' });
      if (s.modo === 'mes') return f(de + 43200, { month: 'long', year: 'numeric' });
      return f(de, { day: 'numeric', month: 'short' }) + ' a ' + f(ate - 1, { day: 'numeric', month: 'short', year: 'numeric' });
    };
    function desenhar() {
      const r = calcular();
      const botoes = h('div', { class: 'tabs', role: 'tablist' }, modos.map(m => h('button', { role: 'tab', 'aria-selected': String(s.modo === m),
        onclick: () => { s.modo = m; s.fim = null; mudou(); } }, { hora: '1 h', meiodia: '12 h', dia: 'Dia', semana: '7 dias', mes: 'Mês', escolha: 'À escolha' }[m])));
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
      erro = dias > P.MAX_DIAS_SEM_SUBSCRICAO && !P.subAtiva() ? `Sem a subscrição, até ${P.MAX_DIAS_SEM_SUBSCRICAO} dias de cada vez` : r.ate <= r.de ? 'O fim tem de ser depois do início' : null;
      desenhar();
      if (!erro) aoMudar(r);
    }
    return { el, iniciar: mudou, atual: calcular };
  };
})();
