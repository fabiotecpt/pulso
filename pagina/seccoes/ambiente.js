// O ambiente: a temperatura e a humidade da divisão num gráfico só, com duas escalas fixas, cada
// eixo da cor da sua linha, e a área dos extremos de cada quarto de hora.
'use strict';
Pulso.seccao({
  id: 'ambiente', rotulo: 'Ambiente', icone: 'ambiente',
  async abrir(v) {
    const P = Pulso, h = P.h, R = P.registos;
    // As escalas fixas: uma casa vive dentro delas, e fixas deixam comparar dias.
    const ESCALA_T = [0, 40], ESCALA_H = [0, 100];
    P.add(v, P.cabeca('Ambiente', 'A temperatura e a humidade da divisão onde está o Mostrador'));

    const N = { t: 20022, hm: 20024, orv: 20025, tMin: 20200, tMax: 20202, tMed: 20204, hMin: 20210, hMax: 20212, hMed: 20214 };
    const resumo = h('div', { class: 'grelha' }, P.carregar()); P.add(v, resumo);
    try {
      await P.api.descrever(Object.values(N));
      const { v: x } = await P.api.estados(Object.values(N));
      const t = n => P.textoDe(n, x[n], { unidade: false });
      P.troca(resumo,
        h('div', { class: 'mos' }, h('small', {}, 'Temperatura'), h('div', { class: 'v', style: `color:${P.cor('temp')}` }, t(N.t), h('em', {}, '°C')), h('div', { class: 'd' }, `hoje de ${t(N.tMin)} a ${t(N.tMax)} °C`)),
        h('div', { class: 'mos' }, h('small', {}, 'Humidade'), h('div', { class: 'v', style: `color:${P.cor('hum')}` }, t(N.hm), h('em', {}, '%')), h('div', { class: 'd' }, `hoje de ${t(N.hMin)} a ${t(N.hMax)} %`)),
        h('div', { class: 'mos' }, h('small', {}, 'Ponto de orvalho'), h('div', { class: 'v' }, t(N.orv), h('em', {}, '°C')), h('div', { class: 'd' }, 'abaixo dele, as paredes frias condensam')),
        h('div', { class: 'mos' }, h('small', {}, 'Médias de hoje'), h('div', { class: 'v' }, t(N.tMed), h('em', {}, '°C')), h('div', { class: 'd' }, `humidade ${t(N.hMed)} %`)));
    } catch (e) { P.troca(resumo, P.falha(e)); }

    const sel = P.intervalo({ chave: 'ambiente', aoMudar: () => desenhar() });
    const elG = h('div', { class: 'grafico alto' }), nota = h('p', { class: 'note' });
    P.add(v, h('div', { class: 'panel' }, sel.el, elG, P.legenda([['Temperatura', 'temp'], ['Humidade', 'hum']]), nota));

    const g = P.grafico(elG, d => {
      const base = P.base(), ct = P.cor('temp'), ch = P.cor('hum');
      const eixo = (min, max, cor, uni, pos) => ({ type: 'value', min, max, position: pos, interval: pos === 'left' ? 10 : 25,
        axisLine: { show: true, lineStyle: { color: cor, width: 2 } }, axisTick: { show: false },
        axisLabel: { color: cor, fontWeight: 600, formatter: x => x + ' ' + uni }, splitLine: { show: pos === 'left', lineStyle: { color: P.cor('line'), type: 'dashed' } } });
      return { ...base, grid: { ...base.grid, top: 16 },
        xAxis: P.eixoTempo(d.de, d.ate),
        yAxis: [eixo(...ESCALA_T, ct, '°C', 'left'), eixo(...ESCALA_H, ch, '%', 'right')],
        tooltip: { ...base.tooltip, formatter: ps => { const tt = ps.find(p => p.seriesName === 'Temperatura'), hh = ps.find(p => p.seriesName === 'Humidade');
          const b = d.mapa.get(((tt || hh) && (tt || hh).value[0]) / 1000);
          return `<b>${P.horaLegal((tt || hh).value[0], { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' })}</b>` +
            (tt && tt.value[1] != null ? `<br>${tt.marker}Temperatura: <b>${P.num(tt.value[1], 1, 1)} °C</b>` + (b && b.tmin != null ? ` <span style="opacity:.7">(${P.num(b.tmin / 10, 1, 1)} a ${P.num(b.tmax / 10, 1, 1)})</span>` : '') : '') +
            (hh && hh.value[1] != null ? `<br>${hh.marker}Humidade: <b>${P.num(hh.value[1], 0)} %</b>` + (b && b.hmin != null ? ` <span style="opacity:.7">(${b.hmin} a ${b.hmax})</span>` : '') : ''); } },
        dataZoom: P.zoom(),
        series: [...P.banda('t', 'temp', d.bt, { opacidade: 0.16, nome: 'Extremos da temperatura' }),
          ...P.banda('h', 'hum', d.bh, { opacidade: 0.12, eixo: 1, nome: 'Extremos da humidade' }),
          { type: 'line', name: 'Temperatura', data: d.t, symbol: 'none', smooth: 0.2, lineStyle: { width: 2, color: ct }, itemStyle: { color: ct }, z: 3 },
          { type: 'line', name: 'Humidade', yAxisIndex: 1, data: d.h, symbol: 'none', smooth: 0.2, lineStyle: { width: 2, color: ch }, itemStyle: { color: ch }, z: 3 }]
      };
    });

    let pedido = 0;
    async function desenhar() {
      const meu = ++pedido, { de, ate, ateAgora } = sel.atual(), dur = ate - de;
      P.troca(nota); g.aLer(0);
      try {
        const regs = await R.ler('ambiente', de, ateAgora, f => { if (meu === pedido) g.aLer(f); });
        if (meu !== pedido) return;
        const passo = Math.max(900, dur > 8 * 86400 ? 3600 : 900);
        const b = P.agrupar(regs, passo, { tmed: [r => r.tmed, 'media'], tmin: [r => r.tmin, 'min'], tmax: [r => r.tmax, 'max'], hmed: [r => r.hmed, 'media'], hmin: [r => r.hmin, 'min'], hmax: [r => r.hmax, 'max'] });
        const L = f => P.comLacunas(b, passo, f);
        g.definir({ de, ate, mapa: new Map(b.map(x => [x.utc, x])),
          t: L(x => x.tmed == null ? null : x.tmed / 10), h: L(x => x.hmed),
          bt: L(x => x).map(([t, x]) => [t, x && x.tmin != null ? x.tmin / 10 : null, x && x.tmax != null ? x.tmax / 10 : null]),
          bh: L(x => x).map(([t, x]) => [t, x ? x.hmin : null, x ? x.hmax : null]) });
        const ts = b.filter(x => x.tmin != null);
        P.troca(nota, ts.length ? `No intervalo, a temperatura foi de ${P.num(Math.min(...ts.map(x => x.tmin)) / 10, 1, 1)} a ${P.num(Math.max(...ts.map(x => x.tmax)) / 10, 1, 1)} °C, e a humidade de ${Math.min(...b.map(x => x.hmin ?? 100))} a ${Math.max(...b.map(x => x.hmax ?? 0))} %.` : 'Sem registos neste intervalo.');
      } catch (e) { if (meu === pedido) g.falhou(e); }
    }
    sel.iniciar();
  }
});
