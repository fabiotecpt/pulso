// A energia: o resumo de hoje, da fatura e da estimativa (as grandezas da agregacao_energia),
// e o gráfico de um intervalo, com o consumo empilhado por período acima do zero e a injetada
// abaixo; num trifásico, também por fase. O gráfico faz as contas no browser (provisório: os
// registos, no núcleo) e confere-se com o que o Mostrador publica para hoje.
'use strict';
Pulso.seccao({
  id: 'energia', rotulo: 'Energia', icone: 'energia',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo, R = P.registos;
    const opcao = R.opcaoDosGraficos(), periodos = R.PERIODOS[opcao];
    const nomeOpcao = { simples: 'simples', bi_horario: 'bi-horário', tri_horario: 'tri-horário' }[opcao];
    P.add(v, P.cabeca('Energia', `Os períodos ${nomeOpcao === 'bi-horário' ? 'bi' : 'tri'}-horários, no ciclo ${M.ciclo === 'semanal' ? 'semanal' : 'diário'}`));

    // ── o resumo: as grandezas de hoje, da fatura e da estimativa
    const semanal = M.ciclo === 'semanal';
    const AMBITOS = [['Hoje', 11200, 'hoje'], ['Fatura até hoje', 11600, 'fatura'], ['Estimativa do mês', 12400, 'estimativa']];
    // Os números de cada âmbito: o simples +0, os períodos do ciclo +1 a +3 (+11 a +13 no semanal) e o fora de vazio +9 (+19);
    // o excedente é o mesmo com +20.
    const desloc = { S: 0, V: semanal ? 11 : 1, P: semanal ? 12 : 2, C: semanal ? 13 : 3, F: semanal ? 19 : 9 };
    const numeros = AMBITOS.flatMap(([, b]) => [0, 20].flatMap(x => periodos.map(([l]) => b + x + desloc[l]).concat(b + x)));
    const resumo = h('div', { class: 'grelha' }), pormenor = h('div', {});
    P.add(v, resumo, h('details', { class: 'pormenor panel' }, h('summary', {}, 'Por período'), pormenor));
    try {
      const { v: x } = await P.api.estados([...numeros, 11012, 11013]);
      const dias = Math.round((Date.parse(x[11013]) - Date.parse(x[11012])) / 864e5);
      P.troca(resumo, AMBITOS.map(([rot, b]) => h('div', { class: 'mos' }, h('small', {}, rot),
        h('div', { class: 'v' }, P.kwh(x[b] || 0), h('em', {}, 'kWh')),
        h('div', { class: 'd' }, M.exporta ? `injetados ${P.kwh(x[b + 20] || 0)} kWh` : b === 11600 ? `fatura de ${dias} dias` : 'consumidos'))));
      const linhas = periodos.map(([l, rot, cor]) => h('tr', {}, h('td', {}, h('span', { class: 'legenda' }, h('span', {}, h('i', { style: `background:${P.cor(cor)}` }), rot))),
        AMBITOS.map(([, b]) => h('td', { class: 'r num' }, P.kwh(x[b + desloc[l]] || 0) + (M.exporta ? ` · ${P.kwh(x[b + 20 + desloc[l]] || 0)}` : '')))));
      P.troca(pormenor, h('div', { class: 'tbl' }, h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'Período'), AMBITOS.map(([r]) => h('th', { class: 'r' }, r)))),
        h('tbody', {}, linhas))), h('p', { class: 'note' }, 'Em kWh' + (M.exporta ? ': consumidos · injetados.' : '.')));
    } catch (e) { P.troca(resumo, P.falha(e)); }

    // ── o gráfico
    const elG = h('div', { class: 'grafico alto' });
    const conf = h('span', { class: 'tag' }, 'a conferir…');
    let vista = P.ler('energia.vista', 'periodo');
    if (!M.tri) vista = 'periodo';
    const abas = M.tri ? h('div', { class: 'tabs', role: 'tablist' }, [['periodo', 'Por período'], ['fase', 'Por fase']].map(([k, l]) =>
      h('button', { role: 'tab', 'aria-selected': String(vista === k), onclick: e => { vista = k; P.guardar('energia.vista', k); [...e.target.parentNode.children].forEach(b => b.setAttribute('aria-selected', String(b === e.target))); desenhar(); } }, l))) : null;
    const legenda = h('div', {});
    const totais = h('div', { class: 'note' });
    const sel = P.intervalo({ chave: 'energia', aoMudar: () => desenhar() });
    P.add(v, h('div', { class: 'panel' }, h('div', { class: 'row between' }, sel.el, abas), elG, h('div', { class: 'row between' }, legenda, conf), totais));

    const g = P.grafico(elG, (d) => {
      const base = P.base(), tooltipFmt = x => x == null ? '—' : P.num(Math.abs(x) / 1000, 2) + ' kWh';
      return { ...base, grid: { ...base.grid, top: 16 },
        xAxis: { ...P.eixoTempo(d.de, d.ate), type: 'time' },
        yAxis: P.eixoValor({ name: 'kWh', nameTextStyle: { color: P.cor('muted'), align: 'right' }, axisLabel: { color: P.cor('muted'), formatter: x => P.num(x / 1000, 1).replace(/,0$/, '') } }),
        tooltip: { ...base.tooltip, axisPointer: { type: 'shadow' }, valueFormatter: tooltipFmt,
          formatter: ps => { const ms = ps[0].value[0], hora = x => P.horaLegal(x, { hour: '2-digit', minute: '2-digit' });
            const t = d.passo >= 86400 ? P.horaLegal(ms, { weekday: 'short', day: 'numeric', month: 'short' }) : `${hora(ms - 1800000)} às ${hora(ms + 1800000)}`;
            const linhas = ps.filter(p => p.value[1]).map(p => `${p.marker}${p.seriesName}: <b>${tooltipFmt(p.value[1])}</b>`);
            const soma = ps.filter(p => p.value[1] > 0).reduce((s, p) => s + p.value[1], 0);
            return `<b>${t}</b><br>${linhas.join('<br>')}${linhas.length > 1 ? `<br>Consumo total: <b>${tooltipFmt(soma)}</b>` : ''}`; } },
        dataZoom: P.zoom(),
        series: d.series.map(s => ({ type: 'bar', stack: 'e', stackStrategy: 'samesign', name: s.nome, data: s.dados, barMaxWidth: 28, barCategoryGap: '20%',
          itemStyle: { color: P.cor(s.cor), borderRadius: s.topo ? (s.pilha === 'x' ? [0, 0, 4, 4] : [4, 4, 0, 0]) : 0 }, emphasis: { focus: 'series' } }))
      };
    });

    let pedido = 0;
    async function desenhar() {
      const meu = ++pedido, { de, ate, ateAgora, modo } = sel.atual();
      const passo = modo === 'dia' ? 3600 : 86400;
      try {
        const regs = await R.ler(vista === 'fase' ? 'tri_energia' : 'energia', de - 300, Math.min(ate, ateAgora + 300));
        if (meu !== pedido) return;
        const cls = await R.classificador(opcao, M.ciclo);
        // Os baldes: de hora a hora num dia, de dia a dia no resto (os dias legais, com a mudança de hora).
        const baldes = []; for (let t = de; t < ate; t = passo === 3600 ? t + 3600 : P.hora.somarDias(t, 1)) baldes.push(t);
        const balde = (utc) => { let lo = 0, hi = baldes.length - 1; while (lo < hi) { const m = (lo + hi + 1) >> 1; if (baldes[m] <= utc) lo = m; else hi = m - 1; } return lo; };
        const meio = i => ((baldes[i] + (baldes[i + 1] || ate)) / 2) * 1000;
        let series = [];
        const somaC = {}, somaX = { t: 0 };
        if (vista === 'fase') {
          const cores = ['l1', 'l2', 'l3'];
          for (let f = 0; f < 3; f++) {
            const q = R.quartos(regs, f), c = new Array(baldes.length).fill(0), x = new Array(baldes.length).fill(0);
            for (const [k, e] of q) { const u = k * 900; if (u < de || u >= ate) continue; const b = balde(u); c[b] += e.c; x[b] += e.x; }
            series.push({ nome: 'L' + (f + 1), pilha: 'c', cor: cores[f], topo: f === 2, dados: baldes.map((t, i) => [meio(i), c[i] || null]) });
            if (M.exporta) series.push({ nome: 'L' + (f + 1) + ' injetada', pilha: 'x', cor: cores[f], topo: f === 2, dados: baldes.map((t, i) => [meio(i), x[i] ? -x[i] : null]) });
            somaC['L' + (f + 1)] = c.reduce((a, b) => a + b, 0);
          }
          P.troca(legenda, P.legenda([['L1', 'l1'], ['L2', 'l2'], ['L3', 'l3']]));
        } else {
          const q = R.quartos(regs);
          const por = Object.fromEntries(periodos.map(([l]) => [l, new Array(baldes.length).fill(0)])), x = new Array(baldes.length).fill(0);
          for (const [k, e] of q) { const u = k * 900; if (u < de || u >= ate) continue; const b = balde(u), l = cls(k); if (por[l]) por[l][b] += e.c; x[b] += e.x; }
          series = periodos.map(([l, rot, cor], i) => ({ nome: rot, pilha: 'c', cor, topo: i === periodos.length - 1, dados: baldes.map((t, j) => [meio(j), por[l][j] || null]) }));
          if (M.exporta) series.push({ nome: 'Injetada', pilha: 'x', cor: 'sun', topo: true, dados: baldes.map((t, j) => [meio(j), x[j] ? -x[j] : null]) });
          for (const [l, rot] of periodos) somaC[rot] = por[l].reduce((a, b) => a + b, 0);
          somaX.t = x.reduce((a, b) => a + b, 0);
          P.troca(legenda, P.legenda([...periodos.map(([, rot, cor]) => [rot, cor]), M.exporta ? ['Injetada', 'sun'] : null]));
        }
        const tot = Object.values(somaC).reduce((a, b) => a + b, 0);
        P.troca(totais, `Consumo no intervalo: ${P.kwh(tot)} kWh (` + Object.entries(somaC).map(([k, w]) => `${k.toLowerCase()} ${P.kwh(w)}`).join(', ') + ')' +
          (M.exporta && vista !== 'fase' ? ` · injetados ${P.kwh(somaX.t)} kWh` : '') + '. Para aproximar: dois dedos, ou o Shift com a roda.');
        g.definir({ de, ate, passo, series });
      } catch (e) { if (meu === pedido) P.troca(totais, P.falha(e)); }
    }
    sel.iniciar();

    // A conferência: os quartos de hoje somados pela página contra os do Mostrador.
    R.conferirHoje().then(r => {
      conf.className = 'tag ' + (r.bate ? 'ok' : 'mau');
      conf.textContent = r.bate ? 'Hoje confere com o Mostrador' : `Hoje difere do Mostrador em ${P.num(r.diferencaWh / 1000, 2)} kWh`;
      conf.title = 'Vazio, ponta, cheia (Wh). Página: ' + ['V', 'P', 'C'].map(l => Math.round(r.pagina[l])).join(' / ') + '. Mostrador: ' + ['V', 'P', 'C'].map(l => r.mostrador[l]).join(' / ');
    }).catch(() => { conf.textContent = 'sem conferência'; });
  }
});
