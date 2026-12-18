// A tensão: a média de cada minuto, em degraus como a área, com a área da mínima à máxima dos extremos de 5 min, e o
// intervalo de 207 a 253 V em duas linhas finas; num trifásico, um gráfico pequeno por fase,
// todos com a mesma escala.
'use strict';
Pulso.seccao({
  id: 'tensao', rotulo: 'Tensão', icone: 'tensao',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo, R = P.registos;
    const FASES = M.tri ? [0, 1, 2] : [0];
    const LIMITES = [2070, 2530];   // décimas de V: 230 V ± 10 %
    P.add(v, P.cabeca('Tensão', 'A tensão da rede, que deve ficar entre 207 e 253 V'));

    // ── o resumo: agora, hoje e os últimos 30 dias, por fase
    const N = f => ({ agora: [108, 110, 112][f], hMin: 15240 + 40 * f, hMax: 15242 + 40 * f, hMed: 15244 + 40 * f, mMin: 15440 + 40 * f, mMax: 15442 + 40 * f, mMed: 15444 + 40 * f });
    const ns = FASES.flatMap(f => Object.values(N(f)));
    const resumo = h('div', { class: 'grelha' }, P.carregar()); P.add(v, resumo);
    try {
      await P.api.descrever(ns);
      const { v: x } = await P.api.estados(ns);
      const V = n => P.num((x[n] ?? NaN) / 10, 1, 1);
      const fora = n => x[n] != null && (x[n] < LIMITES[0] || x[n] > LIMITES[1]);
      P.troca(resumo, FASES.flatMap(f => {
        const n = N(f), sufixo = M.tri ? ` (L${f + 1})` : '';
        return [
          h('div', { class: 'mos' }, h('small', {}, 'Agora' + sufixo), h('div', { class: 'v' }, V(n.agora), h('em', {}, 'V'))),
          h('div', { class: 'mos' }, h('small', {}, 'Hoje' + sufixo), h('div', { class: 'v' }, V(n.hMed), h('em', {}, 'V média')),
            h('div', { class: 'd' + (fora(n.hMin) || fora(n.hMax) ? ' loss' : '') }, `de ${V(n.hMin)} a ${V(n.hMax)} V`)),
          h('div', { class: 'mos' }, h('small', {}, '30 dias' + sufixo), h('div', { class: 'v' }, V(n.mMed), h('em', {}, 'V média')),
            h('div', { class: 'd' + (fora(n.mMin) || fora(n.mMax) ? ' loss' : '') }, `de ${V(n.mMin)} a ${V(n.mMax)} V`))
        ];
      }));
    } catch (e) { P.troca(resumo, P.falha(e)); }

    // ── os gráficos
    const sel = P.intervalo({ chave: 'tensao', aoMudar: () => desenhar() });
    const els = FASES.map(() => h('div', { class: 'grafico' + (M.tri ? ' baixo' : ' alto') }));
    const nota = h('p', { class: 'note' }), elLegenda = h('div');
    P.add(v, h('div', { class: 'panel' }, sel.el,
      FASES.map((f, i) => [M.tri ? h('h3', {}, 'Fase ' + (f + 1)) : null, els[i]]),
      elLegenda, nota));
    // A legenda diz o bloco da média e o dos extremos, que mudam com o zoom (como na Potência).
    function legendaPara(passo) {
      P.troca(elLegenda, P.legenda([[`Média ${P.duracaoDoBloco(passo)}`, 'accent', 'linha'],
        [`Extremos ${P.duracaoDoBloco(Math.max(300, passo))}`, 'accent', 'area'], ['Limites: 207 a 253 V', 'faint', true]]));
    }

    const graficos = FASES.map((f, i) => P.grafico(els[i], d => {
      const base = P.base(), cor = M.tri ? 'l' + (f + 1) : 'accent';
      return { ...base, grid: { ...base.grid, top: 12 },
        xAxis: { ...P.eixoTempo(d.de, d.ate), axisPointer: P.SEM_SALTAR },
        yAxis: P.eixoValor({ min: d.ymin, max: d.ymax, axisLabel: { color: P.cor('muted'), formatter: x => P.num(x, 0) } }),
        // O balão: o bloco da média onde está o cursor, com as duas pontas, e a mínima, a média e a máxima lado
        // a lado.
        tooltip: { ...base.tooltip, formatter: ps => {
          const t = P.blocoDoCursor(ps, d.passoMedia), m = d.medias.get(t); if (m == null) return '';
          const k = d.ext.get(Math.floor(t / d.passo) * d.passo), V = x => x == null ? null : P.num(x, 1, 1) + ' V';
          return P.balaoDosExtremos(P.blocoEmTexto(t, d.passoMedia), [[null, V(k?.[0]), V(m), V(k?.[1])]]); } },
        dataZoom: P.zoom(),
        series: [...P.banda('b', cor, d.banda, { passo: d.passo }),
          { type: 'line', step: 'end', name: 'Média', data: P.patamares(d.media, d.passoMedia), symbol: 'none', lineStyle: { width: 1.6, color: P.cor(cor) }, itemStyle: { color: P.cor(cor) }, z: 3,
            markLine: { ...P.linhaFixa(207, '207 V'), data: [{ yAxis: 207 }, { yAxis: 253 }], label: { show: true, formatter: p => P.num(p.value, 0) + ' V', color: P.cor('faint'), fontSize: 10, position: 'insideEndTop' } } }]
      };
    }));

    // Os registos ficam em memória: aproximar refaz as médias e os extremos com mais pormenor, só na parte à
    // vista e um pouco à volta, sem os voltar a pedir (como na Potência). Cada fase refina o seu gráfico.
    let lidos = null;
    const aVista = FASES.map(() => null);
    function construir(i, de, ate, passo) {
      const f = FASES[i], passoExt = Math.max(300, passo), dentro = r => r.utc >= de && r.utc < ate;
      const bm = P.agrupar(lidos.min.filter(dentro), passo, { v: [r => r.v[f], 'media'] });
      const be = P.agrupar(lidos.ext.filter(dentro), passoExt, { a: [r => r.vmin[f], 'min'], b: [r => r.vmax[f], 'max'] });
      const ext = new Map(); for (const b of be) if (b.a != null) ext.set(b.utc, [b.a / 10, b.b / 10]);
      return { passo: passoExt, passoMedia: passo, ext, bm, be,
        media: P.comLacunas(bm, passo, b => b.v == null ? null : b.v / 10),
        medias: new Map(bm.filter(b => b.v != null).map(b => [b.utc, b.v / 10])),
        banda: P.comLacunas(be, passoExt, b => b).map(([t, b]) => [t, b && b.a != null ? b.a / 10 : null, b && b.b != null ? b.b / 10 : null]) };
    }
    graficos.forEach((g, i) => { if (g.aoAproximar) g.aoAproximar((de, ate) => {
      if (!lidos) return;
      const passo = P.resolucao(ate - de, 60), margem = ate - de;
      if (passo === aVista[i] && passo === P.resolucao(lidos.ate - lidos.de, 60)) return;
      aVista[i] = passo; legendaPara(passo); g.refinar(construir(i, Math.max(lidos.de, de - margem), Math.min(lidos.ate, ate + margem), passo));
    }); });

    let pedido = 0;
    async function desenhar() {
      const meu = ++pedido, { de, ate, ateAgora } = sel.atual(), dur = ate - de;
      // As duas famílias leem-se uma a seguir à outra (o Mostrador atende um pedido de cada vez).
      const aLer = f => { if (meu === pedido) graficos.forEach(g => g.aLer(f)); };
      P.troca(nota); aLer(0);
      try {
        const min = await R.ler(M.tri ? 'tri_eletrico' : 'mono_eletrico', de, ateAgora, f => aLer(f * 0.6));
        const ext = await R.ler(M.tri ? 'tri_extremos' : 'mono_extremos', de, ateAgora, f => aLer(0.6 + f * 0.4));
        if (meu !== pedido) return;
        lidos = { de, ate, min, ext };
        const passo = P.resolucao(dur, 60), dados = FASES.map((_, i) => construir(i, de, ate, passo));
        aVista.fill(passo); legendaPara(passo);
        let lo = Infinity, hi = -Infinity;
        for (const { bm, be } of dados) {
          for (const b of be) { if (b.a != null) lo = Math.min(lo, b.a / 10); if (b.b != null) hi = Math.max(hi, b.b / 10); }
          for (const b of bm) if (b.v != null) { lo = Math.min(lo, b.v / 10); hi = Math.max(hi, b.v / 10); }
        }
        // A mesma escala em todas as fases, sempre com o 207 e o 253 à vista; aproximar não a muda.
        const ymin = Math.floor(Math.min(lo, 207) - 2), ymax = Math.ceil(Math.max(hi, 253) + 2);
        graficos.forEach((g, i) => g.definir({ de, ate, ymin, ymax, ...dados[i] }));
        P.troca(nota, isFinite(lo) ? `No intervalo, de ${P.num(lo, 1, 1)} a ${P.num(hi, 1, 1)} V. ` + (lo < 207 || hi > 253 ? 'Saiu do intervalo de 207 a 253 V.' : 'Sempre dentro do intervalo de 207 a 253 V.') : 'Sem registos neste intervalo.');
      } catch (e) { if (meu === pedido) graficos.forEach(g => g.falhou(e)); }
    }
    sel.iniciar();
  }
});
