// O Agora: os valores do momento, a secção que abre por defeito. Lê os estados de 2 em 2 s,
// e guarda em memória os últimos 10 min da potência, para a linha ao vivo.
'use strict';
Pulso.seccao({
  id: 'agora', rotulo: 'Agora', icone: 'agora',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo;
    const N = {
      ativa: 1001, aparente: 1005, fases: [1002, 1003, 1004], v: [108, 110, 112], i: [109, 111, 113], freq: 127, fp: 123,
      periodo: 10005, periodoCiclo: 10004, consumoHora: 21020, excedenteHora: 21024,
      hojeC: 11200, hojeX: 11220, faturaTotal: 21102, estimativaTotal: 21202, temp: 20022, hum: 20024, orvalho: 20025, situacao: 2008
    };
    const todos = Object.values(N).flat();
    const vivo = h('span', {}, h('span', { class: 'ponto-vivo' }), 'Ao vivo');
    add(v, P.cabeca('Agora', 'O que o contador diz neste momento', vivo));
    function add(...a) { return P.add(...a); }
    await P.api.descrever(todos);

    // O medidor da potência ativa, contra a potência contratada.
    const centro = h('div', { class: 'centro' }, h('b', {}, '—'), h('span', {}, ''));
    const elMedidor = h('div', { class: 'grafico' });
    const elLinha = h('div', { class: 'grafico baixo' });
    const elFases = M.tri ? h('div', { class: 'grafico baixo' }) : null;
    const grelha = h('div', { class: 'grelha' });
    add(v, h('div', { class: 'agora' },
      h('div', { class: 'panel' }, h('div', { class: 'medidor' }, elMedidor, centro),
        h('div', { class: 'row between' }, h('h3', {}, 'Os últimos minutos'), h('span', { class: 'note' }, 'potência ativa')), elLinha,
        elFases ? [h('h3', {}, 'Por fase'), elFases] : null),
      h('div', { style: 'display:flex;flex-direction:column;gap:12px;min-width:0' }, grelha,
        h('p', { class: 'note' }, 'Toque num valor para ver a secção dele.'))));

    const kvaW = () => (M.kva || 6.9) * 1000;
    const medidor = P.grafico(elMedidor, ({ w }) => {
      const injeta = w < 0, cor = P.cor(injeta ? 'sun' : 'accent');
      return { series: [{
        type: 'gauge', startAngle: 215, endAngle: -35, min: 0, max: kvaW(), radius: '96%', center: ['50%', '56%'],
        progress: { show: true, width: 16, roundCap: true, itemStyle: { color: cor } },
        axisLine: { roundCap: true, lineStyle: { width: 16, color: [[1, P.cor('sunk')]] } },
        axisTick: { show: false }, splitLine: { show: false }, pointer: { show: false }, anchor: { show: false },
        axisLabel: { distance: -38, color: P.cor('faint'), fontSize: 10, formatter: x => x === 0 ? '0' : x === kvaW() ? P.num(M.kva, 2) + ' kVA' : '' },
        detail: { show: false }, title: { show: false },
        data: [{ value: Math.min(Math.abs(w), kvaW()) }], animationDurationUpdate: 700
      }] };
    });
    // A linha ao vivo: acima de zero consome, abaixo injeta (os rótulos sem sinal).
    const historia = [];
    // Duas séries: o que se consome acima do zero, e o que se injeta abaixo, cada uma da sua cor.
    const serieDaHistoria = () => [['Consumida', 'accent', w => Math.max(w, 0)], ['Injetada', 'sun', w => w < 0 ? w : null]].map(([nome, cor, f]) => ({
      type: 'line', name: nome, showSymbol: false, smooth: 0.3, lineStyle: { width: 2, color: P.cor(cor) }, itemStyle: { color: P.cor(cor) },
      areaStyle: { color: P.cor(cor), opacity: 0.18 }, data: historia.map(([t, w]) => [t, f(w)]) }));
    const linha = P.grafico(elLinha, () => ({
      ...P.base(), grid: { left: 4, right: 8, top: 10, bottom: 4, containLabel: true },
      xAxis: { type: 'time', axisLabel: { color: P.cor('muted'), formatter: ms => P.horaLegal(ms, { hour: '2-digit', minute: '2-digit' }), hideOverlap: true }, axisLine: { lineStyle: { color: P.cor('line') } }, splitLine: { show: false } },
      yAxis: P.eixoValor({ axisLabel: { color: P.cor('muted'), formatter: x => P.potencia(x) }, splitNumber: 3 }),
      tooltip: { ...P.base().tooltip, valueFormatter: x => x == null ? '—' : P.potencia(x) + (x < 0 ? ' injetados' : '') },
      series: serieDaHistoria()
    }));
    const fases = elFases ? P.grafico(elFases, ({ s }) => ({
      ...P.base(), grid: { left: 4, right: 16, top: 6, bottom: 4, containLabel: true },
      xAxis: P.eixoValor({ axisLabel: { color: P.cor('muted'), formatter: x => P.potencia(x) }, splitNumber: 3 }),
      yAxis: { type: 'category', data: ['L1', 'L2', 'L3'], inverse: true, axisLine: { show: false }, axisTick: { show: false }, axisLabel: { color: P.cor('muted'), fontWeight: 600 } },
      tooltip: { ...P.base().tooltip, trigger: 'item', valueFormatter: x => P.potencia(x) },
      series: [{ type: 'bar', barWidth: 14, itemStyle: { borderRadius: 7 },
        data: s.map((x, i) => ({ value: Math.abs(x || 0), itemStyle: { color: P.cor('l' + (i + 1)) } })),
        label: { show: true, position: 'right', color: P.cor('fg'), formatter: p => P.potencia(p.value) } }]
    })) : null;

    // Os mosaicos: cada um diz o seu valor e leva à sua secção.
    const eurHora = mil => mil == null ? '—' : mil === 0 ? '0,00' : mil < 10 ? '< 0,01' : P.num(mil / 1000, 2, 2);
    const mos = (rot, val, uni, det, ir, cls = '') => h('div', { class: 'mos' + (ir ? ' click' : '') + (cls ? ' ' + cls : ''), role: ir ? 'link' : null, tabindex: ir ? '0' : null,
      onclick: ir ? () => { location.hash = ir; } : null, onkeydown: ir ? e => { if (e.key === 'Enter') location.hash = ir; } : null },
      h('small', {}, rot), h('div', { class: 'v' }, val, uni ? h('em', {}, uni) : null), det ? h('div', { class: 'd' }, det) : null);
    const t = (n, x) => P.textoDe(n, x, { unidade: false });
    function mosaicos(x) {
      const injeta = (x[N.ativa] || 0) < 0;
      const tensao = M.tri ? N.v.map(n => t(n, x[n])).join(' · ') : t(N.v[0], x[N.v[0]]);
      const corrente = M.tri ? N.i.map(n => t(n, x[n])).join(' · ') : t(N.i[0], x[N.i[0]]);
      const ft = x[N.faturaTotal], et = x[N.estimativaTotal];
      return [
        injeta && M.exporta ? mos('Rende agora', eurHora(x[N.excedenteHora]), '€/h', 'a energia injetada', 'custos', 'sol')
          : mos('Custa agora', eurHora(x[N.consumoHora]), '€/h', 'a energia consumida', 'custos', 'eur'),
        // Na opção simples o preço não muda, mas o período do ciclo diz-se na mesma.
        mos('Período', x[N.periodo] == null || x[N.periodo] === 'simples' ? t(N.periodoCiclo, x[N.periodoCiclo]) : t(N.periodo, x[N.periodo]), null,
          x[N.periodo] == null ? 'Sem tarifário definido' : x[N.periodo] === 'simples' ? 'a sua opção é simples: um preço só' : 'na sua opção tarifária', 'energia'),
        mos('Hoje', P.kwh(x[N.hojeC] || 0), 'kWh', M.exporta && x[N.hojeX] != null ? `injetados ${P.kwh(x[N.hojeX])} kWh` : 'consumidos', 'energia'),
        mos('Fatura até hoje', ft == null ? '—' : P.num(ft / 100, 2, 2), '€', ft != null && ft < 0 ? 'a receber' : 'com os tarifários atuais', 'custos', 'eur'),
        mos('Estimativa do mês', et == null ? '—' : P.num(et / 100, 2, 2), '€', et != null && et < 0 ? 'a receber' : 'no fim da fatura', 'custos', 'eur'),
        mos('Tensão', tensao, 'V', M.tri ? 'L1 · L2 · L3' : null, 'tensao'),
        mos('Corrente', corrente, 'A', M.tri ? 'L1 · L2 · L3' : null, 'potencia'),
        mos('Aparente', P.num((x[N.aparente] || 0) / 1000, 2, 2), 'kVA', `contratada ${P.num(M.kva, 2)} kVA`, 'potencia'),
        mos('Frequência', t(N.freq, x[N.freq]), 'Hz', 'fator de potência ' + t(N.fp, x[N.fp])),
        mos('Temperatura', t(N.temp, x[N.temp]), '°C', 'orvalho ' + t(N.orvalho, x[N.orvalho]) + ' °C', 'ambiente'),
        mos('Humidade', t(N.hum, x[N.hum]), '%', 'relativa', 'ambiente')
      ];
    }

    let falhas = 0;
    async function ler() {
      try {
        const { v: x } = await P.api.estados(todos);
        falhas = 0; vivo.firstChild.classList.remove('parado'); vivo.lastChild.textContent = 'Ao vivo';
        const w = x[N.ativa] ?? 0;
        P.troca(grelha, mosaicos(x));
        medidor.definir({ w });
        P.troca(centro, h('b', {}, P.potencia(w).replace(/ k?W$/, ''), h('em', {}, Math.abs(w) >= 10000 ? 'kW' : 'W')),
          h('span', { class: w < 0 ? 'sol' : '' }, w < 0 ? 'a injetar na rede' : w > 0 ? 'a consumir da rede' : 'sem consumo'));
        historia.push([Date.now(), w]);
        while (historia.length && historia[0][0] < Date.now() - 600000) historia.shift();
        linha.definir({});
        if (fases) fases.definir({ s: N.fases.map(n => x[n]) });
      } catch (e) {
        console.error(e);
        if (++falhas >= 2) { vivo.firstChild.classList.add('parado'); vivo.lastChild.textContent = 'Sem resposta'; }
      }
    }
    await ler();
    P.cada(2000, ler);
  }
});
