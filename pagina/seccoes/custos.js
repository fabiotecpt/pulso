// Os custos: a comparação dos tarifários numa tabela só, com a escolha entre as Combinações, a
// energia consumida e a injetada (documentação do dinheiro, 21). Vem do protótipo dos custos; as
// contas são as da placa, em WebAssembly (nucleo/dinheiro.js).
// A estimativa e o mês até hoje usam as grandezas do Mostrador; o último ano e um período à
// escolha fazem-se no browser, pelos registos de energia (provisório: o núcleo). Com a subscrição, uma linha
// com as potências da lei escolhe as que entram (vem marcada a contratada): os tarifários, locais e remotos,
// dessas potências. Cada tarifário é de uma energia só, e qualquer consumo combina com qualquer excedente; um
// condicionado entra como os outros, com a condição à vista. O ganho mínimo de uma alternativa é o da placa.
'use strict';
Pulso.seccao({
  id: 'custos', rotulo: 'Custos', icone: 'custos',
  async abrir(view) {
    const Pu = Pulso, M = Pu.mundo, D = Pu.dinheiro, T = Pu.tarifarios, h = Pu.h, add = Pu.add;
    const { ROT, contasDoConsumo, contasDoExcedente } = D;
    const { kva: fmtKva, eur, eurC, pr, qtd, pct, data: dataPt } = T.fmt;
    const V = Object.assign({ periodo: 'estimativa', vista: 'comb', aberta: null, de: null, ate: null, potencias: null }, Pu.ler('custos', {}));
    const guardarVista = () => Pu.guardar('custos', { periodo: V.periodo, vista: V.vista, de: V.de, ate: V.ate, potencias: V.potencias });
    const CONTADOR = { ciclo: M.ciclo, kva: M.kva };

    add(view, Pu.carregar('A ler os tarifários e os consumos…'));
    const [, C] = await Promise.all([T.carregar(true), T.consumosDoMostrador(), D.preparar()]);
    let S = T.local; const G = D.ganhoMinimo(), LEI = D.potenciasDaLei(T.modelo);
    // As potências marcadas: as que os Custos guardaram (a potência pode mandar a recomendada), ou a contratada.
    if (!Array.isArray(V.potencias) || !V.potencias.some(k => LEI.includes(k))) V.potencias = LEI.includes(M.kva) ? [M.kva] : [];
    V.potencias = V.potencias.filter(k => LEI.includes(k));
    const atualDe = parte => S.tarifarios.find(t => t['atual_' + parte] && t[parte]);
    const nomeDoMes = Pu.horaLegal((C.de + 43200) * 1000, { month: 'long' });
    const intervalos = new Map();   // os consumos de um intervalo, calculados uma vez

    async function periodoEscolhido() {
      if (V.periodo === 'estimativa') return { ...C.estimativa, rotulo: `Estimativa de ${nomeDoMes}, ${C.estimativa.dias} dias` };
      if (V.periodo === 'atehoje') return { ...C.atehoje, rotulo: `${nomeDoMes[0].toUpperCase() + nomeDoMes.slice(1)} até hoje, ${C.atehoje.dias} dia${C.atehoje.dias > 1 ? 's' : ''}` };
      const H = Pu.hora, hoje = H.inicioDoDia(Pu.agoraUtc());
      let de, ate, rotulo;
      if (V.periodo === 'ano') {
        if (!Pu.subAtiva()) return { erro: `Sem a subscrição, só pode simular até ${Pu.MAX_DIAS_SEM_SUBSCRICAO} dias seguidos de cada vez.` };
        ate = hoje; de = H.somarDias(ate, -365); rotulo = 'Último ano, 365 dias';
      } else {
        de = V.de || H.somarDias(hoje, -30); ate = V.ate || hoje;
        const dias = Math.round((ate - de) / 86400);
        if (!(dias > 0)) return { erro: 'A data de fim tem de ser depois da de início.' };
        if (dias > Pu.MAX_DIAS_SEM_SUBSCRICAO && !Pu.subAtiva()) return { erro: `Sem a subscrição, só pode simular até ${Pu.MAX_DIAS_SEM_SUBSCRICAO} dias seguidos de cada vez.` };
        rotulo = `De ${Pu.horaLegal(de * 1000, { dateStyle: 'short' })} a ${Pu.horaLegal((ate - 1) * 1000, { dateStyle: 'short' })}, ${dias} dias`;
      }
      const k = de + '|' + ate;
      if (!intervalos.has(k)) intervalos.set(k, await T.consumosDoIntervalo(de, ate));
      return { ...intervalos.get(k), rotulo, calculado: true };
    }
    // As opções de cada lista: o consumo de cada tarifário em cada ciclo (o atual só no do contador), e o excedente de cada um.
    // Sem a subscrição, entram os locais todos; com ela, os locais e os remotos das potências marcadas (o atual entra
    // sempre), um remoto uma vez por potência. Cada tarifário monta-se como na placa: o cliente, a lei e as ofertas.
    function opcoes(per) {
      const sub = Pu.subAtiva(), marcadas = new Set(V.potencias), ctx = T.contexto(), aXlocal = S.tarifarios.find(t => t.atual_excedente && t.excedente);
      const OC = [], OX = [], porKva = new Map();
      const entra = (t, kva) => !sub || marcadas.has(kva) || t.atual_consumo;
      const consumo = (t, remoto, i) => {
        const kva = t.consumo.fixo.potencias[i].kva; if (!entra(t, kva)) return;
        if (!porKva.has(kva)) porKva.set(kva, new Set()); porKva.get(kva).add(t);
        const ciclos = t.atual_consumo || t.consumo.opcao === 'simples' ? [CONTADOR.ciclo] : ['diario', 'semanal'];
        for (const ciclo of ciclos) OC.push({ t, remoto, ciclo, kva, id: `c|${t.nome}|${kva}|${ciclo}|${remoto}`,
          r: contasDoConsumo({ ciclo, cliente: ctx.cliente, iva: ctx.iva, data: ctx.data, trocos: [{ tar: t, potencia: i, oferta: remoto, ...per }] }) });
      };
      const todos = [...S.tarifarios.map(t => ({ t, remoto: false })), ...(sub ? T.remotos.bons.map(t => ({ t, remoto: true })) : [])];
      for (const { t, remoto } of todos) {
        if (t.consumo && t.consumo.tipo === 'fixo') t.consumo.fixo.potencias.forEach((_, i) => consumo(t, remoto, i));
        if (M.exporta && t.excedente && t.excedente.tipo === 'fixo')
          OX.push({ t, remoto, id: `x|${t.nome}|${remoto}`, r: contasDoExcedente(t.excedente, per.consumo.excedente || 0, remoto, aXlocal ? aXlocal.excedente : null) });
      }
      const aC = OC.find(o => o.t.atual_consumo && !o.remoto) || null, aX = OX.find(o => o.t.atual_excedente && !o.remoto) || null;
      return { OC, OX, aC, aX, porKva };
    }
    // Um condicionado só se contrata com uma condição: a marca diz-se em cada linha e no alerta, e o ⓘ diz qual é.
    const nomeDe = t => [t.nome, t.condicionado ? [' ', h('span', { class: 'tag ex' }, 'Condicionado'), Pu.botaoInfo(t.condicionado, { abaixo: true, solto: true })] : null];
    const condicoes = (...ts) => ts.filter(t => t && t.condicionado).map(t => h('span', {}, `${t.nome}: condicionado `, Pu.botaoInfo(t.condicionado, { abaixo: true, solto: true })));
    const cicloSeMuda = o => o.ciclo && o.t.consumo.opcao !== 'simples' && o.ciclo !== CONTADOR.ciclo ? `, no ciclo ${ROT[o.ciclo]}` : '';
    const nomeOpcao = o => o.t.consumo && o.t.consumo.opcao !== 'simples' && o.ciclo ? `${ROT[o.t.consumo.opcao]}, ciclo ${ROT[o.ciclo]}` : o.t.consumo ? ROT[o.t.consumo.opcao] : '';
    const tipoTag = (o, atual, sol) => atual ? h('span', { class: 'tag atual' + (sol ? ' sol' : '') }, 'Atual') : o.remoto ? h('span', { class: 'tag subs' }, 'Remoto') : h('span', { class: 'tag' }, 'Local');
    // Uma diferença sem sinal: a cor e a palavra dizem se poupa ou perde.
    const dif = (d, melhorSeMaior) => { if (d == null) return '—'; const bom = melhorSeMaior ? d > G : d < -G, mau = melhorSeMaior ? d < -G : d > G;
      return h('span', { class: bom ? 'save' : mau ? 'loss' : '' }, bom ? 'poupa ' + eurC(d) : mau ? 'mais ' + eurC(d) : eurC(0)); };
    const totalTxt = x => x < -G ? eurC(x) + ' a receber' : eurC(x);
    // A potência de uma linha: a que não é a contratada destaca-se.
    const celKva = kva => kva === CONTADOR.kva ? fmtKva(kva) : h('b', { title: 'Não é a potência contratada' }, fmtKva(kva));
    // Guardar uma oferta nos tarifários do cliente, na potência da linha: só a guarda; o atual marca-se nos
    // Tarifários. A mesma não se guarda duas vezes.
    const guardado = new Map();   // o que aconteceu, por linha
    async function guardarRemoto(o) {
      const i = o.t.consumo ? o.t.consumo.fixo.potencias.findIndex(p => p.kva === o.kva) : -1, ax = atualDe('excedente');
      const novo = D.normalizar(D.ofertaParaCliente(o.t, i, { cliente: S.cliente, lei: S.lei }, T.modelo.iva, T.contexto().data, ax ? ax.excedente : null, hojeIso()), T.modelo);
      const ja = S.tarifarios.some(x => x.nome === novo.nome && !!x.consumo === !!novo.consumo);
      if (ja || S.tarifarios.length >= D.MAX_TARIFARIOS) { guardado.set(o.id, ja ? `«${novo.nome}» já está nos seus tarifários.` : `A lista dos seus tarifários está cheia, com ${D.MAX_TARIFARIOS}.`); render(); return; }
      guardado.set(o.id, 'A gravar…'); render();
      const estado = D.clone(S); estado.tarifarios.push(novo);
      try { await T.gravar(estado); S = T.local; guardado.set(o.id, `Guardado nos seus tarifários como «${novo.nome}».`); }
      catch (e) { guardado.set(o.id, 'A gravação foi recusada: ' + e.message); }
      render();
    }
    const hojeIso = () => { const p = Pu.hora.partes(Pu.agoraUtc()); return `${p.ano}-${String(p.mes).padStart(2, '0')}-${String(p.dia).padStart(2, '0')}`; };
    // O detalhe de uma linha: as contas e, para cada oferta dela, o botão de a guardar (numa combinação, com o nome).
    const comGuardar = (conta, ...os) => [conta, os.filter(o => o && o.remoto).map(o => h('div', { class: 'row', style: 'margin-top:10px' },
      guardado.has(o.id) ? h('p', { class: 'note' }, guardado.get(o.id)) :
        h('button', { class: 'btn sm', onclick: e => { e.stopPropagation(); guardarRemoto(o); } }, os.length > 1 ? `Guardar «${o.t.nome}» nos meus tarifários` : 'Guardar nos meus tarifários')))];
    function linhaQueAbre(id, celulas, detalhe, atual) {
      const open = V.aberta === id, alterna = () => { V.aberta = open ? null : id; render(); };
      return [h('tr', { class: 'click' + (open ? ' open' : '') + (atual ? ' isatual' : ''), tabindex: '0', 'aria-expanded': String(open), onclick: alterna,
        onkeydown: e => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); alterna(); } } }, celulas),
        open ? h('tr', { class: 'det' }, h('td', { colspan: celulas.length }, detalhe())) : null];
    }
    const tabelaDe = (cab, linhas) => h('div', { class: 'panel' }, h('div', { class: 'tbl' }, h('table', {}, h('thead', {}, h('tr', {}, cab.map(([t, r]) => h('th', { class: r ? 'r' : null }, t)))), h('tbody', {}, linhas))),
      h('p', { class: 'note' }, 'Toque numa linha para ver as contas.'));
    // A tabela de uma conta: o consumo com o seu total, o excedente com o seu, e numa combinação os dois juntos.
    function tabela(rc, rx) {
      const tb = h('tbody'); let g = null; const vazio = n => Array.from({ length: n }, () => h('td'));
      if (rc) { for (const l of rc.linhas) { if (l.grupo !== g) { g = l.grupo; tb.append(h('tr', { class: 'grp' }, h('td', { colspan: 6 }, g))); }
          tb.append(h('tr', {}, h('td', {}, l.descr), h('td', { class: 'r num' }, qtd(l.qtd, l.unid) + ' ' + l.unid), h('td', { class: 'r num' }, pr(l.preco)), h('td', { class: 'r num' }, pct(l.pct)),
            h('td', { class: 'r num' }, eur(l.base)), h('td', { class: 'r num' }, eur(l.base * l.pct / 100)))); }
        tb.append(h('tr', { class: 'grp' }, h('td', { colspan: 6 }, 'Por taxa de IVA')));
        for (const [q, b] of [...rc.porIva.entries()].sort((a, b) => a[0] - b[0])) tb.append(h('tr', {}, h('td', {}, `Base a ${pct(q)}`), ...vazio(3), h('td', { class: 'r num' }, eur(b)), h('td', { class: 'r num' }, eur(b * q / 100))));
        tb.append(h('tr', { class: 'tot' }, h('td', {}, 'Subtotais da energia consumida'), ...vazio(3), h('td', { class: 'r num' }, eur(rc.base)), h('td', { class: 'r num' }, eur(rc.iva))),
          h('tr', { class: 'tot' }, h('td', {}, 'Total da energia consumida'), ...vazio(3), h('td', { class: 'r num', colspan: 2 }, eurC(rc.total)))); }
      if (rx) tb.append(h('tr', { class: 'grp sol' }, h('td', { colspan: 6 }, 'Energia injetada')),
        h('tr', {}, h('td', {}, 'Energia vendida à rede'), h('td', { class: 'r num' }, qtd(rx.kwh, 'kWh') + ' kWh'), h('td', { class: 'r num' }, pr(rx.preco)), h('td', { class: 'r num' }, pct(rx.pct)),
          h('td', { class: 'r num' }, eur(rx.base)), h('td', { class: 'r num' }, eur(rx.iva))),
        h('tr', { class: 'tot' }, h('td', {}, 'Total da energia injetada'), ...vazio(3), h('td', { class: 'r num', colspan: 2 }, eurC(rx.receita))));
      if (rc && rx) tb.append(h('tr', { class: 'tot fim' }, h('td', {}, 'Total, consumida menos injetada'), ...vazio(3), h('td', { class: 'r num', colspan: 2 }, totalTxt(rc.total - rx.receita))));
      return h('div', { class: 'tbl' }, h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'Descrição'), h('th', { class: 'r' }, 'Quantidade'), h('th', { class: 'r' }, 'Preço s/IVA'), h('th', { class: 'r' }, 'IVA'),
        h('th', { class: 'r' }, 'Subtotal s/IVA'), h('th', { class: 'r' }, 'Subtotal IVA'))), tb));
    }

    const MAX_COMBINACOES = 12;
    function vistaCombinacoes(v, O, per) {
      if (!O.aC) { add(v, h('div', { class: 'verdict err' }, 'Nenhum tarifário está marcado como atual na energia consumida. Marque-o nos Tarifários.')); return; }
      const tot = (c, x) => c.r.total - (x ? x.r.receita : 0);
      const atual = { c: O.aC, x: O.aX, total: tot(O.aC, O.aX), id: 'atual', atual: true };
      const todas = []; for (const c of O.OC) for (const x of [null, ...O.OX]) if (!(c === O.aC && x === O.aX)) todas.push({ c, x, total: tot(c, x), id: c.id + '+' + (x ? x.id : '-') });
      todas.sort((a, b) => a.total - b.total);
      const melhor = todas[0] && todas[0].total < atual.total - G ? todas[0] : null;
      const nomeComb = k => { const c = k.c.t.nome + cicloSeMuda(k.c); return k.x ? `Comprar a ${c}, e vender a ${k.x.t.nome}` : `Comprar a ${c}, sem vender a energia injetada`; };
      add(v, melhor ? h('div', { class: 'alert' }, h('small', {}, 'Alerta'), h('big', {}, `${nomeComb(melhor)}: ${eurC(atual.total - melhor.total)} mais barato`),
          h('span', {}, `${per.rotulo}: ${totalTxt(melhor.total)} contra ${totalTxt(atual.total)} com os tarifários atuais.`), condicoes(melhor.c.t, melhor.x && melhor.x.t)) :
        h('div', { class: 'alert none' }, h('big', {}, 'A sua combinação é a mais barata'), h('span', { class: 'note' }, `${per.rotulo}: ${totalTxt(atual.total)}, a consumida menos a injetada.`)));
      const lista = [atual, ...todas].sort((a, b) => a.total - b.total).slice(0, MAX_COMBINACOES); if (!lista.includes(atual)) lista.push(atual);
      const celEnergia = k => h('td', {}, nomeDe(k.c.t), h('small', {}, nomeOpcao(k.c), ' · ', celKva(k.c.kva)));
      const celExc = k => h('td', {}, k.x ? nomeDe(k.x.t) : '—', k.x ? h('small', {}, pr(k.x.r.preco) + ' €/kWh') : null);
      add(v, tabelaDe([['Consumida'], ['Injetada'], ['Tipo'], ['Consumida', 1], ['Injetada', 1], ['Total', 1], ['Diferença', 1]],
        lista.map(k => linhaQueAbre(k.id, [celEnergia(k), celExc(k), h('td', {}, k.atual ? h('span', { class: 'tag atual' }, 'Atual') : (k.c.remoto || (k.x && k.x.remoto) ? h('span', { class: 'tag subs' }, 'Remoto') : h('span', { class: 'tag' }, 'Local'))),
          h('td', { class: 'r num' }, eurC(k.c.r.total)), h('td', { class: 'r num' }, k.x ? eurC(k.x.r.receita) : '—'), h('td', { class: 'r num' }, h('b', {}, totalTxt(k.total))),
          h('td', { class: 'r num' }, k.atual ? '—' : dif(k.total - atual.total, false))], () => comGuardar(tabela(k.c.r, k.x ? k.x.r : null), k.c, k.x), k.atual))));
      if (todas.length + 1 > MAX_COMBINACOES) add(v, h('p', { class: 'note' }, `Mostram-se as ${MAX_COMBINACOES} combinações mais baratas de ${todas.length + 1}.`));
    }
    function vistaConsumo(v, O, per) {
      const ref = O.aC, lista = [...O.OC].sort((a, b) => a.r.total - b.r.total);
      if (!ref) add(v, h('div', { class: 'verdict err' }, 'Nenhum tarifário está marcado como atual na energia consumida.'));
      else { const best = lista.find(o => o !== ref && o.r.total < ref.r.total - G);
        add(v, best ? h('div', { class: 'alert' }, h('small', {}, 'Alerta'), h('big', {}, `${best.t.nome} é ${eurC(ref.r.total - best.r.total)} mais barato na energia consumida`),
            h('span', {}, `${per.rotulo}: ${eurC(best.r.total)} contra ${eurC(ref.r.total)} com o tarifário atual${cicloSeMuda(best)}.`), condicoes(best.t)) :
          h('div', { class: 'alert none' }, h('big', {}, 'O seu tarifário é o mais barato na energia consumida'), h('span', { class: 'note' }, `${per.rotulo}: ${eurC(ref.r.total)}.`))); }
      add(v, tabelaDe([['Nome do tarifário'], ['Tipo'], ['Opção'], ['Potência', 1], ['Total', 1], ['Diferença', 1]],
        lista.map(o => linhaQueAbre(o.id, [h('td', {}, nomeDe(o.t)), h('td', {}, tipoTag(o, o === ref)), h('td', {}, nomeOpcao(o)), h('td', { class: 'r num' }, celKva(o.kva)),
          h('td', { class: 'r num' }, h('b', {}, eurC(o.r.total))), h('td', { class: 'r num' }, !ref || o === ref ? '—' : dif(o.r.total - ref.r.total, false))], () => comGuardar(tabela(o.r, null), o), o === ref))));
    }
    function vistaExcedente(v, O, per) {
      const ref = O.aX, lista = [...O.OX].sort((a, b) => b.r.receita - a.r.receita);
      if (!ref) add(v, h('div', { class: 'verdict off' }, 'Nenhum tarifário está marcado como atual na energia injetada: compara-se com não a vender.'));
      const base = ref ? ref.r.receita : 0, best = lista.find(o => o !== ref && o.r.receita > base + G);
      add(v, best ? h('div', { class: 'alert' }, h('small', {}, 'Alerta'), h('big', {}, `${best.t.nome} paga mais ${eurC(best.r.receita - base)} pela energia injetada`),
          h('span', {}, `${per.rotulo}: ${qtd(best.r.kwh, 'kWh')} kWh vendidos, ${eurC(best.r.receita)} contra ${eurC(base)}.`), condicoes(best.t)) :
        h('div', { class: 'alert none' }, h('big', {}, 'Ninguém paga mais pela sua energia injetada'), h('span', { class: 'note' }, `${per.rotulo}: ${eurC(base)}.`)));
      add(v, tabelaDe([['Nome do tarifário'], ['Tipo'], ['Preço s/IVA', 1], ['IVA', 1], ['Rende', 1], ['Diferença', 1]],
        lista.map(o => linhaQueAbre(o.id, [h('td', {}, nomeDe(o.t)), h('td', {}, tipoTag(o, o === ref, true)), h('td', { class: 'r num' }, pr(o.r.preco) + ' €/kWh'), h('td', { class: 'r num' }, pct(o.r.pct)),
          h('td', { class: 'r num' }, h('b', {}, eurC(o.r.receita))), h('td', { class: 'r num' }, o === ref ? '—' : dif(o.r.receita - base, true))], () => comGuardar(tabela(null, o.r), o), o === ref))));
    }

    // A conferência: a estimativa do par atual, calculada aqui, contra a do Mostrador (21202).
    function conferencia() {
      const O = opcoes(C.estimativa); if (!O.aC || C.totalEstimativa == null) return null;
      const aqui = D.emCentimos(O.aC.r.total - (O.aX ? O.aX.r.receita : 0)), la = C.totalEstimativa;
      const ok = Math.abs(aqui - la) <= 1;
      return h('span', { class: 'tag ' + (ok ? 'ok' : 'mau'), title: `Nesta página ${aqui / 100} €, no aparelho ${la / 100} €` }, ok ? 'A estimativa confere com a do aparelho' : `A estimativa difere da do aparelho em ${Pu.num(Math.abs(aqui - la) / 100, 2, 2)} €`);
    }

    // A linha das potências, como a de um tarifário novo: marca-se uma ou mais, e vem marcada a contratada (●).
    function linhaDasPotencias() {
      const id = 'potencias-custos';
      return h('div', { class: 'qa' }, h('p', { class: 'q', id }, 'Comparar com as potências'),
        h('div', { class: 'choice', role: 'group', 'aria-labelledby': id }, LEI.map(k => h('button', { type: 'button', 'aria-pressed': String(V.potencias.includes(k)), onclick: () => {
          const tem = V.potencias.includes(k); if (tem && V.potencias.length === 1) return;
          V.potencias = tem ? V.potencias.filter(x => x !== k) : [...V.potencias, k].sort((a, b) => a - b); V.aberta = null; guardarVista(); render(); } },
          k.toLocaleString('pt-PT') + (k === CONTADOR.kva ? ' ●' : '')))),
        h('p', { class: 'note' }, `Em kVA. O contador tem ${CONTADOR.kva != null ? fmtKva(CONTADOR.kva) : 'uma potência por ler'} contratados (●). O atual conta-se sempre na sua potência.`));
    }
    // Quantos tarifários há em cada potência marcada: uma sem nenhum não dá linhas, e o texto diz porquê.
    function quantosPorPotencia(O) {
      const partes = V.potencias.map((k, i) => { const n = (O.porKva.get(k) || new Set()).size;
        return `${i ? 'com' : 'Com'} ${fmtKva(k)}${n ? ` há ${n === 1 ? '1 tarifário' : n + ' tarifários'}` : ', nenhum'}`; });
      return partes.join('; ') + '.';
    }

    let pedido = 0;
    async function render() {
      const meu = ++pedido;
      if (!M.exporta) V.vista = 'cons';
      const v = h('div', { style: 'display:flex;flex-direction:column;gap:16px' });
      add(v, h('div', { class: 'choice' }, [['estimativa', 'Estimativa do mês'], ['atehoje', 'Até hoje'], ['ano', 'Último ano'], ['escolha', 'Período à escolha']].map(([k, l]) =>
        h('button', { type: 'button', 'aria-pressed': String(V.periodo === k), onclick: () => { V.periodo = k; V.aberta = null; guardarVista(); render(); } }, l, k === 'ano' ? h('span', { class: 'tag subs', style: 'margin-left:6px' }, 'Subscrição') : null))));
      if (V.periodo === 'escolha') {
        const H = Pu.hora, iso = u => { const p = H.partes(u); return `${p.ano}-${String(p.mes).padStart(2, '0')}-${String(p.dia).padStart(2, '0')}`; }, deIso = s => { const [a, m, d] = s.split('-').map(Number); return H.meiaNoite(a, m, d); };
        const hoje = H.inicioDoDia(Pu.agoraUtc());
        const de = h('input', { type: 'date', value: iso(V.de || H.somarDias(hoje, -30)) }), ate = h('input', { type: 'date', value: iso((V.ate || hoje) - 1) });
        de.onchange = () => { if (de.value) { V.de = deIso(de.value); guardarVista(); render(); } }; ate.onchange = () => { if (ate.value) { V.ate = H.somarDias(deIso(ate.value), 1); guardarVista(); render(); } };
        add(v, h('div', { class: 'row' }, h('div', { class: 'field' }, h('span', {}, 'De'), de), h('div', { class: 'field' }, h('span', {}, 'Até'), ate),
          Pu.subAtiva() ? null : h('p', { class: 'note' }, `Sem a subscrição, até ${Pu.MAX_DIAS_SEM_SUBSCRICAO} dias seguidos de cada vez.`)));
      }
      const corpo = h('div', { style: 'display:flex;flex-direction:column;gap:16px' }, Pu.carregar('A fazer as contas…'));
      add(v, corpo);
      Pu.troca(view, Pu.cabeca('Custos', 'Quanto paga, e se pagaria menos noutro lado', conferencia()), v);
      let per;
      try { per = await periodoEscolhido(); } catch (e) { if (meu === pedido) Pu.troca(corpo, Pu.falha(e)); return; }
      if (meu !== pedido) return;
      Pu.troca(corpo);
      if (per.erro) { add(corpo, h('div', { class: 'verdict off' }, per.erro)); return; }
      if (per.calculado) add(corpo, h('p', { class: 'note' }, `Consumos de ${per.dias} dias somados no browser a partir dos registos de 5 min: ${Pu.kwh(per.consumo.simples)} kWh consumidos` + (M.exporta ? `, ${Pu.kwh(per.consumo.excedente)} kWh injetados.` : '.')));
      const O = opcoes(per);
      if (Pu.subAtiva()) add(corpo, linhaDasPotencias());
      if (M.exporta) add(corpo, h('div', { class: 'tabs', role: 'tablist', 'aria-label': 'O que comparar' }, [['comb', 'Combinações'], ['cons', 'Energia consumida'], ['exc', 'Energia injetada']].map(([k, l]) =>
        h('button', { role: 'tab', 'aria-selected': String(V.vista === k), onclick: () => { V.vista = k; V.aberta = null; guardarVista(); render(); } }, l))));
      ({ comb: vistaCombinacoes, cons: vistaConsumo, exc: vistaExcedente })[V.vista](corpo, O, per);
      if (Pu.subAtiva() && V.vista !== 'exc') add(corpo, h('p', { class: 'note' }, quantosPorPotencia(O)));

    }
    await render();
  }
});
