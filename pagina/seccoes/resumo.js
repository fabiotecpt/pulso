// O Resumo: os valores do momento, a secção que abre por defeito. Lê os estados de 2 em 2 s.
// Em cima, lado a lado, a potência ativa (o fluxo entre a rede e a casa) e a potência aparente (um
// cartão); por baixo, os cartões do dinheiro, do dia de hoje, da rede e da casa. Todos os cartões
// têm o mesmo formato: o nome à esquerda, o valor à direita e, num trifásico, as fases por baixo
// dele, pela ordem e sem L1, L2 ou L3.
'use strict';
Pulso.seccao({
  id: 'resumo', rotulo: 'Resumo', icone: 'agora',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo;
    // O mundo fixa-se ao abrir: o desenho e os cartões fazem-se para ele, e um mundo que mude (só no
    // simulador do PC) reabre a secção.
    const TRI = M.tri, EXP = M.exporta;
    const fase = n => [n + 1, n + 2, n + 3];
    const N = {
      ativa: 1001, fases: [1002, 1003, 1004], aparente: 1005, aparenteF: [1006, 1007, 1008],
      sentidos: [177, 178], icp: 15008, maxHoje: 15210, maxHojeF: [15250, 15290, 15330],
      // o consumo fantasma: a ativa mínima da última janela que fechou, e as horas da janela (incluídas)
      fantasma: 15071, fantasmaF: [15073, 15075, 15077], janelaInicio: 15002, janelaFim: 15003,
      v: [108, 110, 112], i: [109, 111, 113], freq: 127, fp: 123, fpF: fase(123),
      periodo: 10005, consumoHora: 21020, excedenteHora: 21024,
      faturaTotal: 21102, estimativaTotal: 21202, poupaConsumo: 21203, poupaCombinado: 21205,
      temp: 20022, hum: 20024, orvalho: 20025
    };
    // A energia de hoje: o total e, num bi ou tri-horário, cada período no ciclo do contador. A fase f
    // de cada grandeza é o número + 100 × f (a fórmula do vocabulario.h).
    const base = M.ciclo === 'semanal' ? 11210 : 11200;
    const porFase = n => [n + 100, n + 200, n + 300];
    const PERIODOS_DE_HOJE = M.opcao === 'tri_horario' ? [['Vazio', base + 1], ['Cheia', base + 3], ['Ponta', base + 2]]
      : M.opcao === 'bi_horario' ? [['Vazio', base + 1], ['Fora de vazio', base + 9]] : [];
    const HOJE = { consumo: 11200, excedente: 11220 };
    const energia = [HOJE.consumo, HOJE.excedente, ...PERIODOS_DE_HOJE.map(p => p[1])];
    const todos = [...Object.values(N).flat(), ...energia, ...(TRI ? energia.flatMap(porFase) : [])];
    await P.api.descrever(todos);
    const t = (n, x) => P.textoDe(n, x, { unidade: false });
    const semMovimento = matchMedia('(prefers-reduced-motion: reduce)').matches;

    // ── o fluxo: o poste à esquerda, a casa à direita, os fios do braço do poste ao telhado ──
    // As bolas correm todas à mesma velocidade; no trifásico passam juntas pelas duas uniões, de
    // PASSO em PASSO segundos: cada fio leva um número inteiro de passos (a velocidade acerta-se uns
    // poucos por cento para isso). O sentido diz quem dá a quem: para a casa consome, para o poste injeta.
    // As três fases têm a mesma cor (a ordem dos fios diz qual é qual, como nos cartões): só o sentido muda a cor.
    // O fio acaba em cima da água esquerda do telhado, de (274, 84) a (318, 60): nem para dentro nem para fora.
    const TELHADO = x => 84 - 24 * (x - 274) / 44;
    const SVG = 'http://www.w3.org/2000/svg', VEL = 20, PASSO = 3, A = [68, 48], RX = 300, RY = +TELHADO(RX).toFixed(2), J = 124;
    const fluxo = document.createElementNS(SVG, 'svg');
    fluxo.setAttribute('viewBox', '0 0 370 134'); fluxo.setAttribute('class', 'fluxo'); fluxo.setAttribute('role', 'img');
    fluxo.setAttribute('aria-label', 'O sentido da energia entre a rede e a casa');
    // Os fios: o caminho vai sempre no sentido do consumo; o texto fica por cima dele.
    const fios = [];
    const desenho = `<g class="desenho" style="stroke-linecap:square">
      <path d="M46 34 L32 126 M46 34 L60 126"/><path d="M24 48 H68 M28 64 H64"/><path d="M38 80 H54 M35 100 H57"/>
      <path d="M24 48 V53 M68 48 V53 M28 64 V69 M64 64 V69"/></g>
      <g class="desenho"><path d="M274 84 L318 60 L362 84"/><path d="M282 80 V126 H354 V80"/>
      <rect x="292" y="94" width="20" height="14" rx="1"/><path d="M328 126 V100 H342 V126"/></g>`;
    if (TRI) {
      // Os três ramos saem da união a fazer curva, afastados, para o do meio não parecer a continuação do tronco.
      const ys = [30, 62, 94];
      fios.push({ d: `M${A[0]} ${A[1]} L${J} ${A[1]}`, tx: 96, ty: A[1] - 7 });
      ys.forEach(y => fios.push({ d: `M${J} ${A[1]} C140 ${A[1]} 138 ${y} 158 ${y} L240 ${y} C262 ${y} 270 ${RY} ${RX} ${RY}`, tx: 199, ty: y - 6 }));
    } else fios.push({ d: `M${A[0]} ${A[1]} C150 ${A[1] + 16} 240 ${RY + 8} ${RX} ${RY}`, tx: 180, ty: 56 });
    fluxo.innerHTML = desenho + fios.map((f, k) => `<path id="fio${k}" d="${f.d}" fill="none" stroke-width="2.2" stroke-linecap="butt"/>`).join('')
      + fios.map((f, k) => `<g id="bolas${k}"></g>`).join('') + fios.map((f, k) => `<text id="valor${k}" x="${f.tx}" y="${f.ty}"></text>`).join('')
      + (EXP ? `<g class="sol" transform="translate(352,44)" opacity=".35" style="stroke:var(--faint)" stroke-width="1.5" stroke-linecap="round"><circle r="5.5" fill="none"/>`
        + Array.from({ length: 8 }, (_, i) => { const a = i * Math.PI / 4; return `<line x1="${(Math.cos(a) * 9).toFixed(1)}" y1="${(Math.sin(a) * 9).toFixed(1)}" x2="${(Math.cos(a) * 13).toFixed(1)}" y2="${(Math.sin(a) * 13).toFixed(1)}"/>`; }).join('') + '</g>' : '');
    const estadoDoFio = fios.map(() => '');
    function desenharFio(k, w) {
      // A 0 W (ou sem valor) o fio fica desenhado, esbatido e sem bolas: uma fase nunca desaparece.
      const f = fios[k], injeta = w < 0, parado = !w, cor = parado ? 'var(--faint)' : injeta ? 'var(--injeta)' : 'var(--accent)';
      const p = fluxo.querySelector('#fio' + k), txt = fluxo.querySelector('#valor' + k);
      p.style.stroke = cor; p.style.opacity = parado ? '.45' : '.9'; txt.style.fill = cor;
      txt.textContent = w == null ? '—' : P.potencia(w);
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

    // ── os cartões, todos no mesmo formato ──
    const vivo = h('span', { class: 'vivo' }, h('span', { class: 'ponto-vivo' }), 'Ao vivo');
    const topo = (titulo, icone, ...direita) => h('div', { class: 'topo' }, h('span', { class: 'ico' }, P.svg(icone, 18)), titulo,
      direita.length ? h('span', { class: 'direita' }, direita) : null);
    const cartao = (titulo, icone, ...corpo) => h('div', { class: 'cartao' }, topo(titulo, icone), corpo);
    // Uma linha: o nome, o valor com a unidade e, num trifásico, as fases por baixo. Um valor acima
    // do limite fica a vermelho; com destino, a linha leva à sua secção.
    const linha = ({ rot, val, uni, fases, ir, alto, altoF }) => h('div', ir ? { class: 'linha click', role: 'link', tabindex: '0',
      onclick: () => { location.hash = ir; }, onkeydown: e => { if (e.key === 'Enter') location.hash = ir; } } : { class: 'linha' },
      h('small', {}, rot),
      h('div', { class: 'v' }, h('b', { class: alto ? 'alto' : '' }, val, uni ? h('em', {}, uni) : null),
        TRI && fases ? h('div', { class: 'f' }, fases.map((x, i) => [i ? ' · ' : '', h('span', { class: altoF && altoF[i] ? 'alto' : '' }, x)])) : null));
    const va = w => w == null ? '—' : P.potencia(w).replace(/ k?W$/, '');
    const eurHora = mil => mil == null ? '—' : mil === 0 ? '0,00' : mil < 10 ? '< 0,01' : P.num(mil / 1000, 2, 2);
    const eur = c => c == null ? '—' : P.num(c / 100, 2, 2);
    const kwh = wh => wh == null ? '—' : P.kwh(wh);

    const elAparente = h('div', { class: 'cartao' }), elDinheiro = h('div', { class: 'cartao' }), elHoje = h('div', { class: 'cartao' });
    const elRede = h('div', { class: 'cartao' }), elCasa = h('div', { class: 'cartao' }), elFantasma = h('div');
    // Todos os cartões em duas colunas, e cada um encosta ao de cima, sem vazios: à esquerda a potência
    // ativa, o Dinheiro e a Rede; à direita a aparente, o Hoje e a Casa. No telemóvel, uma coluna só,
    // pela ordem (o style order).
    const DESFASADAS = 'O contador não dá todas as grandezas no mesmo instante: lê-as uma a seguir à outra. Por isso, por momentos, os valores podem não bater certo entre si, sobretudo quando se liga ou desliga um aparelho.';
    const infoAtiva = P.botaoInfo(DESFASADAS, { abaixo: true }), infoAparente = EXP ? P.botaoInfo(P.textoDoQueConta(), { abaixo: true }) : null, infoRede = P.botaoInfo(DESFASADAS, { abaixo: true });
    const elAtiva = h('div', { class: 'cartao' }, topo(['Potência ativa', infoAtiva], 'energia', vivo), h('div', { class: 'meio' }, fluxo), elFantasma);
    P.add(v, P.cabeca('Resumo', 'Visão geral da sua ligação'));
    P.add(v, h('div', { class: 'cartoes' },
      h('div', { class: 'coluna' }, elAtiva, elDinheiro, elRede), h('div', { class: 'coluna' }, elAparente, elHoje, elCasa)));
    [elAtiva, elAparente, elDinheiro, elHoje, elRede, elCasa].forEach((el, i) => { el.style.order = i; });
    const marca = h('div', { class: 'pe' }, P.marcaDaSubscricao());
    // As explicações criam-se uma vez: refeitas a cada leitura, o balão fechava-se sozinho.
    // O consumo fantasma: o texto do ⓘ diz as horas da janela, lidas dos parâmetros.
    const infoFantasma = P.botaoInfo('', { fundo: true });
    function explicarFantasma(ini, fim) {
      if (ini != null && fim != null) infoFantasma.querySelector('.balao').textContent = P.textoDoFantasma(ini, fim);
    }

    // O período em vigor é o do Mostrador (`periodoTarifario`, 10005); a hora a que muda calcula-se aqui,
    // pela tabela da ERSE na hora legal da região (a conta provisória da energia). Se a conta não der o
    // mesmo período que o Mostrador no quarto de agora, a hora da mudança não se mostra: nunca uma hora errada.
    const temPeriodos = PERIODOS_DE_HOJE.length > 0;
    const LETRA = { vazio: 'V', cheia: 'C', ponta: 'P', fora_de_vazio: 'F' };
    let mudanca = null, quartoDaMudanca = null;
    async function proximaMudanca(periodo) {
      if (!temPeriodos || periodo == null) return null;
      const q0 = Math.floor(P.agoraUtc() / 900), chave = q0 + '|' + periodo;
      if (chave === quartoDaMudanca) return mudanca;
      quartoDaMudanca = chave;
      const cls = await P.registos.classificador(M.opcao, M.ciclo), per = P.registos.PERIODOS[M.opcao];
      const agora = cls(q0); let i = 1;
      while (i < 96 && cls(q0 + i) === agora) i++;
      const nome = l => (per.find(p => p[0] === l) || [l, l])[1];
      const bate = LETRA[periodo] === agora;
      const NOMES = { vazio: 'Vazio', cheia: 'Cheia', ponta: 'Ponta', fora_de_vazio: 'Fora de vazio' };
      mudanca = { agora: NOMES[periodo] || P.textoDe(N.periodo, periodo), proximo: bate && i < 96 ? nome(cls(q0 + i)) : null,
        hora: P.horaLegal((q0 + i) * 900 * 1000, { hour: '2-digit', minute: '2-digit' }) };
      if (!bate) console.warn('O período da página não bate com o do Mostrador:', agora, periodo);
      return mudanca;
    }

    // A bolinha diz a idade da leitura sem mostrar números: pisca quando chega uma leitura nova do
    // contador (muda o nascimento da potenciaAtiva, 1001), fica cinzenta quando a leitura tem mais de
    // IDADE_MAXIMA_S, e vermelha quando o Mostrador não responde.
    const IDADE_MAXIMA_S = 30;
    let ultimoNascimento = null;
    function estadoDaBolinha(nascimento) {
      const ponto = vivo.firstChild, idade = nascimento ? P.agoraUtc() - Date.parse(nascimento) / 1000 : Infinity;
      ponto.classList.remove('parado');
      ponto.classList.toggle('velho', idade > IDADE_MAXIMA_S);
      vivo.lastChild.textContent = idade > IDADE_MAXIMA_S ? 'Sem leituras novas' : 'Ao vivo';
      if (nascimento && nascimento !== ultimoNascimento) {
        ultimoNascimento = nascimento;
        ponto.classList.remove('pisca'); void ponto.offsetWidth; ponto.classList.add('pisca');
      }
    }

    function desenharCartoes(x, mud, sentidosDoMax) {
      const injeta = (x[N.ativa] || 0) < 0 && EXP;
      const kva = (M.kva || 0) * 1000, kvaF = P.limitePorFase();
      const lista = ns => ns.map(n => x[n]);
      const maxF = lista(N.maxHojeF), apF = lista(N.aparenteF);
      const agora = P.aparenteAgora(x, 0), passa = (f, limite) => limite > 0 && P.aparenteAgora(x, f).conta > limite;
      // O sentido vai no rótulo, e numa fase só quando é o outro.
      const sentidoDe = a => a.va ? (a.injeta ? 'a injetar' : 'a consumir') : null, sentido = s => EXP && s ? ', ' + s : '';
      const daFase = (w, s, total) => P.aparente(w) + (EXP && s && s !== total ? ' ' + s : '');
      explicarFantasma(x[N.janelaInicio], x[N.janelaFim]);
      P.troca(elFantasma, linha({ rot: ['Consumo fantasma', infoFantasma], val: va(x[N.fantasma]), uni: x[N.fantasma] != null && Math.abs(x[N.fantasma]) >= 10000 ? 'kW' : 'W',
        fases: lista(N.fantasmaF).map(va) }));
      P.troca(elAparente, h('div', { class: 'topo' }, h('span', { class: 'ico' }, P.svg('potencia', 18)), 'Potência aparente', infoAparente),
        linha({ rot: 'Agora' + sentido(sentidoDe(agora)), val: P.aparente(agora.va), uni: P.uniAparente(), fases: apF.map((w, i) => daFase(w, sentidoDe(P.aparenteAgora(x, i + 1)), sentidoDe(agora))), ir: 'potencia',
          alto: passa(0, kva), altoF: apF.map((_, i) => passa(i + 1, kvaF)) }),
        linha({ rot: 'Máxima de hoje' + sentido(sentidosDoMax[0]), val: P.aparente(x[N.maxHoje]), uni: P.uniAparente(), fases: maxF.map((w, i) => daFase(w, sentidosDoMax[i + 1], sentidosDoMax[0])), ir: 'potencia',
          alto: kva > 0 && x[N.maxHoje] > kva, altoF: maxF.map(w => kvaF > 0 && w > kvaF) }),
        linha({ rot: 'Contratada', val: M.kva == null ? '—' : P.aparente(kva), uni: P.uniAparente(), fases: kvaF ? [P.aparente(kvaF) + ' por fase'] : null }));
      // A melhor alternativa que o Mostrador conhece (os tarifários que o cliente escreveu): a combinação, com exportação; de resto, o consumo.
      const melhor = EXP && x[N.poupaCombinado] != null ? x[N.poupaCombinado] : x[N.poupaConsumo];
      P.troca(elDinheiro, topo('Dinheiro', 'custos'),
        injeta ? linha({ rot: 'Rende agora', val: eurHora(x[N.excedenteHora]), uni: '€/h', ir: 'custos' })
          : linha({ rot: 'Custa agora', val: eurHora(x[N.consumoHora]), uni: '€/h', ir: 'custos' }),
        linha({ rot: x[N.faturaTotal] < 0 ? 'Mês até hoje, a receber' : 'Mês até hoje', val: eur(x[N.faturaTotal]), uni: '€', ir: 'custos' }),
        linha({ rot: x[N.estimativaTotal] < 0 ? 'Estimativa do mês, a receber' : 'Estimativa do mês', val: eur(x[N.estimativaTotal]), uni: '€', ir: 'custos' }),
        x[N.estimativaTotal] == null ? null : melhor != null
          ? h('div', { class: 'oferta', role: 'link', tabindex: '0', onclick: () => { location.hash = 'custos'; } }, `Poupava ${eur(melhor)} € este mês com outro tarifário`)
          : h('div', { class: 'oferta' }, 'Está no tarifário mais barato!'),
        marca);
      const e = (rot, n) => linha({ rot, val: kwh(x[n]), uni: 'kWh', fases: porFase(n).map(k => kwh(x[k])), ir: 'energia' });
      P.troca(elHoje, topo('Hoje', 'energia'),
        mud ? h('div', { class: 'linha' }, h('small', {}, 'Período'), h('div', { class: 'v' }, h('b', {}, mud.agora),
          mud.proximo ? h('div', { class: 'f' }, `passa a ${mud.proximo} às ${mud.hora}`) : null)) : null,
        e('Consumidos', HOJE.consumo),
        PERIODOS_DE_HOJE.map(([rot, n]) => e(rot, n)),
        EXP ? e('Injetados', HOJE.excedente) : null);
      const juntas = ns => TRI ? ns.map(n => t(n, x[n])).join(' · ') : t(ns[0], x[ns[0]]);
      P.troca(elRede, h('div', { class: 'topo' }, h('span', { class: 'ico' }, P.svg('tensao', 18)), 'Rede', infoRede),
        linha({ rot: 'Tensão', val: juntas(N.v), uni: 'V', ir: 'tensao' }),
        linha({ rot: 'Corrente', val: juntas(N.i), uni: 'A', ir: 'potencia' }),
        linha({ rot: 'Frequência', val: t(N.freq, x[N.freq]), uni: 'Hz' }),
        linha({ rot: 'Fator de potência', val: t(N.fp, x[N.fp]), fases: N.fpF.map(n => t(n, x[n])) }));
      P.troca(elCasa, topo('Casa', 'ambiente'),
        linha({ rot: 'Temperatura', val: t(N.temp, x[N.temp]), uni: '°C', ir: 'ambiente' }),
        linha({ rot: 'Humidade', val: t(N.hum, x[N.hum]), uni: '%', ir: 'ambiente' }),
        linha({ rot: 'Ponto de orvalho', val: t(N.orvalho, x[N.orvalho]), uni: '°C', ir: 'ambiente' }));
    }

    let falhas = 0;
    async function ler() {
      try {
        const { v: x, nascimentos } = await P.api.estados(todos);
        falhas = 0; estadoDaBolinha(nascimentos[N.ativa]);
        const w = x[N.ativa] ?? 0;
        desenharFio(0, x[N.ativa]);
        if (TRI) N.fases.forEach((n, i) => desenharFio(i + 1, x[n]));
        const sol = fluxo.querySelector('.sol');
        if (sol) { sol.classList.toggle('aceso', w < 0); sol.setAttribute('opacity', w < 0 ? '1' : '.35');
          sol.style.stroke = w < 0 ? 'var(--injeta)' : 'var(--faint)'; sol.querySelector('circle').style.fill = w < 0 ? 'var(--injeta-miolo)' : 'none'; }
        const sentidosDoMax = await Promise.all([N.maxHoje, ...(TRI ? N.maxHojeF : [])].map((n, f) => EXP && x[n] ? P.registos.sentidoDoMaximo(nascimentos[n], f) : null));
        desenharCartoes(x, await proximaMudanca(x[N.periodo]).catch(() => null), sentidosDoMax);
      } catch (e) {
        console.error(e);
        if (++falhas >= 2) { vivo.firstChild.classList.remove('velho'); vivo.firstChild.classList.add('parado'); vivo.lastChild.textContent = 'Sem resposta'; }
      }
    }
    await ler();
    P.cada(2000, ler);
  }
});
