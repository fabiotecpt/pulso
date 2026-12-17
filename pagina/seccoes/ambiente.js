// O ambiente: os valores de agora, os mínimos e os máximos de hoje e dos últimos 30 dias, e dois
// gráficos com o mesmo intervalo, a temperatura (com o ponto de orvalho, que se pode esconder) e a
// humidade, cada um com a área dos extremos de cada quarto de hora.
'use strict';
Pulso.seccao({
  id: 'ambiente', rotulo: 'Ambiente', icone: 'ambiente',
  async abrir(v) {
    const P = Pulso, h = P.h, R = P.registos;
    // O "Ao vivo", ao lado do título: a última leitura aceite do sensor.
    const vivo = P.aoVivo();
    P.add(v, P.cabeca(['Ambiente', vivo], 'A temperatura e a humidade da divisão onde está o Monitor'));

    // ── três cartões, com as linhas alinhadas de um para o outro como numa tabela: o Agora (a temperatura,
    // a humidade e o ponto de orvalho, com o nome de cada linha), e os extremos de hoje e dos últimos 30 dias
    // (o mínimo a o máximo, pelos indicadores do ambiente), em que a cor e a unidade dizem a linha. O ponto
    // de orvalho não tem extremos: a linha dele fica vazia.
    const N = { t: 20022, hm: 20024, orv: 20025, leitura: 20026,
      hoje: { tMin: 20200, tMax: 20202, hMin: 20210, hMax: 20212 }, d30: { tMin: 20300, tMax: 20302, hMin: 20310, hMax: 20312 } };
    const numeros = [N.t, N.hm, N.orv, N.leitura, ...Object.values(N.hoje), ...Object.values(N.d30)];
    const infoOrvalho = P.botaoInfo(P.TEXTO_DO_ORVALHO, { abaixo: true });
    const elCartoes = h('div', { class: 'grelha ambiente' }, P.carregar());
    P.add(v, elCartoes);
    let x = {}, nasc = {};
    const t = n => P.textoDe(n, x[n], { unidade: false });
    const valor = (cor, uni, ...partes) => h('b', { style: cor ? `color:${P.cor(cor)}` : '' }, partes, h('em', {}, uni));
    const fila = (rot, val) => h('div', { class: 'fila' }, rot ? h('span', { class: 'rot' }, rot) : null, val);
    // Ao passar por cima de um extremo, uma dica diz quando aconteceu (o nascimento dele), como na Potência.
    const quando = (n, nome) => h('span', { title: [nome, P.quandoDoMaximo(nasc[n])].filter(Boolean).join(' ') }, t(n));
    const entre = (a, b) => [quando(a, 'Mínima'), ' ', h('span', { class: 'entre' }, 'a'), ' ', quando(b, 'Máxima')];
    const extremos = (rot, e) => h('div', { class: 'mos extremos' }, h('small', {}, rot),
      fila(null, valor('temp', '°C', entre(e.tMin, e.tMax))), fila(null, valor('hum', '%', entre(e.hMin, e.hMax))), fila(null, null));
    let falhas = 0;
    async function lerCartoes() {
      try { ({ v: x, nascimentos: nasc } = await P.api.estados(numeros)); }
      catch (e) { if (++falhas >= 2) vivo.falhou(); throw e; }
      falhas = 0; vivo.leu(x[N.leitura]);
      P.troca(elCartoes,
        h('div', { class: 'mos agora' }, h('small', {}, 'Agora'),
          fila('Temperatura', valor('temp', '°C', t(N.t))), fila('Humidade', valor('hum', '%', t(N.hm))),
          fila(['Ponto de orvalho', infoOrvalho], valor(null, '°C', t(N.orv)))),
        extremos('Hoje', N.hoje), extremos('Últimos 30 dias', N.d30));
    }
    try { await P.api.descrever(numeros); await lerCartoes(); } catch (e) { P.troca(elCartoes, P.falha(e)); }
    P.cada(5000, () => { if (!document.hidden) lerCartoes().catch(() => {}); }, v);

    // ── os gráficos, com o mesmo intervalo e o zoom ligado
    let comOrvalho = P.ler('ambiente.orvalho', true), dados = null;
    const sel = P.intervalo({ chave: 'ambiente', aoMudar: () => desenhar() });
    const elT = h('div', { class: 'grafico alto' }), elH = h('div', { class: 'grafico alto' }), notaT = h('p', { class: 'note' }), notaH = h('p', { class: 'note' });
    const caixaDoOrvalho = h('label', {}, h('input', { type: 'checkbox', checked: comOrvalho, onchange: e => {
      comOrvalho = e.target.checked; P.guardar('ambiente.orvalho', comOrvalho); if (dados) gT.definir(dados); } }),
      h('i', { style: `background:none;border-top:2px dashed ${P.cor('hum')};height:0;border-radius:0` }), 'Ponto de orvalho');
    P.add(v, h('div', { class: 'panel' }, h('div', { class: 'row between' }, sel.el, h('div', { class: 'legenda' }, caixaDoOrvalho)), h('h3', {}, 'Temperatura'), elT, notaT),
      h('div', { class: 'panel' }, h('h3', {}, 'Humidade'), elH, notaH));

    const hora = ms => P.horaLegal(ms, { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' });
    const graus = (x, casas = 1) => (x < 0 ? '−' : '') + P.num(Math.abs(x), casas, casas);
    const eixo = (min, max, intervalo, uni) => ({ type: 'value', min, max, interval: intervalo, axisLine: { show: false }, axisTick: { show: false },
      axisLabel: { color: P.cor('muted'), formatter: x => graus(x, 0) + ' ' + uni }, splitLine: { lineStyle: { color: P.cor('line'), type: 'dashed' } } });
    // As médias em degraus, cada uma a ocupar o seu bloco, como a área dos extremos: é o que se mede.
    const linha = (nome, dados, cor, passo, extra = {}) => ({ type: 'line', step: 'end', name: nome, data: P.patamares(dados, passo), symbol: 'none',
      lineStyle: { width: 2, color: P.cor(cor), ...(extra.tracejada ? { type: 'dashed', width: 1.5 } : {}) }, itemStyle: { color: P.cor(cor) }, z: 3 });

    // A temperatura: a escala vai de 0 a 40 °C, e alarga-se às dezenas quando os valores (o ponto de orvalho
    // incluído, se estiver à vista) saem dela.
    const gT = P.grafico(elT, d => {
      const base = P.base(), vistos = [...d.bt.flatMap(([, a, b]) => [a, b]), ...(comOrvalho ? d.orv.map(([, o]) => o) : [])].filter(x => x != null);
      const min = Math.min(0, Math.floor(Math.min(...vistos, 0) / 10) * 10), max = Math.max(40, Math.ceil(Math.max(...vistos, 40) / 10) * 10);
      return { ...base, grid: { ...base.grid, top: 16 }, xAxis: { ...P.eixoTempo(d.de, d.ate), axisPointer: P.SEM_SALTAR }, yAxis: eixo(min, max, 10, '°C'), dataZoom: P.zoom(),
        tooltip: { ...base.tooltip, formatter: ps => {
          const t = P.blocoDoCursor(ps, d.passo), b = d.mapa.get(t); if (!b) return '';
          const tt = ps.find(p => p.seriesName === 'Temperatura'), oo = ps.find(p => p.seriesName === 'Ponto de orvalho');
          return `<b>${hora(t * 1000)}</b>` +
            (tt && b.tmed != null ? `<br>${tt.marker}Temperatura: <b>${graus(b.tmed / 10)} °C</b>` + (b.tmin != null ? ` <span style="opacity:.7">(${graus(b.tmin / 10)} a ${graus(b.tmax / 10)})</span>` : '') : '') +
            (oo && b.orv != null ? `<br>${oo.marker}Ponto de orvalho: <b>${graus(b.orv)} °C</b>` : ''); } },
        series: [...P.banda('t', 'temp', d.bt, { passo: d.passo, opacidade: 0.16, nome: 'Extremos da temperatura' }), linha('Temperatura', d.t, 'temp', d.passo),
          ...(comOrvalho ? [linha('Ponto de orvalho', d.orv, 'hum', d.passo, { tracejada: true })] : [])] };
    });
    // A humidade: de 0 a 100 %, sempre.
    const gH = P.grafico(elH, d => {
      const base = P.base();
      return { ...base, grid: { ...base.grid, top: 16 }, xAxis: { ...P.eixoTempo(d.de, d.ate), axisPointer: P.SEM_SALTAR }, yAxis: eixo(0, 100, 25, '%'), dataZoom: P.zoom(),
        tooltip: { ...base.tooltip, formatter: ps => {
          const t = P.blocoDoCursor(ps, d.passo), b = d.mapa.get(t), hh = ps.find(p => p.seriesName === 'Humidade'); if (!b || !hh) return '';
          return `<b>${hora(t * 1000)}</b>` + (b.hmed != null ? `<br>${hh.marker}Humidade: <b>${P.num(b.hmed, 0)} %</b>` +
            (b.hmin != null ? ` <span style="opacity:.7">(${b.hmin} a ${b.hmax})</span>` : '') : ''); } },
        series: [...P.banda('h', 'hum', d.bh, { passo: d.passo, opacidade: 0.12, nome: 'Extremos da humidade' }), linha('Humidade', d.h, 'hum', d.passo)] };
    });
    // O zoom e o balão andam juntos nos dois gráficos.
    if (gT.echarts && gH.echarts) echarts.connect([gT.echarts, gH.echarts]);

    // Os pontos são de 15 min, ou de 1 h num intervalo de mais de 8 dias. Aproximar troca-os pelos de 15 min,
    // e afastar volta à hora: aproximado ao quarto de hora, cada ponto é o seu quarto de hora.
    const passoPara = dur => dur > 8 * 86400 ? 3600 : 900;
    let lidos = null, passoAVista = null;
    function construirDados(passo) {
      const { de, ate, regs, placa } = lidos;
      const b = P.agrupar(regs, passo, { tmed: [r => r.tmed, 'media'], tmin: [r => r.tmin, 'min'], tmax: [r => r.tmax, 'max'], hmed: [r => r.hmed, 'media'], hmin: [r => r.hmin, 'min'], hmax: [r => r.hmax, 'max'] });
      const L = f => P.comLacunas(b, passo, f);
      const orvalho = x => { if (!placa || x.tmed == null || x.hmed == null) return null; const o = placa.ambPontoDeOrvalho(x.tmed / 10, x.hmed); return Number.isNaN(o) ? null : Math.round(o * 10) / 10; };
      for (const x of b) x.orv = orvalho(x);
      return { de, ate, passo, mapa: new Map(b.map(x => [x.utc, x])),
        t: L(x => x.tmed == null ? null : x.tmed / 10), orv: L(x => x.orv), h: L(x => x.hmed),
        bt: L(x => x).map(([t, x]) => [t, x && x.tmin != null ? x.tmin / 10 : null, x && x.tmax != null ? x.tmax / 10 : null]),
        bh: L(x => x).map(([t, x]) => [t, x ? x.hmin : null, x ? x.hmax : null]) };
    }
    // Os dois gráficos estão ligados: o zoom de um chega ao outro, e cada um refina-se a si.
    for (const g of [gT, gH]) if (g.aoAproximar) g.aoAproximar((de, ate) => {
      if (!lidos) return;
      const passo = passoPara(ate - de); if (passo === passoAVista) return;
      passoAVista = passo; dados = construirDados(passo); gT.refinar(dados); gH.refinar(dados);
    });

    let pedido = 0;
    async function desenhar() {
      const meu = ++pedido, { de, ate, ateAgora } = sel.atual(), dur = ate - de;
      P.troca(notaT); P.troca(notaH); gT.aLer(0); gH.aLer(0);
      try {
        const regs = await R.ler('ambiente', de, ateAgora, f => { if (meu === pedido) { gT.aLer(f); gH.aLer(f); } });
        // O ponto de orvalho de cada quarto de hora, pela conta da placa (WebAssembly). Sem ela, não há linha.
        const placa = await P.placa().catch(() => null);
        if (meu !== pedido) return;
        lidos = { de, ate, regs, placa }; passoAVista = passoPara(dur); dados = construirDados(passoAVista);
        gT.definir(dados); gH.definir({ ...dados });
        // As frases: os extremos e a média das médias de 15 min do intervalo.
        const media = xs => xs.reduce((s, x) => s + x, 0) / xs.length;
        const rt = regs.filter(r => !r.vazio && r.tmin != null), rh = regs.filter(r => !r.vazio && r.hmin != null);
        P.troca(notaT, rt.length ? `No intervalo, a temperatura variou entre ${graus(Math.min(...rt.map(r => r.tmin)) / 10)} e ${graus(Math.max(...rt.map(r => r.tmax)) / 10)} °C. A média é de ${graus(media(rt.map(r => r.tmed)) / 10)} °C.` : 'Sem registos neste intervalo.');
        P.troca(notaH, rh.length ? `No intervalo, a humidade variou entre ${Math.min(...rh.map(r => r.hmin))} e ${Math.max(...rh.map(r => r.hmax))} %. A média é de ${P.num(media(rh.map(r => r.hmed)), 0)} %.` : 'Sem registos neste intervalo.');
      } catch (e) { if (meu === pedido) { gT.falhou(e); gH.falhou(e); } }
    }
    sel.iniciar();
  }
});
