// O Agora: os valores do momento, a secção que abre por defeito. Lê os estados de 2 em 2 s.
// Abre com o fluxo entre a rede e a casa e o medidor da potência contra a contratada; segue-se a
// barra dos períodos das próximas 24 h (não num tarifário simples, onde o preço não muda) e os
// quatro cartões: o dinheiro, o dia de hoje, a rede e a casa.
'use strict';
Pulso.seccao({
  id: 'agora', rotulo: 'Agora', icone: 'agora',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo;
    const N = {
      ativa: 1001, aparente: 1005, fases: [1002, 1003, 1004], v: [108, 110, 112], i: [109, 111, 113], freq: 127, fp: 123,
      periodo: 10005, consumoHora: 21020, excedenteHora: 21024, hojeC: 11200, hojeX: 11220,
      faturaTotal: 21102, estimativaTotal: 21202, poupaConsumo: 21203, ganhaExcedente: 21204, poupaCombinado: 21205,
      maxHoje: 15210, temp: 20022, hum: 20024, orvalho: 20025
    };
    // O dia de hoje por período, no ciclo do contador: vazio, ponta e cheia, como na energia.
    const baseHoje = M.ciclo === 'semanal' ? 11211 : 11201, HOJE = { V: baseHoje, P: baseHoje + 1, C: baseHoje + 2 };
    const todos = [...Object.values(N).flat(), ...Object.values(HOJE)];
    const vivo = h('span', {}, h('span', { class: 'ponto-vivo' }), 'Ao vivo');
    P.add(v, P.cabeca('Agora', 'O que o contador diz neste momento', vivo));
    await P.api.descrever(todos);
    const t = (n, x) => P.textoDe(n, x, { unidade: false });
    const semMovimento = matchMedia('(prefers-reduced-motion: reduce)').matches;

    // ── o fluxo: o poste à esquerda, a casa à direita, os fios do braço do poste ao telhado ──
    // As bolas correm todas à mesma velocidade; no trifásico passam juntas pelas duas uniões, de
    // PASSO em PASSO segundos: cada fio leva um número inteiro de passos (a velocidade acerta-se uns
    // poucos por cento para isso). O sentido diz quem dá a quem: para a casa consome, para o poste injeta.
    const SVG = 'http://www.w3.org/2000/svg', VEL = 30, PASSO = 1.4, Y = 88, yA = Y - 38, RX = 300, RY = Y - 33, J = 140;
    const fluxo = document.createElementNS(SVG, 'svg');
    fluxo.setAttribute('viewBox', '0 0 364 128'); fluxo.setAttribute('class', 'fluxo'); fluxo.setAttribute('role', 'img');
    fluxo.setAttribute('aria-label', 'O sentido da energia entre a rede e a casa');
    // Os fios: [o caminho, o texto, a fase (null no total)]. O caminho vai sempre no sentido do consumo.
    const fios = [];
    let desenho = `<g class="desenho">
      <path d="M46 38 L26 124 M46 38 L66 124 M16 50 L76 50 M22 66 L70 66 M35 84 L57 84 M32 66 L57 84 M60 66 L35 84 M35 84 L63 124 M57 84 L29 124"/>
      <path d="M16 50 V56 M76 50 V56 M22 66 V72 M70 66 V72"/>
      <path d="M282 ${Y - 16} L318 ${Y - 50} L354 ${Y - 16} Z"/><path d="M289 ${Y - 16} V${Y + 36} H347 V${Y - 16}"/>
      <path d="M311 ${Y + 36} V${Y + 14} H325 V${Y + 36}"/>
      <rect x="295" y="${Y - 6}" width="12" height="12" rx="1.5"/><rect x="329" y="${Y - 6}" width="12" height="12" rx="1.5"/></g>`;
    if (M.tri) {
      const ys = [Y - 42, Y - 14, Y + 14];
      fios.push({ d: `M77 ${yA} L${J} ${yA}`, tx: 108, ty: yA - 7, fase: null });
      ys.forEach((y, i) => fios.push({ d: `M${J} ${yA} C152 ${yA} 150 ${y} 164 ${y} L256 ${y} C272 ${y} 274 ${RY} ${RX} ${RY}`, tx: 210, ty: y - 6, fase: i }));
    } else fios.push({ d: `M77 ${yA} C180 ${yA + 14} 250 ${yA + 14} ${RX} ${RY}`, tx: 188, ty: yA + 2, fase: null });
    fluxo.innerHTML = desenho + fios.map((f, k) => `<path id="fio${k}" d="${f.d}" fill="none" stroke-width="2.2" stroke-linecap="round" opacity=".85"/>`).join('')
      + fios.map((f, k) => `<g id="bolas${k}"></g>`).join('') + fios.map((f, k) => `<text id="valor${k}" x="${f.tx}" y="${f.ty}"></text>`).join('')
      + (M.exporta ? `<g class="sol" transform="translate(346,${Y - 56})" opacity=".35" style="stroke:var(--faint)" stroke-width="1.8" stroke-linecap="round"><circle r="6" fill="none"/>`
        + Array.from({ length: 8 }, (_, i) => { const a = i * Math.PI / 4; return `<line x1="${(Math.cos(a) * 9).toFixed(1)}" y1="${(Math.sin(a) * 9).toFixed(1)}" x2="${(Math.cos(a) * 13).toFixed(1)}" y2="${(Math.sin(a) * 13).toFixed(1)}"/>`; }).join('') + '</g>' : '');
    const estadoDoFio = fios.map(() => '');
    function desenharFio(k, w) {
      const f = fios[k], injeta = w < 0, cor = injeta ? 'var(--sun)' : f.fase == null ? 'var(--accent)' : `var(--l${f.fase + 1})`;
      const p = fluxo.querySelector('#fio' + k), txt = fluxo.querySelector('#valor' + k);
      p.style.stroke = cor; txt.style.fill = cor;
      txt.textContent = (f.fase == null ? '' : 'L' + (f.fase + 1) + ' ') + (w == null ? '—' : P.potencia(w));
      // As bolas só se refazem quando o sentido muda; refazê-las a cada leitura reiniciava-as.
      const chave = w == null || w === 0 ? 'parado' : injeta ? 'injeta' : 'consome';
      if (chave === estadoDoFio[k]) return;
      estadoDoFio[k] = chave;
      const g = fluxo.querySelector('#bolas' + k); g.replaceChildren();
      if (chave === 'parado' || semMovimento) return;
      const n = Math.max(1, Math.round(p.getTotalLength() / (VEL * PASSO))), dur = (n * PASSO).toFixed(2);
      // No tronco do trifásico o caminho vai do poste à união; nos ramos, da união ao telhado. As
      // bolas começam em múltiplos do PASSO no tempo do desenho, por isso chegam juntas às uniões.
      g.innerHTML = Array.from({ length: n }, (_, j) => `<circle r="3.4" style="fill:${cor}"><animateMotion dur="${dur}s" begin="-${(j * PASSO).toFixed(2)}s" repeatCount="indefinite" path="${f.d}"`
        + (injeta ? ' keyPoints="1;0" keyTimes="0;1" calcMode="linear"' : '') + '/></circle>').join('');
    }

    // ── o medidor: a potência ativa contra a contratada, e a máxima aparente de hoje ──
    // A cor avisa: o azul-petróleo até 70 % da contratada, o âmbar até 90 %, o vermelho daí para cima.
    const centro = h('div', { class: 'centro' }, h('b', {}, '—'), h('span', {}, ''));
    const elMedidor = h('div', { class: 'grafico' }), maximo = h('div', { class: 'maximo' });
    const kvaW = () => (M.kva || 6.9) * 1000;
    const medidor = P.grafico(elMedidor, ({ w, max }) => {
      const frac = Math.min(Math.abs(w) / kvaW(), 1);
      const cor = P.cor(w < 0 ? 'sun' : frac < 0.7 ? 'accent' : frac < 0.9 ? 'warn' : 'bad');
      // A máxima de hoje é um risco fino no anel, por baixo do progresso.
      const fm = max == null ? null : Math.min(max / kvaW(), 1), fundo = P.cor('sunk'), risco = P.cor('faint');
      const anel = fm == null ? [[1, fundo]] : [[Math.max(fm - 0.006, 0), fundo], [Math.min(fm + 0.006, 1), risco], [1, fundo]];
      return { series: [{
        type: 'gauge', startAngle: 215, endAngle: -35, min: 0, max: kvaW(), radius: '96%', center: ['50%', '56%'],
        progress: { show: true, width: 16, roundCap: true, itemStyle: { color: cor } },
        axisLine: { roundCap: true, lineStyle: { width: 16, color: anel } },
        axisTick: { show: false }, splitLine: { show: false }, pointer: { show: false }, anchor: { show: false },
        axisLabel: { distance: -38, color: P.cor('faint'), fontSize: 10, formatter: x => x === 0 ? '0' : x === kvaW() ? P.num(M.kva, 2) + ' kVA' : '' },
        detail: { show: false }, title: { show: false },
        data: [{ value: Math.min(Math.abs(w), kvaW()) }], animationDurationUpdate: 700
      }] };
    });

    // ── a barra das próximas 24 h, nas cores dos períodos ──
    const temPeriodos = M.opcao === 'bi_horario' || M.opcao === 'tri_horario';
    const dia24 = temPeriodos ? h('div', { class: 'panel dia24' }) : null;
    let quartoDaBarra = null;
    async function desenharDia24() {
      const q0 = Math.floor(P.agoraUtc() / 900);
      if (!dia24 || q0 === quartoDaBarra) return;
      quartoDaBarra = q0;
      const cls = await P.registos.classificador(M.opcao, M.ciclo), per = P.registos.PERIODOS[M.opcao];
      const info = l => per.find(p => p[0] === l) || [l, l, 'faint'];
      const corridas = [];
      for (let i = 0; i < 96; i++) { const l = cls(q0 + i); if (corridas.length && corridas[corridas.length - 1].l === l) corridas[corridas.length - 1].n++; else corridas.push({ l, i, n: 1 }); }
      const hora = q => P.horaLegal(q * 900 * 1000, { hour: '2-digit', minute: '2-digit' });
      const [, agoraRot, agoraCor] = info(corridas[0].l), prox = corridas[1];
      // As horas das mudanças; as que ficavam por cima de outra (menos de 46 px entre elas) saltam-se.
      const minimo = Math.ceil(46 / Math.max(1, (dia24.clientWidth - 36) / 96));
      let ultima = 0;
      const horas = corridas.slice(1).filter(c => { const ok = c.i - ultima >= minimo && c.i <= 96 - minimo / 2; if (ok) ultima = c.i; return ok; });
      P.troca(dia24,
        h('div', { class: 'frase' }, h('i', { style: `background:var(--${agoraCor})` }, agoraRot), ' agora',
          prox ? [' · passa a ', h('b', { style: `color:var(--${info(prox.l)[2]})` }, info(prox.l)[1]), ' às ' + hora(q0 + prox.i)] : ' durante as próximas 24 horas'),
        h('div', { class: 'faixa', title: 'Os períodos das próximas 24 horas' }, corridas.map(c => h('span', { style: `flex:${c.n};background:var(--${info(c.l)[2]})` }))),
        h('div', { class: 'horas' }, h('span', { style: 'left:0' }, 'agora'), horas.map(c => h('span', { style: `left:${(c.i / 96 * 100).toFixed(1)}%` }, hora(q0 + c.i)))));
    }

    // ── os quatro cartões ──
    const cartoes = h('div', { class: 'cartoes' });
    P.add(v, h('div', { class: 'agora' },
      h('div', { class: 'panel' }, fluxo),
      h('div', { class: 'panel' }, h('div', { class: 'medidor' }, elMedidor, centro), maximo)), dia24, cartoes);
    const marca = h('div', { class: 'pe' }, P.marcaDaSubscricao());
    const ir = s => ({ class: 'linha click', role: 'link', tabindex: '0', onclick: () => { location.hash = s; }, onkeydown: e => { if (e.key === 'Enter') location.hash = s; } });
    const linha = (rot, val, uni, s, cls = '', extra = '') => h('div', s ? { ...ir(s), class: 'linha click ' + extra } : { class: 'linha ' + extra },
      h('small', {}, rot), h('b', { class: cls }, val, uni ? h('em', {}, uni) : null));
    const cartao = (titulo, icone, cls, ...corpo) => h('div', { class: 'cartao ' + cls }, h('div', { class: 'topo' }, h('span', { class: 'ico' }, P.svg(icone, 18)), titulo), corpo);
    const eurHora = mil => mil == null ? '—' : mil === 0 ? '0,00' : mil < 10 ? '< 0,01' : P.num(mil / 1000, 2, 2);
    const eur = c => c == null ? '—' : P.num(c / 100, 2, 2);
    // A melhor alternativa que o Mostrador conhece (os tarifários que escreveu): a combinação, com exportação; de resto, o consumo.
    function oferta(x) {
      const comb = M.exporta ? x[N.poupaCombinado] : null, cons = x[N.poupaConsumo];
      const melhor = comb != null ? comb : cons;
      if (x[N.estimativaTotal] == null) return null;
      return melhor != null
        ? h('div', { class: 'oferta', role: 'link', tabindex: '0', onclick: () => { location.hash = 'custos'; } }, `Poupava ${eur(melhor)} € este mês com outro tarifário`)
        : h('div', { class: 'oferta nenhuma' }, 'O seu tarifário é o mais barato dos que conhece');
    }
    function repartida(x) {
      const bi = M.opcao === 'bi_horario', partes = bi ? [['vazio', x[HOJE.V]], ['fora', (x[HOJE.C] || 0) + (x[HOJE.P] || 0)]]
        : [['vazio', x[HOJE.V]], ['cheia', x[HOJE.C]], ['ponta', x[HOJE.P]]];
      const tot = partes.reduce((s, [, wh]) => s + (wh || 0), 0);
      if (!tot) return null;
      const nomes = { vazio: 'vazio', fora: 'fora de vazio', cheia: 'cheia', ponta: 'ponta' };
      return [h('div', { class: 'repartida' }, partes.map(([c, wh]) => h('span', { style: `flex:${wh || 0};background:var(--${c})` }))),
        h('div', { class: 'det' }, partes.map(([c, wh]) => `${nomes[c]} ${P.kwh(wh || 0)}`).join(' · ') + ' kWh')];
    }
    function desenharCartoes(x) {
      const injeta = (x[N.ativa] || 0) < 0 && M.exporta;
      const tensao = M.tri ? N.v.map(n => t(n, x[n])).join(' · ') : t(N.v[0], x[N.v[0]]);
      const corrente = M.tri ? N.i.map(n => t(n, x[n])).join(' · ') : t(N.i[0], x[N.i[0]]);
      P.troca(cartoes,
        cartao('Dinheiro', 'custos', injeta ? 'sol' : '',
          injeta ? linha('Rende agora', eurHora(x[N.excedenteHora]), '€/h', 'custos', 'sol', 'grande') : linha('Custa agora', eurHora(x[N.consumoHora]), '€/h', 'custos', 'eur', 'grande'),
          linha(x[N.faturaTotal] < 0 ? 'Mês até hoje, a receber' : 'Mês até hoje', eur(x[N.faturaTotal]), '€', 'custos'),
          linha(x[N.estimativaTotal] < 0 ? 'Estimativa do mês, a receber' : 'Estimativa do mês', eur(x[N.estimativaTotal]), '€', 'custos'),
          oferta(x), marca),
        cartao('Hoje', 'energia', '',
          linha('Consumidos', P.kwh(x[N.hojeC] || 0), 'kWh', 'energia', '', 'grande'), repartida(x),
          M.exporta && x[N.hojeX] != null ? linha('Injetados', P.kwh(x[N.hojeX]), 'kWh', 'energia', 'sol') : null),
        cartao('Rede', 'tensao', '',
          linha('Tensão' + (M.tri ? ' L1 · L2 · L3' : ''), tensao, 'V', 'tensao'),
          linha('Corrente' + (M.tri ? ' L1 · L2 · L3' : ''), corrente, 'A', 'potencia'),
          linha('Aparente', P.num((x[N.aparente] || 0) / 1000, 2, 2), 'kVA', 'potencia'),
          linha('Frequência', t(N.freq, x[N.freq]), 'Hz'),
          h('div', { class: 'det' }, 'fator de potência ' + t(N.fp, x[N.fp]) + ' · contratada ' + P.num(M.kva, 2) + ' kVA')),
        cartao('Casa', 'ambiente', '',
          linha('Temperatura', t(N.temp, x[N.temp]), '°C', 'ambiente', '', 'grande'),
          linha('Humidade', t(N.hum, x[N.hum]), '%', 'ambiente'),
          h('div', { class: 'det' }, 'ponto de orvalho ' + t(N.orvalho, x[N.orvalho]) + ' °C')));
    }

    // Os números do centro contam até ao valor novo, em meio segundo (não com o movimento reduzido).
    let mostrado = null, anima = null;
    function contar(alvo, escrever) {
      cancelAnimationFrame(anima);
      const de = mostrado == null || semMovimento ? alvo : mostrado, t0 = performance.now();
      const passo = agora => { const k = Math.min(1, (agora - t0) / 500), e = 1 - Math.pow(1 - k, 3);
        mostrado = de + (alvo - de) * e; escrever(mostrado); if (k < 1) anima = requestAnimationFrame(passo); };
      anima = requestAnimationFrame(passo);
    }
    P.aoFechar(() => cancelAnimationFrame(anima));

    let falhas = 0;
    async function ler() {
      try {
        const { v: x } = await P.api.estados(todos);
        falhas = 0; vivo.firstChild.classList.remove('parado'); vivo.lastChild.textContent = 'Ao vivo';
        const w = x[N.ativa] ?? 0;
        if (M.tri) { desenharFio(0, x[N.ativa]); N.fases.forEach((n, i) => desenharFio(i + 1, x[n])); } else desenharFio(0, x[N.ativa]);
        const sol = fluxo.querySelector('.sol');
        if (sol) { sol.classList.toggle('aceso', w < 0); sol.setAttribute('opacity', w < 0 ? '1' : '.35');
          sol.style.stroke = w < 0 ? 'var(--sun)' : 'var(--faint)'; sol.querySelector('circle').style.fill = w < 0 ? 'var(--sun-soft)' : 'none'; }
        medidor.definir({ w, max: x[N.maxHoje] });
        maximo.textContent = x[N.maxHoje] == null ? '' : 'máxima de hoje ' + P.potencia(x[N.maxHoje]).replace(/W$/, 'VA');
        const sub = h('span', { class: w < 0 ? 'sol' : '' }, w < 0 ? 'a injetar na rede' : w > 0 ? 'a consumir da rede' : 'sem consumo');
        contar(w, y => P.troca(centro, h('b', {}, P.potencia(y).replace(/ k?W$/, ''), h('em', {}, Math.abs(y) >= 10000 ? 'kW' : 'W')), sub));
        desenharCartoes(x);
        await desenharDia24();
      } catch (e) {
        console.error(e);
        if (++falhas >= 2) { vivo.firstChild.classList.add('parado'); vivo.lastChild.textContent = 'Sem resposta'; }
      }
    }
    await ler();
    P.cada(2000, ler);
  }
});
