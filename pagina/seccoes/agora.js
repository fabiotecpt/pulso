// O Agora: os valores do momento, a secção que abre por defeito, sem título. Lê os estados de 2 em 2 s.
// Em cima, lado a lado, a potência ativa (o fluxo entre a rede e a casa) e a potência aparente (um
// cartão); por baixo, os cartões do dinheiro, do dia de hoje, da rede e da casa. Todos os cartões
// têm o mesmo formato: o nome à esquerda, o valor à direita e, num trifásico, as fases por baixo
// dele, pela ordem e sem L1, L2 ou L3.
'use strict';
Pulso.seccao({
  id: 'agora', rotulo: 'Agora', icone: 'agora',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo;
    // O mundo fixa-se ao abrir: o desenho e os cartões fazem-se para ele, e um mundo que mude (só no
    // simulador do PC) reabre a secção.
    const TRI = M.tri, EXP = M.exporta;
    const fase = n => [n + 1, n + 2, n + 3];
    const N = {
      ativa: 1001, fases: [1002, 1003, 1004], aparente: 1005, aparenteF: [1006, 1007, 1008],
      maxHoje: 15210, maxHojeF: [15250, 15290, 15330],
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
    const SVG = 'http://www.w3.org/2000/svg', VEL = 30, PASSO = 1.4, Y = 88, yA = Y - 38, RX = 300, RY = Y - 33, J = 140;
    const fluxo = document.createElementNS(SVG, 'svg');
    fluxo.setAttribute('viewBox', '0 0 364 128'); fluxo.setAttribute('class', 'fluxo'); fluxo.setAttribute('role', 'img');
    fluxo.setAttribute('aria-label', 'O sentido da energia entre a rede e a casa');
    // Os fios: o caminho vai sempre no sentido do consumo; o texto fica por cima dele.
    const fios = [];
    const desenho = `<g class="desenho">
      <path d="M46 38 L26 124 M46 38 L66 124 M16 50 L76 50 M22 66 L70 66 M35 84 L57 84 M32 66 L57 84 M60 66 L35 84 M35 84 L63 124 M57 84 L29 124"/>
      <path d="M16 50 V56 M76 50 V56 M22 66 V72 M70 66 V72"/>
      <path d="M282 ${Y - 16} L318 ${Y - 50} L354 ${Y - 16} Z"/><path d="M289 ${Y - 16} V${Y + 36} H347 V${Y - 16}"/>
      <path d="M311 ${Y + 36} V${Y + 14} H325 V${Y + 36}"/>
      <rect x="295" y="${Y - 6}" width="12" height="12" rx="1.5"/><rect x="329" y="${Y - 6}" width="12" height="12" rx="1.5"/></g>`;
    if (TRI) {
      const ys = [Y - 42, Y - 14, Y + 14];
      fios.push({ d: `M77 ${yA} L${J} ${yA}`, tx: 108, ty: yA - 7, fase: null });
      ys.forEach((y, i) => fios.push({ d: `M${J} ${yA} C152 ${yA} 150 ${y} 164 ${y} L256 ${y} C272 ${y} 274 ${RY} ${RX} ${RY}`, tx: 210, ty: y - 6, fase: i }));
    } else fios.push({ d: `M77 ${yA} C180 ${yA + 14} 250 ${yA + 14} ${RX} ${RY}`, tx: 188, ty: yA + 2, fase: null });
    fluxo.innerHTML = desenho + fios.map((f, k) => `<path id="fio${k}" d="${f.d}" fill="none" stroke-width="2.2" stroke-linecap="round" opacity=".85"/>`).join('')
      + fios.map((f, k) => `<g id="bolas${k}"></g>`).join('') + fios.map((f, k) => `<text id="valor${k}" x="${f.tx}" y="${f.ty}"></text>`).join('')
      + (EXP ? `<g class="sol" transform="translate(346,${Y - 56})" opacity=".35" style="stroke:var(--faint)" stroke-width="1.8" stroke-linecap="round"><circle r="6" fill="none"/>`
        + Array.from({ length: 8 }, (_, i) => { const a = i * Math.PI / 4; return `<line x1="${(Math.cos(a) * 9).toFixed(1)}" y1="${(Math.sin(a) * 9).toFixed(1)}" x2="${(Math.cos(a) * 13).toFixed(1)}" y2="${(Math.sin(a) * 13).toFixed(1)}"/>`; }).join('') + '</g>' : '');
    const estadoDoFio = fios.map(() => '');
    function desenharFio(k, w) {
      const f = fios[k], injeta = w < 0, cor = injeta ? 'var(--sun)' : f.fase == null ? 'var(--accent)' : `var(--l${f.fase + 1})`;
      const p = fluxo.querySelector('#fio' + k), txt = fluxo.querySelector('#valor' + k);
      p.style.stroke = cor; txt.style.fill = cor;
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
    const uva = w => w != null && Math.abs(w) >= 10000 ? 'kVA' : 'VA';
    const eurHora = mil => mil == null ? '—' : mil === 0 ? '0,00' : mil < 10 ? '< 0,01' : P.num(mil / 1000, 2, 2);
    const eur = c => c == null ? '—' : P.num(c / 100, 2, 2);
    const kwh = wh => wh == null ? '—' : P.kwh(wh);

    const elAparente = h('div', { class: 'cartao' }), elDinheiro = h('div', { class: 'cartao' }), elHoje = h('div', { class: 'cartao' });
    const elRede = h('div', { class: 'cartao' }), elCasa = h('div', { class: 'cartao' });
    P.add(v, h('div', { class: 'agora' },
      h('div', { class: 'cartao' }, topo('Potência ativa', 'energia', P.avisosDoSimulador(), vivo), h('div', { class: 'meio' }, fluxo)),
      elAparente),
      h('div', { class: 'cartoes' }, elDinheiro, elHoje, elRede, elCasa));
    const marca = h('div', { class: 'pe' }, P.marcaDaSubscricao());

    // O período em vigor e a hora a que muda, pela tabela da ERSE (só num bi ou tri-horário).
    const temPeriodos = PERIODOS_DE_HOJE.length > 0;
    let mudanca = null, quartoDaMudanca = null;
    async function proximaMudanca() {
      const q0 = Math.floor(P.agoraUtc() / 900);
      if (!temPeriodos || q0 === quartoDaMudanca) return mudanca;
      quartoDaMudanca = q0;
      const cls = await P.registos.classificador(M.opcao, M.ciclo), per = P.registos.PERIODOS[M.opcao];
      const agora = cls(q0); let i = 1;
      while (i < 96 && cls(q0 + i) === agora) i++;
      const nome = l => (per.find(p => p[0] === l) || [l, l])[1];
      mudanca = { agora: nome(agora), proximo: i < 96 ? nome(cls(q0 + i)) : null, hora: P.horaLegal((q0 + i) * 900 * 1000, { hour: '2-digit', minute: '2-digit' }) };
      return mudanca;
    }

    function desenharCartoes(x, mud) {
      const injeta = (x[N.ativa] || 0) < 0 && EXP;
      const kva = (M.kva || 0) * 1000, kvaF = kva / 3;
      const lista = ns => ns.map(n => x[n]);
      const maxF = lista(N.maxHojeF), apF = lista(N.aparenteF);
      P.troca(elAparente, topo('Potência aparente', 'potencia'),
        linha({ rot: 'Agora', val: va(x[N.aparente]), uni: uva(x[N.aparente]), fases: apF.map(va), ir: 'potencia',
          alto: x[N.aparente] > kva, altoF: apF.map(w => w > kvaF) }),
        linha({ rot: 'Máxima de hoje', val: va(x[N.maxHoje]), uni: uva(x[N.maxHoje]), fases: maxF.map(va), ir: 'potencia',
          alto: x[N.maxHoje] > kva, altoF: maxF.map(w => w > kvaF) }),
        linha({ rot: 'Contratada', val: P.num(M.kva, 2, 2), uni: 'kVA', fases: [P.num(M.kva / 3, 2, 2) + ' por fase'] }));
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
      P.troca(elRede, topo('Rede', 'tensao'),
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
        const { v: x } = await P.api.estados(todos);
        falhas = 0; vivo.firstChild.classList.remove('parado'); vivo.lastChild.textContent = 'Ao vivo';
        const w = x[N.ativa] ?? 0;
        desenharFio(0, x[N.ativa]);
        if (TRI) N.fases.forEach((n, i) => desenharFio(i + 1, x[n]));
        const sol = fluxo.querySelector('.sol');
        if (sol) { sol.classList.toggle('aceso', w < 0); sol.setAttribute('opacity', w < 0 ? '1' : '.35');
          sol.style.stroke = w < 0 ? 'var(--sun)' : 'var(--faint)'; sol.querySelector('circle').style.fill = w < 0 ? 'var(--sun-soft)' : 'none'; }
        desenharCartoes(x, await proximaMudanca().catch(() => null));
      } catch (e) {
        console.error(e);
        if (++falhas >= 2) { vivo.firstChild.classList.add('parado'); vivo.lastChild.textContent = 'Sem resposta'; }
      }
    }
    await ler();
    P.cada(2000, ler);
  }
});
