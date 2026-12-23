// Os custos: a comparação dos tarifários numa tabela só, com a escolha entre as Combinações, a
// energia consumida e a injetada (documentação do dinheiro, 21). Por cima, os filtros numa linha que se abre e um
// cartão que diz só quanto se pode poupar; as linhas dizem os tarifários, e os valores vêm ao abrir cada uma. Vem do protótipo dos custos; as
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
    const V = Object.assign({ periodo: 'estimativa', vista: 'comb', aberta: null, de: null, ate: null, potencias: null }, Pu.ler('custos', {}), { filtros: false, mais: false, todas: false });
    // A vista não se guarda no browser: abre sempre na avaliacaoCustos (21040) do aparelho.
    const guardarVista = () => Pu.guardar('custos', { periodo: V.periodo, de: V.de, ate: V.ate, potencias: V.potencias });
    const CONTADOR = { ciclo: M.ciclo, kva: M.kva };

    add(view, Pu.carregar('A ler os tarifários e os consumos…'));
    const [, C] = await Promise.all([T.carregar(true), T.consumosDoMostrador(), D.preparar()]);
    let S = T.local; const G = D.ganhoMinimo(), LEI = D.potenciasDaLei(T.modelo);
    V.vista = ({ combinado: 'comb', consumo: 'cons', injecao: 'exc' })[C.avaliacao] || 'comb';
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
      const r = intervalos.get(k);
      // Sem registos no princípio do período, as contas começam no primeiro dia inteiro que os tem, e o rótulo diz-o.
      if (!(r.dias > 0)) return { erro: 'Ainda não há registos de um dia inteiro neste período.' };
      if (r.cortado) rotulo = `${V.periodo === 'ano' ? 'Último ano' : 'Período escolhido'}: só há registos desde ${Pu.horaLegal(r.de * 1000, { dateStyle: 'short' })}, ${r.dias} dia${r.dias > 1 ? 's' : ''}`;
      return { ...r, rotulo, calculado: true };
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
    // O nome de um tarifário: a origem (o do cliente, local, ou a oferta do mercado, remoto), a página dele na internet
    // (↗) e, num condicionado, a marca com o ⓘ da condição dentro.
    function nomeDe(t, remoto) {
      const liga = D.lerLigacao(t.ligacao);
      return [t.nome, ' ', h('span', { class: 'tag' + (remoto ? ' subs' : '') }, remoto ? 'Remoto' : 'Local'),
        liga ? [' ', h('a', { class: 'ligacao', href: liga, target: '_blank', rel: 'noopener noreferrer', title: 'Ver tarifário na internet', 'aria-label': 'Ver tarifário na internet', onclick: e => e.stopPropagation() }, '↗')] : null,
        t.condicionado ? [' ', h('span', { class: 'tag ex' }, 'Condicionado', Pu.botaoInfo(t.condicionado, { abaixo: true, solto: true }))] : null];
    }
    const nomeOpcao = o => o.t.consumo && o.t.consumo.opcao !== 'simples' && o.ciclo ? `${ROT[o.t.consumo.opcao]} · ciclo ${ROT[o.ciclo]}` : o.t.consumo ? ROT[o.t.consumo.opcao] : '';
    // A célula do total: o valor e, por baixo, a diferença para o atual, ou a marca do atual.
    const celTotal = (valor, atual, d, sol) => h('td', { class: 'r num' }, h('b', {}, valor),
      h('small', {}, atual ? h('span', { class: 'tag atual' + (sol ? ' sol' : '') }, 'Atual') : d));
    // Uma diferença sem sinal: a cor e a palavra dizem se poupa ou perde.
    const dif = (d, melhorSeMaior) => { if (d == null) return '—'; const bom = melhorSeMaior ? d > G : d < -G, mau = melhorSeMaior ? d < -G : d > G;
      return h('span', { class: bom ? 'save' : mau ? 'loss' : '' }, bom ? (melhorSeMaior ? 'recebe mais ' : 'poupa ') + eurC(d) : mau ? (melhorSeMaior ? 'recebe menos ' : 'mais ') + eurC(d) : eurC(0)); };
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
      const open = V.aberta === id, alterna = () => { V.aberta = open ? null : id; V.todas = false; render(); };
      // Um toque abre ou fecha; aberta, fecha também com um toque nas contas. Não conta quem está a selecionar texto,
      // nem um toque num botão, numa ligação ou num (i).
      const toque = e => { if (String(getSelection()).length || e.target.closest('button, a, input, .info')) return; alterna(); };
      return [h('tr', { class: 'click' + (open ? ' open' : '') + (atual ? ' isatual' : ''), tabindex: '0', 'aria-expanded': String(open), onclick: toque,
        onkeydown: e => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); alterna(); } } }, celulas),
        open ? h('tr', { class: 'det', onclick: toque }, h('td', { colspan: celulas.length }, detalhe())) : null];
    }
    const tabelaDe = (cab, linhas) => h('div', { class: 'panel' }, h('div', { class: 'tbl' }, h('table', {}, h('thead', {}, h('tr', {}, cab.map(([t, r]) => h('th', { class: r ? 'r' : null }, t)))), h('tbody', {}, linhas))));
    // A tabela de uma conta: o consumo com o seu total, o excedente com o seu, e numa combinação os dois juntos.
    // As contas de uma linha em resumo, como no simulador da ERSE: a consumida em potência, energia, taxas e o IVA à
    // parte (assim as parcelas somam o total), e a injetada da mesma maneira, a energia e o IVA quando o tem. O botão
    // no canto troca o resumo pelas contas todas, linha a linha, e volta.
    function contas(rc, rx) {
      const cent = c => (Math.abs(c) / 100).toLocaleString('pt-PT', { minimumFractionDigits: 2, maximumFractionDigits: 2 }) + ' €';
      const tb = h('tbody'), linha = (t, v, cls) => tb.append(h('tr', { class: cls || null }, h('td', {}, t), h('td', { class: 'r num' }, v)));
      const titulo = (t, sol) => { if (rc && rx) tb.append(h('tr', { class: 'grp topo' + (sol ? ' sol' : '') }, h('td', { colspan: 2 }, t))); };
      if (rc) { titulo('Energia consumida');
        const grupos = new Map(); for (const l of rc.linhas) grupos.set(l.grupo, (grupos.get(l.grupo) || 0) + l.base);
        // Em cêntimos, e o IVA é o que falta para o total: assim as parcelas somam sempre o total que se mostra.
        const totalC = D.emCentimos(rc.total); let soma = 0;
        for (const [g, b] of grupos) { const c = Math.round(b / 1e9); soma += c; linha(g, cent(c)); }
        linha('IVA', cent(totalC - soma)); linha(rx ? 'Total da consumida' : 'Total', cent(totalC), 'tot'); }
      if (rx) { titulo('Energia injetada', true);
        const sinal = rc ? '−' : '', recC = D.emCentimos(rx.receita), baseC = rx.iva ? Math.round(rx.base / 1e9) : recC;
        linha('Energia', sinal + cent(baseC));
        if (rx.iva) linha('IVA', sinal + cent(recC - baseC));
        if (rc) linha('Total, consumida menos injetada', totalTxt(rc.total - rx.receita), 'tot fim'); else linha('Total', eurC(rx.receita), 'tot'); }
      const rot = V.todas ? 'Resumir as contas' : 'Discriminar as contas';
      return h('div', { class: 'contas' }, h('button', { type: 'button', class: 'troca', title: rot, 'aria-label': rot, onclick: () => { V.todas = !V.todas; render(); } },
          Pu.svg(V.todas ? 'menos' : 'mais', 22)),
        V.todas ? tabela(rc, rx) : h('div', { class: 'tbl' }, h('table', { class: 'resumo' }, tb)));
    }
    function tabela(rc, rx) {
      const tb = h('tbody'); let g = null; const vazio = n => Array.from({ length: n }, () => h('td'));
      // Numa combinação, cada energia tem o seu título; numa só, o título é o que está escolhido, e não se repete.
      if (rc && rx) tb.append(h('tr', { class: 'grp topo' }, h('td', { colspan: 6 }, 'Energia consumida')));
      if (rc) { for (const l of rc.linhas) { if (l.grupo !== g) { g = l.grupo; tb.append(h('tr', { class: 'grp' }, h('td', { colspan: 6 }, g))); }
          tb.append(h('tr', {}, h('td', {}, l.descr), h('td', { class: 'r num' }, qtd(l.qtd, l.unid) + ' ' + l.unid), h('td', { class: 'r num' }, pr(l.preco)), h('td', { class: 'r num' }, pct(l.pct)),
            h('td', { class: 'r num' }, eur(l.base)), h('td', { class: 'r num' }, eur(l.base * l.pct / 100)))); }
        tb.append(h('tr', { class: 'grp' }, h('td', { colspan: 6 }, 'Por taxa de IVA')));
        for (const [q, b] of [...rc.porIva.entries()].sort((a, b) => a[0] - b[0])) tb.append(h('tr', {}, h('td', {}, `Base a ${pct(q)}`), ...vazio(3), h('td', { class: 'r num' }, eur(b)), h('td', { class: 'r num' }, eur(b * q / 100))));
        tb.append(h('tr', { class: 'tot' }, h('td', {}, 'Subtotais da energia consumida'), ...vazio(3), h('td', { class: 'r num' }, eur(rc.base)), h('td', { class: 'r num' }, eur(rc.iva))),
          h('tr', { class: 'tot' }, h('td', {}, 'Total da energia consumida'), ...vazio(3), h('td', { class: 'r num', colspan: 2 }, eurC(rc.total)))); }
      if (rx) tb.append(rc ? h('tr', { class: 'grp topo sol' }, h('td', { colspan: 6 }, 'Energia injetada')) : '',
        h('tr', {}, h('td', {}, 'Energia vendida à rede'), h('td', { class: 'r num' }, qtd(rx.kwh, 'kWh') + ' kWh'), h('td', { class: 'r num' }, pr(rx.preco)), h('td', { class: 'r num' }, pct(rx.pct)),
          h('td', { class: 'r num' }, eur(rx.base)), h('td', { class: 'r num' }, eur(rx.iva))),
        h('tr', { class: 'tot' }, h('td', {}, 'Total da energia injetada'), ...vazio(3), h('td', { class: 'r num', colspan: 2 }, eurC(rx.receita))));
      if (rc && rx) tb.append(h('tr', { class: 'tot fim' }, h('td', {}, 'Total, consumida menos injetada'), ...vazio(3), h('td', { class: 'r num', colspan: 2 }, totalTxt(rc.total - rx.receita))));
      return h('div', { class: 'tbl' }, h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'Descrição'), h('th', { class: 'r' }, 'Quantidade'), h('th', { class: 'r' }, 'Preço s/IVA'), h('th', { class: 'r' }, 'IVA'),
        h('th', { class: 'r' }, 'Subtotal s/IVA'), h('th', { class: 'r' }, 'Subtotal IVA'))), tb));
    }

    // Cada vista mostra as 3 melhores e, com "Mostrar mais", até MAX_LINHAS; o atual fica sempre, no fim se não couber.
    const MAX_LINHAS = 12, PRIMEIRAS = 3;
    const divisor = (texto, fazer) => h('tr', { class: 'maisrow' }, h('td', { colspan: 2 }, h('div', { class: 'divisor' },
      h('button', { type: 'button', class: 'btn sm', onclick: e => { e.stopPropagation(); fazer(); } }, texto))));
    function linhasComMais(lista, atual, linha) {
      const vis = lista.slice(0, V.mais ? MAX_LINHAS : PRIMEIRAS), linhas = vis.map(linha);
      const atualFora = atual && !vis.includes(atual);
      const mais = Math.min(lista.length, MAX_LINHAS) - vis.length - (atualFora && lista.indexOf(atual) < MAX_LINHAS ? 1 : 0);
      if (!V.mais && mais > 0) linhas.push(divisor(`Mostrar mais ${mais}`, () => { V.mais = true; render(); }));
      if (atualFora) linhas.push(linha(atual));
      if (V.mais && lista.length > PRIMEIRAS + 1) linhas.push(divisor('Mostrar menos', () => { V.mais = false; V.aberta = null; render(); }));
      return linhas;
    }
    const nota = (lista) => V.mais && lista.length > MAX_LINHAS ? h('p', { class: 'note' }, `Mostram-se as ${MAX_LINHAS} melhores de ${lista.length}.`) : null;
    // O cartão: o período e quanto se pode ganhar; sem nada melhor (um cêntimo, o ganho mínimo da placa), a alternativa mais próxima.
    function cartao(per, ganho, bom, mau, proxima) {
      if (ganho > G) return h('div', { class: 'alert' }, h('big', {}, `${bom} ${eurC(ganho)}`));
      return h('div', { class: 'alert none' }, h('big', {}, mau), proxima ? h('span', { class: 'note' }, proxima) : null);
    }
    const maisOuIgual = (d, mais, igual) => d > G ? `${mais} ${eurC(d)}.` : `${igual}.`;
    // Um tarifário numa célula: o nome e, por baixo, a opção, o ciclo e a potência.
    const celTarifario = o => [h('div', {}, nomeDe(o.t, o.remoto)), h('small', {}, nomeOpcao(o), ' · ', celKva(o.kva))];

    // Um consumo e um excedente combinam, a não ser que uma oferta só se contrate com a outra energia do mesmo
    // comercializador (so_com_o_mesmo) e a outra seja uma oferta de outro. Os do cliente combinam com qualquer um, e não
    // vender combina sempre. A regra é a da placa.
    const combinam = (c, x) => !x || !c.remoto || !x.remoto || (!c.t.so_com_o_mesmo && !x.t.so_com_o_mesmo) || c.t.comercializador === x.t.comercializador;
    function vistaCombinacoes(v, O, per) {
      if (!O.aC) { add(v, h('div', { class: 'verdict err' }, 'Nenhum tarifário está marcado como atual na energia consumida. Marque-o nos Tarifários.')); return; }
      const tot = (c, x) => c.r.total - (x ? x.r.receita : 0);
      const atual = { c: O.aC, x: O.aX, total: tot(O.aC, O.aX), id: 'atual', atual: true };
      const todas = []; for (const c of O.OC) for (const x of [null, ...O.OX]) if (!(c === O.aC && x === O.aX) && combinam(c, x)) todas.push({ c, x, total: tot(c, x), id: c.id + '+' + (x ? x.id : '-') });
      todas.sort((a, b) => a.total - b.total);
      add(v, cartao(per, todas.length ? atual.total - todas[0].total : 0, 'Pode poupar até', 'Já paga o mínimo',
        todas.length ? 'A alternativa mais próxima ' + maisOuIgual(todas[0].total - atual.total, 'custa mais', 'custa o mesmo') : null));
      const lista = [atual, ...todas].sort((a, b) => a.total - b.total);
      const bloco = k => h('td', {}, h('div', { class: 'bloco' }, celTarifario(k.c), h('div', { class: 'mais' }, '+'),
        k.x ? h('div', {}, nomeDe(k.x.t, k.x.remoto)) : h('div', { class: 'note' }, 'Sem vender a injetada')));
      add(v, tabelaDe([['Tarifários'], ['Total', 1]], linhasComMais(lista, atual, k => linhaQueAbre(k.id,
        [bloco(k), celTotal(totalTxt(k.total), k.atual, dif(k.total - atual.total, false))], () => comGuardar(contas(k.c.r, k.x ? k.x.r : null), k.c, k.x), k.atual))));
      add(v, nota(lista));
    }
    function vistaConsumo(v, O, per) {
      const ref = O.aC, lista = [...O.OC].sort((a, b) => a.r.total - b.r.total);
      if (!ref) add(v, h('div', { class: 'verdict err' }, 'Nenhum tarifário está marcado como atual na energia consumida. Marque-o nos Tarifários.'));
      else { const outras = lista.filter(o => o !== ref);
        add(v, cartao(per, outras.length ? ref.r.total - outras[0].r.total : 0, 'Pode poupar até', 'Já paga o mínimo',
          outras.length ? 'A alternativa mais próxima ' + maisOuIgual(outras[0].r.total - ref.r.total, 'custa mais', 'custa o mesmo') : null)); }
      add(v, tabelaDe([['Tarifário'], ['Total', 1]], linhasComMais(lista, ref, o => linhaQueAbre(o.id,
        [h('td', {}, celTarifario(o)), celTotal(eurC(o.r.total), o === ref, ref ? dif(o.r.total - ref.r.total, false) : null)], () => comGuardar(contas(o.r, null), o), o === ref))));
      add(v, nota(lista));
    }
    function vistaExcedente(v, O, per) {
      const ref = O.aX, lista = [...O.OX].sort((a, b) => b.r.receita - a.r.receita), base = ref ? ref.r.receita : 0, outras = lista.filter(o => o !== ref);
      if (!ref) add(v, h('div', { class: 'verdict off' }, 'Nenhum tarifário está marcado como atual na energia injetada: compara-se com não a vender.'));
      add(v, cartao(per, outras.length ? outras[0].r.receita - base : 0, 'Pode receber mais', 'Já recebe o máximo',
        outras.length ? 'A alternativa mais próxima ' + maisOuIgual(base - outras[0].r.receita, 'paga menos', 'paga o mesmo') : null));
      add(v, tabelaDe([['Tarifário'], ['Rende', 1]], linhasComMais(lista, ref, o => linhaQueAbre(o.id,
        [h('td', {}, h('div', {}, nomeDe(o.t, o.remoto))), celTotal(eurC(o.r.receita), o === ref, dif(o.r.receita - base, true), true)], () => comGuardar(contas(null, o.r), o), o === ref))));
      add(v, nota(lista));
    }

    // A conferência: a estimativa do par atual, calculada aqui, contra a do Mostrador (21202). Só se vê se diferir;
    // a confirmação vai para o (i) do cabeçalho.
    function conferencia() {
      const O = opcoes(C.estimativa); if (!O.aC || C.totalEstimativa == null) return null;
      const aqui = D.emCentimos(O.aC.r.total - (O.aX ? O.aX.r.receita : 0)), la = C.totalEstimativa;
      return { ok: Math.abs(aqui - la) <= 1, aqui, la };
    }

    // A linha das potências, como a de um tarifário novo: marca-se uma ou mais, e vem marcada a contratada (●).
    function linhaDasPotencias() {
      const id = 'potencias-custos';
      return h('div', { class: 'qa' }, h('p', { class: 'q', id }, 'Comparar as seguintes potências ', h('span', { class: 'note' }, '(em kVA, ● potência contratada atual)')),
        h('div', { class: 'choice', role: 'group', 'aria-labelledby': id }, LEI.map(k => h('button', { type: 'button', 'aria-pressed': String(V.potencias.includes(k)), onclick: () => {
          const tem = V.potencias.includes(k); if (tem && V.potencias.length === 1) return;
          V.potencias = tem ? V.potencias.filter(x => x !== k) : [...V.potencias, k].sort((a, b) => a - b); V.aberta = null; V.mais = false; guardarVista(); render(); } },
          k.toLocaleString('pt-PT') + (k === CONTADOR.kva ? ' ●' : '')))));
    }

    // Os filtros: uma linha que diz o que está escolhido e se abre com o período, o que se compara e as potências.
    const PERIODOS = [['estimativa', 'Estimativa do mês'], ['atehoje', 'Até hoje'], ['ano', 'Último ano'], ['escolha', 'Período à escolha']];
    const VISTAS = [['comb', 'Combinações'], ['cons', 'Energia consumida'], ['exc', 'Energia injetada']];
    const Mes = nomeDoMes[0].toUpperCase() + nomeDoMes.slice(1);
    const resumoDosFiltros = rotulo => [rotulo || { estimativa: `Estimativa de ${nomeDoMes}`, atehoje: `${Mes} até hoje`, ano: 'Último ano', escolha: 'Período à escolha' }[V.periodo],
      Pu.subAtiva() ? V.potencias.map(fmtKva).join(', ') : null, M.exporta ? VISTAS.find(([k]) => k === V.vista)[1] : null].filter(Boolean).join(' · ');
    const mudar = f => () => { f(); V.aberta = null; V.mais = false; guardarVista(); render(); };
    function filtros() {
      const resumo = h('span', { class: 'quais' }, resumoDosFiltros());
      const barra = h('button', { type: 'button', class: 'filtros', 'aria-expanded': String(V.filtros), onclick: () => { V.filtros = !V.filtros; render(); } },
        h('span', {}, h('b', {}, 'Filtros:'), ' ', resumo), h('span', { class: 'seta', 'aria-hidden': 'true' }, '▾'));
      if (!V.filtros) return { el: barra, painel: null, resumo };
      const painel = h('div', { class: 'painel-filtros' });
      add(painel, h('div', { class: 'qa' }, h('p', { class: 'q' }, 'Período'), h('div', { class: 'choice' }, PERIODOS.map(([k, l]) =>
        h('button', { type: 'button', 'aria-pressed': String(V.periodo === k), onclick: mudar(() => { V.periodo = k; }) }, l, k === 'ano' ? h('span', { class: 'tag subs', style: 'margin-left:6px' }, 'Subscrição') : null)))));
      if (V.periodo === 'escolha') {
        const H = Pu.hora, iso = u => { const p = H.partes(u); return `${p.ano}-${String(p.mes).padStart(2, '0')}-${String(p.dia).padStart(2, '0')}`; }, deIso = s => { const [a, m, d] = s.split('-').map(Number); return H.meiaNoite(a, m, d); };
        const hoje = H.inicioDoDia(Pu.agoraUtc());
        const de = h('input', { type: 'date', value: iso(V.de || H.somarDias(hoje, -30)) }), ate = h('input', { type: 'date', value: iso((V.ate || hoje) - 1) });
        de.onchange = () => { if (de.value) mudar(() => { V.de = deIso(de.value); })(); }; ate.onchange = () => { if (ate.value) mudar(() => { V.ate = H.somarDias(deIso(ate.value), 1); })(); };
        add(painel, h('div', { class: 'row' }, h('div', { class: 'field' }, h('span', {}, 'De'), de), h('div', { class: 'field' }, h('span', {}, 'Até'), ate),
          Pu.subAtiva() ? null : h('p', { class: 'note' }, `Sem a subscrição, até ${Pu.MAX_DIAS_SEM_SUBSCRICAO} dias seguidos de cada vez.`)));
      }
      if (M.exporta) add(painel, h('div', { class: 'qa' }, h('p', { class: 'q' }, 'Comparar'), h('div', { class: 'choice' }, VISTAS.map(([k, l]) =>
        h('button', { type: 'button', 'aria-pressed': String(V.vista === k), onclick: mudar(() => { V.vista = k; }) }, l)))));
      if (Pu.subAtiva()) add(painel, linhaDasPotencias());
      return { el: h('div', { style: 'display:flex;flex-direction:column;gap:8px' }, barra, painel), painel, resumo };
    }

    let pedido = 0;
    async function render() {
      const meu = ++pedido;
      if (!M.exporta) V.vista = 'cons';
      const v = h('div', { style: 'display:flex;flex-direction:column;gap:16px' });
      const F = filtros(); add(v, F.el);
      const corpo = h('div', { style: 'display:flex;flex-direction:column;gap:16px' }, Pu.carregar('A fazer as contas…'));
      add(v, corpo);
      // O que é técnico vai para o (i), só no PC: a conferência com o aparelho e de onde vêm os consumos de um intervalo.
      const conf = Pu.pc ? conferencia() : null, info = h('div', { style: 'display:flex;flex-direction:column;gap:6px' });
      if (conf) add(info, h('span', {}, conf.ok ? 'A estimativa confere com a do aparelho.' : `A estimativa difere da do aparelho: ${conf.aqui / 100} € nesta página, ${conf.la / 100} € no aparelho.`));
      Pu.troca(view, Pu.cabeca('Custos', 'Quanto paga, e quanto pagaria com outros tarifários',
        conf && !conf.ok ? h('span', { class: 'tag mau' }, `A estimativa difere da do aparelho em ${Pu.num(Math.abs(conf.aqui - conf.la) / 100, 2, 2)} €`) : null,
        Pu.pc ? Pu.botaoInfo(info, { abaixo: true, solto: true }) : null), v);
      let per;
      try { per = await periodoEscolhido(); } catch (e) { if (meu === pedido) Pu.troca(corpo, Pu.falha(e)); return; }
      if (meu !== pedido) return;
      Pu.troca(corpo);
      if (per.erro) { add(corpo, h('div', { class: 'verdict off' }, per.erro)); return; }
      F.resumo.textContent = resumoDosFiltros(per.rotulo);
      if (per.calculado) add(info, h('span', {}, `Consumos de ${per.dias} dias somados no browser a partir dos registos de 5 min: ${Pu.kwh(per.consumo.simples)} kWh consumidos` + (M.exporta ? `, ${Pu.kwh(per.consumo.excedente)} kWh injetados.` : '.')));
      const O = opcoes(per);
      ({ comb: vistaCombinacoes, cons: vistaConsumo, exc: vistaExcedente })[V.vista](corpo, O, per);
    }

    await render();
  }
});
