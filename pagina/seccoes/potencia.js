// A potência aparente, a que o disjuntor do contador (o ICP) julga: os valores em cartões, o gráfico da
// média com o máximo momentâneo, e a potência contratada recomendada (com a subscrição).
// Só o consumo conta para a contratada, se o contador não controlar a exportação: o gráfico mostra a
// injetada abaixo do zero, e os cartões mostram o consumo, com o sentido escrito.
'use strict';
Pulso.seccao({
  id: 'potencia', rotulo: 'Potência', icone: 'potencia',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo, R = P.registos, UNI = P.uniAparente();
    // O limite de cada fase vem do Mostrador, como a contratada; e os parâmetros do ICP, lidos uma vez, para a
    // recomendada. Sem eles, os de fábrica.
    const { v: icp } = await P.api.estados([P.LIMITE_POR_FASE, 15004, 15005, 15006, 15007]);
    const contratada = (M.kva || 0) * 1000, porFase = icp[P.LIMITE_POR_FASE] || null;
    const k10 = (M.tri ? icp[15006] : icp[15005]) ?? (M.tri ? 13 : 12), constanteQ = icp[15004] ?? 50, spmf = icp[15007] || 0;
    const FASES = M.tri ? [1, 2, 3] : [];
    const va = x => `${P.aparente(x)} ${UNI}`;
    // O "Ao vivo", ao lado do título: a leitura do contador, como no Resumo.
    const vivo = P.aoVivo();
    P.add(v, P.cabeca(['Potência', vivo], 'A potência aparente da sua casa, comparada com a contratada'));

    // ── os cartões: do total e, num trifásico, os mesmos de cada fase, que abrem ao carregar na linha. Cada
    // máximo diz o sentido e quando aconteceu (o nascimento dele).
    const N = f => ({ hMax: 15210 + 40 * f, hSentido: 15213 + 40 * f, mMax: 15410 + 40 * f, mSentido: 15413 + 40 * f, fantasma: 15071 + 2 * f });
    const JANELA = [15002, 15003], series = [0, ...FASES], numeros = [...P.NUMEROS_DA_APARENTE, ...series.flatMap(f => Object.values(N(f))), ...JANELA];
    const elCartoes = series.map(() => h('div', { class: 'grelha quatro' }, P.carregar()));
    P.add(v, elCartoes[0]);
    if (M.tri) {
      const fases = h('div', { class: 'fases', hidden: true }, FASES.map(f => [h('h3', {}, 'Fase ' + f), elCartoes[f]]));
      const rot = h('span', {}, 'Ver por fase');
      P.add(v, h('button', { type: 'button', class: 'abre-fases', 'aria-expanded': 'false', onclick: e => {
        fases.hidden = !fases.hidden; e.currentTarget.setAttribute('aria-expanded', String(!fases.hidden)); rot.textContent = fases.hidden ? 'Ver por fase' : 'Esconder as fases'; } },
        rot, P.svg('depois', 16)), fases);
    }
    // As explicações criam-se uma vez: refeitas a cada leitura, o balão fechava-se sozinho.
    const infos = series.map(() => P.botaoInfo(P.textoDoFantasma(), { abaixo: true }));
    // O que conta para a contratada, só quando há o que injetar.
    if (M.exporta) await P.api.descrever([15008]);
    const infosDoQueConta = series.map(() => M.exporta ? P.botaoInfo(P.textoDoQueConta(), { abaixo: true }) : null);
    const cartao = (rot, valor, uni, nota, alto) => h('div', { class: 'mos' }, h('small', {}, rot),
      h('div', { class: 'v' + (alto ? ' alto' : '') }, valor, h('em', {}, uni)), nota ? h('div', { class: 'd' }, nota) : null);
    let falhas = 0;
    async function lerCartoes() {
      let x, nascimentos;
      try { ({ v: x, nascimentos } = await P.api.estados(numeros)); falhas = 0; }
      catch (e) { if (++falhas >= 2) vivo.falhou(); throw e; }
      vivo.leu(nascimentos[1001]);
      for (const f of series) {
        const n = N(f), lim = f ? porFase : contratada, a = P.aparenteAgora(x, f);
        infos[f].querySelector('.balao').textContent = P.textoDoFantasma(x[JANELA[0]], x[JANELA[1]], x[n.fantasma] == null);
        const w = x[n.fantasma] == null ? ['—', 'W'] : P.potencia(x[n.fantasma]).split(/\s(?=k?W$)/);
        // Sem exportação só há um sentido, e não se diz.
        const notas = (...t) => { const s = t.filter(Boolean).join(' · '); return s ? s[0].toUpperCase() + s.slice(1) : null; };
        const maximo = (k, s) => x[k] == null ? null : notas(P.sentidoDoMaximo(x[s]), P.quandoDoMaximo(nascimentos[k]));
        P.troca(elCartoes[f],
          cartao(['Agora', infosDoQueConta[f]], P.aparente(a.va), UNI, notas(P.sentidoAgora(a), lim && a.conta != null ? `${Math.round(a.conta / lim * 100)} % da contratada` : null), lim > 0 && a.conta > lim),
          cartao('Máximo de hoje', P.aparente(x[n.hMax]), UNI, maximo(n.hMax, n.hSentido), lim > 0 && x[n.hMax] > lim),
          cartao('Máximo em 30 dias', P.aparente(x[n.mMax]), UNI, maximo(n.mMax, n.mSentido), lim > 0 && x[n.mMax] > lim),
          cartao(['Consumo fantasma', infos[f]], w[0], w[1]));
      }
    }
    lerCartoes().catch(e => P.troca(elCartoes[0], P.falha(e)));
    P.cada(2000, () => { if (!document.hidden) lerCartoes().catch(() => {}); }, v);

    // ── o gráfico
    // Cada série tem a linha da média e, a partir dela, o sombreado até ao máximo momentâneo, que ocupa os
    // 5 min inteiros em que aconteceu. O consumo fica acima do zero e a injetada abaixo; a caixa junta os
    // dois, e mostra o que circula nos cabos. No trifásico escolhe-se o que se vê, e começa só com o total.
    const SERIES = M.tri ? [['Total', 'accent'], ['Fase 1', 'fora'], ['Fase 2', 'l2'], ['Fase 3', 'l3']] : [['Total', 'accent']];
    const visivel = SERIES.map((_, k) => k === 0);
    let juntar = false;
    const sel = P.intervalo({ chave: 'potencia', modos: ['hora', 'meiodia', 'dia', 'semana', 'mes', 'escolha'], aoMudar: () => desenhar() });
    const elG = h('div', { class: 'grafico alto' }), legenda = h('div'), nota = h('p', { class: 'note' });
    const amostra = (cor, op = 1) => h('i', { style: `background:${P.cor(cor)};opacity:${op}` });
    const caixas = M.tri ? h('div', { class: 'legenda' }, SERIES.map(([rot, cor], k) => h('label', {},
      h('input', { type: 'checkbox', checked: visivel[k], onchange: e => { visivel[k] = e.target.checked; if (dados) pintar(); } }), amostra(cor), rot))) : null;
    const caixaDeJuntar = M.exporta ? h('div', { class: 'legenda' }, h('label', {},
      h('input', { type: 'checkbox', onchange: e => { juntar = e.target.checked; if (dados) pintar(); } }), 'Juntar consumo e injeção')) : null;
    // Sem a subscrição, o convite da recomendada vem antes do gráfico; com ela, a recomendada fica no fim.
    const elRecomendada = recomendada();
    if (!P.subAtiva()) P.add(v, elRecomendada);
    P.add(v, h('div', { class: 'panel' }, h('div', { class: 'row between' }, sel.el, caixaDeJuntar), elG, caixas, legenda, nota));
    const duracao = P.duracaoDoBloco;
    const corDaInjetada = k => k ? SERIES[k][1] : 'injeta';

    const g = P.grafico(elG, d => {
      const base = P.base(), emKva = UNI === 'kVA';
      const primeiraFase = SERIES.findIndex((_, k) => k && visivel[k]);
      // A linha da contratada também fica do lado da injetada, se o contador a controlar.
      const linhaDe = k => {
        const valor = k === 0 ? contratada : k === primeiraFase ? porFase : 0; if (!valor) return undefined;
        return { ...P.linhaFixa(valor, `${k ? 'Por fase' : 'Contratada'} ${va(valor)}`, 'bad'), data: [valor, ...(M.icp.exportacao && d.fundo < 0 ? [-valor] : [])].map(y => ({ yAxis: y })) };
      };
      return { ...base, grid: { ...base.grid, top: 26 },
        xAxis: { ...P.eixoTempo(d.de, d.ate), axisLine: { onZero: false, lineStyle: { color: P.cor('line') } }, axisPointer: P.SEM_SALTAR },
        yAxis: P.eixoValor({ min: d.fundo, max: d.topo, interval: d.intervalo, name: UNI, nameTextStyle: { color: P.cor('muted'), align: 'right' },
          axisLabel: { color: P.cor('muted'), formatter: x => emKva ? P.num(x / 1000, 1) : P.num(x) } }),
        tooltip: { ...base.tooltip, formatter: ps => {
          // Como na Tensão e no Ambiente: o bloco, e uma tabela com a média e a máxima lado a lado (não há mínima),
          // uma linha por lado: o Consumo e a Injeção, quando há injeção à vista; num trifásico, por série.
          const t = P.blocoDoCursor(ps, d.passo), separa = d.fundo < 0;
          const linha = (p, rot) => p ? [rot || null, va(Math.round(p[0])), p[1] != null ? va(p[1]) : null] : null;
          const linhas = d.series.flatMap(s => { const fase = M.tri ? SERIES[s.k][0] + (separa ? ' · ' : '') : '';
            const houve = s.sentidos?.get(t);
            return [houve && !houve.consumo ? null : linha(s.acima.mapa.get(t), fase + (separa ? 'Consumo' : '')),
              houve && !houve.injecao ? null : linha(s.abaixo.mapa.get(t), fase + 'Injeção')]; }).filter(Boolean);
          return linhas.length ? P.balaoDosExtremos(P.blocoEmTexto(t, d.passo), linhas, ['Média', 'Máxima']) : ''; } },
        dataZoom: P.zoom(),
        series: d.series.flatMap(({ k, acima, abaixo }) => [[acima, 1, SERIES[k][1], ''], [abaixo, -1, corDaInjetada(k), 'i']].flatMap(([lado, sinal, nomeDaCor, id]) => {
          const cor = P.cor(nomeDaCor), comum = { type: 'line', step: 'end', stack: 's' + id + k, symbol: 'none', itemStyle: { color: cor } };
          return [
            { ...comum, id: 'media' + id + k, data: lado.pontos.map(([t, a]) => [t, a == null ? null : sinal * a]), lineStyle: { width: 1.7, color: cor }, z: 3, markLine: sinal > 0 ? linhaDe(k) : undefined },
            { ...comum, id: 'maximo' + id + k, data: lado.pontos.map(([t, a, m]) => [t, a == null ? null : sinal * Math.max(0, (m ?? a) - a)]), lineStyle: { opacity: 0 }, areaStyle: { color: cor, opacity: 0.34 }, silent: true, z: 2 }
          ];
        })) };
    });

    // Os registos ficam em memória: aproximar refaz as médias com mais pormenor, sem os voltar a pedir.
    let dados = null, pedido = 0, passoAVista = 0;
    const valorMedio = k => k ? r => r.s[k - 1] : r => R.totalDaAparente(r.s), valorMaximo = k => k ? r => r.smax[k - 1] : r => r.smaxTotal;
    // Os pontos de um lado do zero: [ms, média, máximo]. Um intervalo em falta parte a linha, depois de o
    // último valor durar o tempo dele.
    function lado(baldes, passo) {
      const pontos = [], mapa = new Map(); let fim = null, ultimo = null;
      for (const [utc, a, m] of baldes) {
        if (fim != null && utc !== fim) pontos.push([fim * 1000, ultimo[0], ultimo[1]], [fim * 1000 + 1, null, null]);
        ultimo = [a, m]; fim = utc + passo;
        mapa.set(utc, ultimo); pontos.push([utc * 1000, a, m]);
      }
      if (ultimo) pontos.push([fim * 1000, ultimo[0], ultimo[1]]);
      return { pontos, mapa };
    }
    // Os sentidos que houve num minuto, pelos segundos a consumir que cada registo guarda: com 60, não houve
    // injeção; com 0, não houve consumo. No total de um trifásico, conta qualquer fase. Sem o registo, não se sabe.
    const sentidosDe = (k, r) => {
      const xs = (k ? [r.s[k - 1]] : r.s).filter(Boolean); if (!xs.length) return null;
      return { consumo: xs.some(x => x.seg > 0), injecao: xs.some(x => x.seg < 60) };
    };
    function construir(de, ate, passo) {
      const dentro = r => r.utc >= de && r.utc < ate, min = dados.min.filter(dentro), ext = dados.ext.filter(dentro);
      return SERIES.map((_, k) => k).filter(k => visivel[k]).map(k => {
        const passoExt = Math.max(300, passo), media = valorMedio(k), maxima = valorMaximo(k), campo = (f, c) => r => { const x = f(r); return x && x[c]; };
        const maximos = new Map(P.agrupar(ext, passoExt, { i: [campo(maxima, 'i'), 'max'], e: [campo(maxima, 'e'), 'max'], c: [r => { const x = maxima(r); return x && R.nosCabos(x); }, 'max'] }).map(b => [b.utc, b]));
        const baldes = P.agrupar(min, passo, { i: [campo(media, 'i'), 'media'], e: [campo(media, 'e'), 'media'] }).filter(b => b.i != null)
          .map(b => ({ utc: b.utc, i: b.i, e: b.e, m: maximos.get(Math.floor(b.utc / passoExt) * passoExt) || { i: null, e: null, c: null } }));
        // Com a média ao minuto, o sentido que não houve num minuto sai desse minuto, no gráfico e no balão: a
        // máxima, que é dos 5 min, seria de outro minuto.
        const sentidos = passo === 60 ? new Map(min.map(r => [r.utc, sentidosDe(k, r)]).filter(([, x]) => x)) : null;
        if (juntar) return { k, acima: lado(baldes.map(b => [b.utc, b.i + b.e, b.m.c]), passo), abaixo: lado([], passo) };
        // Cada lado só se desenha quando houve alguma coisa nele: sem isso, ficava uma linha em cima do zero.
        const houve = (b, sentido) => sentidos?.get(b.utc)?.[sentido] !== false;
        return { k, sentidos,
          acima: lado(baldes.filter(b => (b.i || b.m.i || !b.e) && houve(b, 'consumo')).map(b => [b.utc, b.i, b.m.i]), passo),
          abaixo: lado(baldes.filter(b => (b.e || b.m.e) && houve(b, 'injecao')).map(b => [b.utc, b.e, b.m.e]), passo) };
      });
    }
    // A legenda, como na Tensão e no Ambiente: a forma (a linha da média e o sombreado da máxima, cada um com o seu
    // bloco, que muda com o zoom), as cores do total (num trifásico, as das fases estão nas caixas) e a contratada.
    function escreverLegenda(passo, injeta) {
      const neutra = M.tri ? 'muted' : 'accent', comTotal = visivel[0];
      P.troca(legenda, P.legenda([
        [`Média ${duracao(passo)}`, neutra, 'linha'],
        [`Máxima ${duracao(Math.max(300, passo))}`, neutra, 'area'],
        !M.tri ? [juntar ? 'Consumo e injeção' : 'Consumo', 'accent'] : null,
        comTotal && injeta && !juntar ? [M.tri ? 'Injeção do total' : 'Injeção', 'injeta'] : null,
        ['Contratada', 'bad', true]]));
    }
    let injetaAVista = false;
    function pintar() {
      const { de, ate } = dados, passo = passoAVista = P.resolucao(ate - de, 60), s = construir(de, ate, passo);
      const maiorDe = lados => { let x = 0; for (const { mapa } of lados) for (const [a, m] of mapa.values()) x = Math.max(x, a, m || 0); return x; };
      // O topo: o maior valor à vista, com a linha da contratada sempre dentro. O fundo só desce se houve injetada.
      const limite = visivel[0] ? contratada : visivel.some(Boolean) ? porFase || 0 : 0, injetada = maiorDe(s.map(x => x.abaixo));
      const acima = Math.max(limite || 1000, maiorDe(s.map(x => x.acima))), abaixo = injetada && M.icp.exportacao ? Math.max(limite, injetada) : injetada;
      // O topo e o fundo são múltiplos do intervalo, para os números do eixo ficarem certos dos dois lados do zero.
      const bruto = (acima + abaixo) * 1.08 / 5, intervalo = [200, 500, 1000, 2000, 3000, 5000, 10000, 20000].find(x => x >= bruto) || 50000, ate1 = x => Math.ceil(x * 1.04 / intervalo) * intervalo;
      injetaAVista = injetada > 0; escreverLegenda(passo, injetaAVista);
      g.definir({ de, ate, passo, intervalo, topo: ate1(acima), fundo: abaixo ? -ate1(abaixo) : 0, series: s });
    }
    // Aproximar num intervalo longo troca os valores médios por outros mais finos, só na parte à vista.
    g.aoAproximar((de, ate) => {
      if (!dados) return;
      const passo = P.resolucao(ate - de, 60), margem = ate - de;
      if (passo === passoAVista && passo === P.resolucao(dados.ate - dados.de, 60)) return;
      passoAVista = passo; escreverLegenda(passo, injetaAVista); g.refinar({ passo, series: construir(Math.max(dados.de, de - margem), Math.min(dados.ate, ate + margem), passo) });
    });

    async function desenhar() {
      const meu = ++pedido, { de, ate, ateAgora } = sel.atual();
      const aLer = f => { if (meu === pedido) g.aLer(f); };
      P.troca(nota); aLer(0);
      try {
        const min = await R.ler(M.tri ? 'tri_eletrico' : 'mono_eletrico', de, ateAgora, f => aLer(f * 0.7));
        const ext = await R.ler(M.tri ? 'tri_extremos' : 'mono_extremos', de, ateAgora, f => aLer(0.7 + f * 0.3));
        if (meu !== pedido) return;
        dados = { de, ate, min, ext }; pintar();
        if (!ext.some(r => r.smaxTotal)) P.troca(nota, 'Sem registos neste intervalo.');
      } catch (e) { if (meu === pedido) g.falhou(e); }
    }
    if (P.subAtiva()) P.add(v, elRecomendada);
    sel.iniciar();

    // ── a potência contratada recomendada
    function recomendada() {
      // A tolerância do Mostrador (toleranciaDoIcpMonofasico ou Trifasico), e a de fábrica se não se puder ler.
      const K = P.num(k10 / 10, 1, 1);
      const info = P.botaoInfo(`O disjuntor do contador não corta a luz logo que se passa da potência contratada: só conta acima de ${K} vezes esse valor, e corta tanto mais depressa quanto maior for o excesso.`, { abaixo: true });
      const painel = h('div', { class: 'panel' }, h('div', { class: 'row between' }, h('h3', {}, 'Potência contratada recomendada ', info), P.marcaDaSubscricao()));
      if (!P.subAtiva()) return convidar(painel);
      const PERIODOS = [[1, 'Último mês'], [3, '3 meses'], [6, '6 meses'], [12, '12 meses'], [0, 'Todos os dados']];
      const escolha = h('select', { 'aria-label': 'Período em análise' }, PERIODOS.map(([m, rot]) => h('option', { value: m }, rot)));
      const botao = h('button', { type: 'button', class: 'btn pri', onclick: () => simular(Number(escolha.value)) }, 'Simular'), saida = h('div', { class: 'simulacao' });
      P.add(painel, h('p', { class: 'texto sub' }, 'Simula o disjuntor com o consumo da sua casa, e diz qual é a potência mais baixa que não lhe cortava a luz.'),
        h('div', { class: 'row' }, escolha, botao), saida);

      async function simular(meses) {
        botao.disabled = true;
        const roda = P.roda('A ler e a simular'); P.troca(saida, roda);
        try {
          const r = await correr(meses, f => roda.andar(f));
          if (saida.isConnected) P.troca(saida, mostrar(r));
        } catch (e) { P.troca(saida, P.falha(e)); }
        botao.disabled = false;
      }
      return painel;
    }

    // Sem a subscrição: a pergunta, com os dias que o Mostrador já tem, e uma tabela desfocada sem números verdadeiros.
    function convidar(painel) {
      const dias = h('span', {}, 'O Pulso já está a guardar os dados que respondem.');
      primeiroRegisto().then(t => { const n = t ? Math.floor((P.agoraUtc() - t) / 86400) : 0; if (n > 1) dias.textContent = `O Pulso já tem ${P.num(n)} dias de dados da sua casa para responder.`; }).catch(() => {});
      return P.add(painel, h('div', { class: 'convite' },
        h('div', {}, h('b', {}, 'Está a pagar potência a mais?'), h('p', { class: 'texto' }, dias, ' Com a subscrição, simula o disjuntor em cada potência e diz-lhe qual é a mais baixa que não lhe corta a luz.'),
          h('a', { class: 'btn pri', href: 'https://pulso.fabiotec.pt', target: '_blank', rel: 'noopener' }, 'Subscrever')),
        h('table', { class: 'desfocada', 'aria-hidden': 'true' }, h('tbody', {}, ['00 cortes', '0 cortes', 'nenhum', 'nenhum'].map((t, i) =>
          h('tr', { class: i === 2 ? 'recomendada' : '' }, h('td', {}, '0,00 kVA'), h('td', { class: 'r' }, t))))))), painel;
    }

    // O primeiro registo das médias: o mês mais antigo vem do armazenamento, e o dia procura-se nele.
    async function primeiroRegisto() {
      const { v: x } = await P.api.estados([7015, 7017]);
      const iso = (M.tri && x[7017]) || x[7015]; if (!iso) return null;
      const familia = M.tri ? 'tri_extremos' : 'mono_extremos', inicio = Math.floor(Date.parse(iso) / 1000), r = (await R.lerBloco(familia, inicio, 32 * 288)).find(r => !r.vazio);
      return r ? r.utc : inicio;
    }

    async function correr(meses, aoAndar) {
      const agora = Math.floor(P.agoraUtc() / 300) * 300, primeiro = await primeiroRegisto();
      if (!primeiro) throw new Error('Ainda não há registos da potência.');
      const hoje = P.hora.partes(agora), de = meses ? P.hora.meiaNoite(hoje.ano, hoje.mes - meses, hoje.dia) : primeiro;
      const { modelo } = await P.tarifarios.carregar();
      // As potências da lei vêm da tabela do Mostrador, a mesma dos tarifários.
      const escaloes = [...new Set([...P.dinheiro.potenciasDaLei(modelo).map(e => Math.round(e * 1000)), contratada])].filter(Boolean).sort((a, b) => a - b);
      const horas = new Map(), dia = utc => { const hk = Math.floor(utc / 3600); if (!horas.has(hk)) { const p = P.hora.partes(utc); horas.set(hk, `${p.ano}-${p.mes}-${p.dia}`); } return horas.get(hk); };
      const sim = P.disjuntor.criar({ icp: await P.placa(), tri: M.tri, contratada, escaloes, q: constanteQ, k10, spmf,
        soASoma: M.icp.soASoma, somaAte: M.icp.somaAte, exportacao: M.icp.exportacao, dia });
      // Aos blocos de 10 dias, que se deitam fora: um ano em memória era demais para um telemóvel.
      const BLOCO = 10 * 86400, inicio = Math.max(de, Math.floor(primeiro / 300) * 300);
      for (let t = inicio; t < agora; t += BLOCO) {
        const ate = Math.min(agora, t + BLOCO);
        const ext = await R.lerBloco(M.tri ? 'tri_extremos' : 'mono_extremos', t, (ate - t) / 300);
        const min = await R.lerBloco(M.tri ? 'tri_eletrico' : 'mono_eletrico', t, (ate - t) / 60);
        sim.somar(min, ext); aoAndar((ate - inicio) / (agora - inicio));
      }
      const r = sim.resultado();
      return { ...r, de, ate: agora, conhecido: r.minutosConhecidos * 60 / (agora - de) };
    }

    function mostrar(r) {
      const kva = x => P.num(x / 1000, 2, 2) + ' kVA', rec = r.recomendada, iRec = r.linhas.findIndex(l => l.va === rec), iSua = r.linhas.findIndex(l => l.va === contratada);
      // Duas potências abaixo da mais baixa das duas que interessam, e uma acima da mais alta.
      const pontas = [iRec, iSua].filter(i => i >= 0), a = pontas.length ? Math.max(0, Math.min(...pontas) - 2) : 0, b = iRec < 0 ? r.linhas.length : Math.max(...pontas) + 2;
      const celula = (n, d) => h('td', { class: 'r' }, n ? [h('span', { class: 'loss' }, n === 1 ? '1 corte' : `${P.num(n)} cortes`), h('small', {}, d === 1 ? 'em 1 dia' : `em ${d} dias`)] : 'nenhum');
      // O ano só no fim, quando as duas datas são do mesmo.
      const data = (u, ano = true) => P.horaLegal(u * 1000, { day: 'numeric', month: 'long', ...(ano ? { year: 'numeric' } : {}) });
      const conclusao = rec == null ? 'Qualquer das potências teria tido cortes.' : rec < contratada ? `Com ${kva(rec)} não teria tido nenhum corte.`
        : rec === contratada ? `A sua potência, ${kva(rec)}, é a mais baixa que não teria tido cortes.` : `Para não ter cortes, precisava de ${kva(rec)}.`;
      // O que obriga a esta potência: o que corta na que está logo abaixo dela. Num trifásico, o total ou as
      // fases; com o controlo da exportação ligado, o consumo ou a injeção.
      const limita = [];
      const abaixo = iRec > 0 ? r.linhas[iRec - 1] : rec == null ? r.linhas[r.linhas.length - 1] : null;
      if (abaixo && M.tri && rec != null) {
        const f = FASES.filter(i => abaixo.cortes[i]).sort((i, j) => abaixo.cortes[j] - abaixo.cortes[i]), quais = f.length > 1 ? `são as fases ${f.slice(0, -1).join(', ')} e ${f[f.length - 1]}` : `é a fase ${f[0]}`;
        limita.push(h('p', { class: 'texto' }, !f.length ? 'Quem limita é o total, e não uma das fases.' : abaixo.cortes[0] ? `Quem limita ${quais}, e também o total. ` : `Quem limita ${quais}, e não o total. `,
          f.length && abaixo.porFase ? `Com ${kva(abaixo.va)}, cada fase pode usar até ${kva(abaixo.porFase)}.` : null));
        if (f.length && f.length < 3 && !abaixo.cortes[0]) limita.push(h('p', { class: 'texto' }, 'Passar aparelhos para outra fase pode evitar uma potência mais alta.'));
      }
      if (abaixo && M.icp.exportacao && abaixo.porSentido[1]) limita.push(h('p', { class: 'texto' }, abaixo.porSentido[0]
        ? 'Quem limita é o consumo, e também a injeção.'
        : 'Quem limita é a injeção, e não o consumo: limitar a potência do inversor evita uma potência contratada mais alta.'));
      // O ⓘ só com a regra tal como vem de fábrica: com outra, o texto não era verdade.
      const vistas = r.linhas.slice(a, b), soSoma = M.tri && M.icp.soASoma && M.icp.somaAte === 6900 && vistas.some(l => !l.fases);
      const info = soSoma ? P.botaoInfo('Até uma potência contratada não superior a 6,9 kVA, o contador controla apenas a soma das três fases, ignorando o valor de cada fase.', { abaixo: true }) : null;
      return [h('div', { class: 'tbl' }, h('table', {},
        h('thead', {}, h('tr', {}, h('th', {}, 'Potência ', info), h('th', { class: 'r' }, 'Total'), FASES.map(f => h('th', { class: 'r' }, 'Fase ' + f)))),
        h('tbody', {}, vistas.map(l => h('tr', { class: l.va === rec ? 'recomendada' : '' },
          h('td', {}, kva(l.va), l.va === rec ? h('small', {}, l.va === contratada ? 'recomendada, a sua' : 'recomendada') : l.va === contratada ? h('small', {}, 'a sua') : null),
          l.cortes.map((n, s) => s && !l.fases ? h('td', { class: 'r' }, '—') : celula(n, l.dias[s]))))))),
        h('b', {}, conclusao), limita,
        // A recomendada passa à comparação por um botão: os Custos abrem com a contratada e a recomendada marcadas.
        rec != null && rec !== contratada ? h('div', { class: 'row' }, h('button', { type: 'button', class: 'btn', onclick: () => {
          P.guardar('custos', { ...P.ler('custos', {}), potencias: [contratada / 1000, rec / 1000].sort((x, y) => x - y) }); location.hash = 'custos'; } }, `Comparar ofertas com ${kva(rec)}`)) : null,
        h('p', { class: 'note' }, `Valor simulado com os dados de ${data(r.de, P.hora.partes(r.de).ano !== P.hora.partes(r.ate).ano)} a ${data(r.ate)} (${P.num(Math.min(100, Math.round(r.conhecido * 100)))} % conhecidos), que pode diferir da realidade.`,
          // Com exportação e o controlo dela desligado, a injeção ficou de fora: diz-se.
          M.exporta && !M.icp.exportacao ? [h('br'), `A potência injetada não foi considerada porque a configuração «${(P.descricao(15008) || {}).rotulo || 'controlo da exportação'}» está desligada: o contador não monitoriza a injeção.`] : null,
          h('br'), 'A alteração da potência contratada depende sempre das condições técnicas da sua ligação.')];
    }
  }
});
