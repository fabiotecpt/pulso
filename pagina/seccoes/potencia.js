// A potência: uma linha só, a média da aparente, com a área até à máxima dos extremos e a linha
// da potência contratada. A aparente é a que o ICP julga; a agregacao_eletrica não guarda a
// ativa nem a injetada, nem o mínimo da aparente. A potência recomendada é só com a subscrição,
// e espera pelo motor elétrico no browser (a página, nas gerais).
'use strict';
Pulso.seccao({
  id: 'potencia', rotulo: 'Potência', icone: 'potencia',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo, R = P.registos;
    const kva = M.kva || 0;
    P.add(v, P.cabeca('Potência', `A potência aparente, contra os ${P.num(kva, 2)} kVA contratados`));

    // ── o resumo: agora, a máxima de hoje e a dos 30 dias, e o ICP
    const N = { agora: 1005, hMax: 15210, hMed: 15212, mMax: 15410, mMed: 15412, limiar: 15090, excesso: 15092, disparo: 15093, minimaAtiva: 15071 };
    const resumo = h('div', { class: 'grelha' }); P.add(v, resumo);
    const kVA = va => P.num((va || 0) / 1000, 2, 2);
    const pct = va => kva ? Math.round((va || 0) / (kva * 10)) : 0;
    try {
      const { v: x } = await P.api.estados(Object.values(N));
      const barra = va => h('div', { class: 'barra', style: `width:${Math.min(100, pct(va))}%;background:${P.cor(pct(va) > 100 ? 'bad' : 'accent')}` });
      P.troca(resumo,
        h('div', { class: 'mos' }, h('small', {}, 'Agora'), h('div', { class: 'v' }, kVA(x[N.agora]), h('em', {}, 'kVA')), h('div', { class: 'd' }, pct(x[N.agora]) + ' % da contratada'), barra(x[N.agora])),
        h('div', { class: 'mos' }, h('small', {}, 'Máxima de hoje'), h('div', { class: 'v' }, kVA(x[N.hMax]), h('em', {}, 'kVA')), h('div', { class: 'd' }, `média ${kVA(x[N.hMed])} kVA`), barra(x[N.hMax])),
        h('div', { class: 'mos' }, h('small', {}, 'Máxima em 30 dias'), h('div', { class: 'v' }, kVA(x[N.mMax]), h('em', {}, 'kVA')), h('div', { class: 'd' }, `média ${kVA(x[N.mMed])} kVA`), barra(x[N.mMax])),
        h('div', { class: 'mos' }, h('small', {}, 'Consumo de base'), h('div', { class: 'v' }, x[N.minimaAtiva] == null ? '—' : P.num(x[N.minimaAtiva]), h('em', {}, 'W')), h('div', { class: 'd' }, 'a potência ativa mínima, de noite')),
        h('div', { class: 'mos' + (x[N.excesso] ? ' click' : '') }, h('small', {}, 'Disjuntor (ICP)'),
          h('div', { class: 'v' + (x[N.excesso] ? ' loss' : '') }, x[N.excesso] ? 'Em excesso' : 'Normal'),
          h('div', { class: 'd' }, x[N.limiar] == null ? '' : `dispara acima de ${kVA(x[N.limiar])} kVA`)));
    } catch (e) { P.troca(resumo, P.falha(e)); }

    // ── o gráfico
    const sel = P.intervalo({ chave: 'potencia', aoMudar: () => desenhar() });
    const elG = h('div', { class: 'grafico alto' }), nota = h('p', { class: 'note' });
    P.add(v, h('div', { class: 'panel' }, sel.el, elG,
      P.legenda([['Média da aparente', 'accent'], ['Até à máxima', 'accent'], ['Potência contratada', 'bad', true]]), nota));
    P.add(v, h('div', { class: 'panel' }, h('div', { class: 'row between' }, h('h3', {}, 'A potência contratada recomendada'), h('span', { class: 'tag subs' }, 'Subscrição')),
      h('p', { class: 'sub' }, P.subAtiva()
        ? 'Em preparação: o Mostrador vai simular o disjuntor em cada escalão, com o seu consumo, e dizer qual a potência mais barata que não dispara.'
        : 'Com a subscrição, o Mostrador simula o disjuntor em cada escalão, com o seu consumo, e diz qual a potência mais barata que não dispara. Subscreva em pulso.fabiotec.pt.')));

    const g = P.grafico(elG, d => {
      const base = P.base();
      return { ...base, grid: { ...base.grid, top: 16 },
        xAxis: P.eixoTempo(d.de, d.ate),
        yAxis: P.eixoValor({ min: 0, max: d.ymax, name: 'kVA', nameTextStyle: { color: P.cor('muted'), align: 'right' }, axisLabel: { color: P.cor('muted'), formatter: x => P.num(x, 1).replace(/,0$/, '') } }),
        tooltip: { ...base.tooltip, formatter: ps => { const p = ps.find(p => p.seriesName === 'Média'); if (!p || p.value[1] == null) return '';
          const k = d.max.get(Math.floor(p.value[0] / 1000 / d.passo) * d.passo);
          return `<b>${P.horaLegal(p.value[0], { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' })}</b><br>${p.marker}Média: <b>${P.num(p.value[1], 2, 2)} kVA</b>` +
            (k != null ? `<br>Máxima: ${P.num(k, 2, 2)} kVA` : ''); } },
        dataZoom: P.zoom(),
        series: [...P.banda('b', 'accent', d.banda, { opacidade: 0.32 }),
          { type: 'line', name: 'Média', data: d.media, symbol: 'none', lineStyle: { width: 1.6, color: P.cor('accent') }, itemStyle: { color: P.cor('accent') }, z: 3,
            markLine: kva ? { ...P.linhaFixa(kva, P.num(kva, 2) + ' kVA', 'bad'), data: [{ yAxis: kva }] } : undefined }]
      };
    });

    let pedido = 0;
    async function desenhar() {
      const meu = ++pedido, { de, ate, ateAgora } = sel.atual(), dur = ate - de;
      P.troca(nota, P.carregar());
      try {
        const passo = P.resolucao(dur, 60), passoExt = Math.max(300, passo);
        const [min, ext] = await Promise.all([R.ler(M.tri ? 'tri_eletrico' : 'mono_eletrico', de, ateAgora), R.ler(M.tri ? 'tri_extremos' : 'mono_extremos', de, ateAgora)]);
        if (meu !== pedido) return;
        // A aparente total: num trifásico, a soma das fases nas médias, e a máxima agregada nos extremos.
        const total = r => { let s = 0, ok = false; for (const x of r.s) if (x != null) { s += x; ok = true; } return ok ? s : null; };
        const bm = P.agrupar(min, passo, { s: [total, 'media'] });
        const be = P.agrupar(ext, passoExt, { s: [r => r.smaxTotal, 'max'] });
        const mapaMax = new Map(be.filter(b => b.s != null).map(b => [b.utc, b.s / 1000]));
        // A área vai da média do balde até à máxima: um balde de extremos tem a média dos que lhe caem dentro.
        const mediaExt = P.agrupar(min, passoExt, { s: [total, 'media'] }), mm = new Map(mediaExt.filter(b => b.s != null).map(b => [b.utc, b.s / 1000]));
        const banda = P.comLacunas(be, passoExt, b => b).map(([t, b]) => [t, b ? (mm.get(b.utc) ?? null) : null, b && b.s != null ? b.s / 1000 : null]);
        const maior = Math.max(kva, ...be.map(b => (b.s || 0) / 1000));
        g.definir({ de, ate, passo: passoExt, ymax: Math.ceil(maior * 1.1), media: P.comLacunas(bm, passo, b => b.s == null ? null : b.s / 1000), banda, max: mapaMax });
        const acima = be.filter(b => b.s / 1000 > kva).length;
        P.troca(nota, be.length ? `A máxima no intervalo foi ${P.num(maior, 2, 2)} kVA` + (kva ? `, ${Math.round(maior / kva * 100)} % da contratada.` : '.') +
          (acima ? ` Passou da contratada em ${acima} intervalo${acima > 1 ? 's' : ''} de ${passoExt / 60} min.` : '') : 'Sem registos neste intervalo.');
      } catch (e) { if (meu === pedido) P.troca(nota, P.falha(e)); }
    }
    sel.iniciar();
  }
});
