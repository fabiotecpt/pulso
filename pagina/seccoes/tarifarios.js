// Os tarifários do cliente: escrevê-los e vê-los. As ofertas do mercado (os remotos) e a comparação ficam nos Custos.
// Vem do protótipo dos custos (os passos, as perguntas), agora sobre o Mostrador e no esquema 5: o ficheiro
// local tem o cliente (os dois atuais, casa ou empresa, o limite do IVA reduzido e a tarifa social), os valores
// da lei dele e os tarifários, com uma potência cada. O cliente e a lei existem uma vez só: aparecem
// pré-preenchidos nos passos de qualquer tarifário, e mudá-los num muda-os em todos. Um tarifário é de
// energia consumida ou de energia injetada, e nunca das duas. Os valores de partida e a tabela da lei
// vêm do modelo do Mostrador. Grava-se pela rota do dinheiro.
'use strict';
Pulso.seccao({
  id: 'tarifarios', rotulo: 'Tarifários', icone: 'tarifarios',
  async abrir(view) {
    const Pu = Pulso, M = Pu.mundo, D = Pu.dinheiro, T = Pu.tarifarios, h = Pu.h, add = Pu.add;
    const { OPCOES, PERIODOS, ROT, MAX_TARIFARIOS, MAX_NOME, PARTES, clone, U, semIva, okNum, tarDaPotencia, tarDaEnergia } = D;
    const { kva: fmtKva, pr, pct, data: dataPt } = T.fmt;
    const V = { confirm: null, wiz: null, erro: null, aGravar: false };

    add(view, Pu.carregar('A ler os tarifários…'));
    await T.carregar(true);
    const MOD = T.modelo, ESCALOES = D.potenciasDaLei(MOD), DESDE = dataPt(MOD.tabela.inicio);
    const CONTADOR = { kva: ESCALOES.includes(M.kva) ? M.kva : 6.9 };
    const opcaoAtual = () => M.opcao || 'tri_horario';
    let S = clone(T.local);

    const atualDe = parte => S.tarifarios.find(t => t['atual_' + parte] && t[parte]);
    const hoje = () => { const p = Pu.hora.partes(Pu.agoraUtc()); return `${p.ano}-${String(p.mes).padStart(2, '0')}-${String(p.dia).padStart(2, '0')}`; };
    // Grava o ficheiro inteiro no Mostrador; com erro, mostra-o e volta ao que lá está.
    async function salvar() {
      V.aGravar = true; V.erro = null; render();
      try { await T.gravar(S); S = clone(T.local); }
      catch (e) { V.erro = 'A gravação foi recusada: ' + e.message; await T.carregar(true); S = clone(T.local); }
      V.aGravar = false; render();
    }

    // ── peças dos passos (do protótipo)
    let uid = 0; const nid = p => (p || 'f') + (++uid);
    const fmtIn = v => okNum(v) ? String(v).replace('.', ',') : '';
    // Números: só algarismos e uma vírgula; o ponto escrito passa a vírgula. O sinal menos só onde o valor pode
    // ser negativo (a TAR social da energia).
    function numIn(obj, key, { cls = 'n', negativo = false, onset, aoSair } = {}) {
      const i = h('input', { type: 'text', inputmode: 'decimal', class: cls, id: nid('n'), value: fmtIn(obj[key]), autocomplete: 'off' });
      const ver = () => { const s = i.value, v = s === '' || s === ',' || s === '-' ? NaN : Number(s.replace(',', '.')); const ok = okNum(v);
        i.classList.toggle('bad', !ok); if (ok) i.removeAttribute('aria-invalid'); else i.setAttribute('aria-invalid', 'true');
        if (ok && obj[key] !== v) { obj[key] = v; onset && onset(v); } return ok; };
      i.addEventListener('input', () => { let s = i.value.replace(/\./g, ',').replace(negativo ? /[^0-9,-]/g : /[^0-9,]/g, ''); const menos = negativo && s.startsWith('-'); s = s.replace(/-/g, '');
        const k = s.indexOf(','); if (k >= 0) s = s.slice(0, k + 1) + s.slice(k + 1).replace(/,/g, ''); if (menos) s = '-' + s;
        if (s !== i.value) i.value = s; ver(); });
      i.addEventListener('blur', () => { let s = i.value; if (s === ',' || s === '-') s = ''; else { if (s.startsWith(',')) s = '0' + s; if (s.startsWith('-,')) s = '-0' + s.slice(1); if (s.endsWith(',')) s = s.slice(0, -1); }
        if (s !== i.value) i.value = s; if (ver() && aoSair) aoSair(); });
      return i;
    }
    function pergunta(texto, opcoes, atual, pick, nota) {
      const id = nid('q');
      return h('div', { class: 'qa' }, texto ? h('p', { class: 'q', id }, texto) : null,
        h('div', { class: 'choice', role: 'group', 'aria-labelledby': texto ? id : null }, opcoes.map(([v, l, dis]) => h('button', { type: 'button', disabled: !!dis, 'aria-pressed': String(atual === v), onclick: () => { pick(v); render(); } }, l))),
        nota ? h('p', { class: 'note' }, nota) : null);
    }
    const SIMNAO = [[true, 'Sim'], [false, 'Não']];
    function custo(rotulo, k, unid, { reduzido = false, ajuda, negativo = false, nota } = {}) {
      return [h('div', { class: 'cost' }, h('div', { class: 'lbl' }, rotulo, ajuda ? h('small', {}, ajuda) : null),
        h('div', { class: 'field' }, h('span', {}, `${unid}, ${k.iva_incluido ? 'com' : 'sem'} IVA`), numIn(k, 'valor', { negativo })),
        h('div', { class: 'row', style: 'gap:8px;flex-wrap:nowrap' }, h('div', { class: 'field' }, h('span', {}, 'IVA %'), numIn(k, 'iva_pct', { cls: 'pct' })),
          reduzido && 'iva_reduzido_pct' in k ? h('div', { class: 'field' }, h('span', {}, 'IVA reduzido %'), numIn(k, 'iva_reduzido_pct', { cls: 'pct' })) : null)),
        nota ? h('p', { class: 'note' }, nota) : null];
    }
    function mudarCobranca(k, para) { if (k.cobranca === para) return; const v = Number(k.valor) || 0;
      k.valor = para === 'dia' ? Math.round(v * 12 / 365.25 * 1e4) / 1e4 : Math.round(v * 365.25 / 12 * 100) / 100; k.cobranca = para; }
    const unidCobranca = k => k.cobranca === 'dia' ? '€/dia' : '€/mês';
    // Um valor da lei: o da tabela em €, para as notas.
    const eurTab = v => v.toLocaleString('pt-PT', { minimumFractionDigits: 4, maximumFractionDigits: 8 });
    const AVISO_CLIENTE = 'Estes dados são seus e valem para todos os tarifários.';
    const TAR = 'Tarifa de acesso às redes (TAR)', ERSE = 'Entidade Reguladora dos Serviços Energéticos (ERSE)';
    const REPARTICAO = 'Repartição dos custos da Tarifa Social', DGEG = 'Taxa de exploração da Direção-Geral de Energia e Geologia (DGEG)';

    // ── os resumos
    const precoPot = e => e.separar_tar ? semIva(e.tar) + semIva(e.fornecedor) : semIva(e.total);
    const ehExemplo = t => /exemplo/i.test(t.data || '');
    function cabecaDaParte(rotulo, t, parte, sol) {
      return h('div', { class: 't' }, rotulo, t['atual_' + parte] ? h('span', { class: 'tag atual' + (sol ? ' sol' : '') }, 'Atual') : null, t.condicionado ? [h('span', { class: 'tag ex' }, 'Condicionado'), Pu.botaoInfo(t.condicionado, { abaixo: true })] : null);
    }
    function resumoConsumo(t) {
      const cs = t.consumo, cab = cabecaDaParte('Energia consumida', t, 'consumo');
      const f = cs.fixo, p = f.potencias[0], en = f.energias[0], pe = k => en.separar_tar ? semIva(k.tar) + semIva(k.fornecedor) : semIva(k.total);
      return h('div', { class: 'parte c' }, cab,
        h('div', { class: 'v' }, `${ROT[cs.opcao]} · ${fmtKva(p.kva)} · ${pr(precoPot(p))} €/dia`),
        h('div', { class: 'v' }, PERIODOS[cs.opcao].map(pp => (cs.opcao === 'simples' ? '' : ROT[pp] + ' ') + pr(pe(en[pp]))).join(' · ') + ' €/kWh, sem IVA'));
    }
    function resumoExcedente(t) {
      const x = t.excedente, cab = cabecaDaParte('Energia injetada', t, 'excedente', true);
      return h('div', { class: 'parte x' }, cab, h('div', { class: 'v' }, `${pr(semIva(x.fixo))} €/kWh sem IVA · IVA ${pct(x.fixo.iva_pct)}`));
    }
    function resumo(t) {
      const liga = D.lerLigacao(t.ligacao);
      return [liga ? h('a', { class: 'ligacao', href: liga, target: '_blank', rel: 'noopener noreferrer', title: 'Ver tarifário na internet', 'aria-label': 'Ver tarifário na internet' }, '↗') : null,
        ehExemplo(t) ? h('div', { class: 'row' }, h('span', { class: 'tag ex' }, 'Exemplo')) : null,
        h('div', { class: 'nm' }, t.nome || '(sem nome)'),
        t.consumo ? resumoConsumo(t) : null, t.excedente && (M.exporta || t.atual_excedente) ? resumoExcedente(t) : null,
        t.nota ? h('p', { class: 'note' }, t.nota) : null,
        h('p', { class: 'note' }, /^\d{4}-/.test(t.data) ? 'Gravado a ' + dataPt(t.data) : ehExemplo(t) ? 'Exemplo' : 'Sem data: o relógio não estava acertado')];
    }
    // Há um atual da energia consumida e outro da injetada. O da consumida dá a opção tarifária (10007).
    const energiaDe = t => t.consumo ? 'consumo' : 'excedente';
    const ehAtual = t => !!t['atual_' + energiaDe(t)];
    function porAtual(t, sim) { t.atual_consumo = sim && !!t.consumo; t.atual_excedente = sim && !!t.excedente; }
    function marcarAtual(t) { S.tarifarios.forEach(x => { if (energiaDe(x) === energiaDe(t)) porAtual(x, x === t); }); }
    const podeSerAtual = t => t[energiaDe(t)].tipo === 'fixo' && (!!t.consumo || M.exporta);
    const botaoAtual = (t, acao) => podeSerAtual(t) && !ehAtual(t) ? h('button', { class: 'btn sm', onclick: acao }, 'Marcar como atual') : null;
    const confirmar = (texto, sim, simRot = 'Apagar') => h('div', { class: 'confirm' }, h('span', {}, texto),
      h('button', { class: 'btn sm danger', onclick: sim }, simRot), h('button', { class: 'btn sm', onclick: () => { V.confirm = null; render(); } }, 'Cancelar'));
    // Os valores da lei mais recentes    // Os valores da lei mais recentes que são diferentes dos do cliente. Com "assumir os valores mais recentes", os
    // dele já são os da tabela, e não há nada a dizer.
    const diferencasDaLei = estado => estado.cliente.assumir_valores_mais_recentes ? [] : T.diferencasDaLei(estado);
    // Podem estar desatualizados os que se gravaram antes do dia da tabela em vigor: um preço só com o total, que
    // ninguém sabe se mudou, e os valores da Lei que ficaram diferentes. Gravar o tarifário tira o aviso.
    function avisoDaLei() {
      const difs = diferencasDaLei(S);
      const ts = S.tarifarios.filter(t => t.consumo && t.consumo.tipo === 'fixo' && D.dataNum(t.data) && D.dataNum(t.data) < D.dataNum(MOD.tabela.inicio)
        && (!potDe(t).separar_tar || !enDe(t).separar_tar || difs.some(x => !x.t || x.t === t))).map(t => `«${t.nome}»`);
      if (!ts.length) return null;
      const nomes = ts.length === 1 ? ts[0] : ts.slice(0, -1).join(', ') + ' e ' + ts[ts.length - 1];
      return h('p', { class: 'note' }, `Os valores de Lei mudaram a ${DESDE}. ${ts.length === 1 ? `O tarifário ${nomes} pode estar desatualizado` : `Os tarifários ${nomes} podem estar desatualizados`}.`);
    }
    function notaDasTaxas(cli) {
      const difs = diferencasDaLei({ ...cli, tarifarios: [] }); if (!difs.length) return null;
      const nomes = { dgeg: DGEG, cav: 'Contribuição audiovisual (CAV)', iec_eur_kwh: 'Imposto especial de consumo (IEC)' };
      const valor = k => (semIva(k) / 1e8).toLocaleString('pt-PT', { minimumFractionDigits: 4, maximumFractionDigits: 4 });
      return h('div', { class: 'note' }, `Há valores de Lei mais recentes, de ${dataPt(MOD.tabela.inicio)} (sem IVA):`,
        difs.map(x => h('div', {}, `· ${nomes[x.qual]}: tem ${valor(x.k)} ${x.qual === 'iec_eur_kwh' ? '€/kWh' : unidCobranca(x.k)}, e a Lei diz ${valor(x.novo)}.`)));
    }

    function renderLista(v) {
      const locais = h('div', { class: 'panel' }); v.append(locais);
      const ts = S.tarifarios, ocupado = V.aGravar;
      add(locais, h('div', { class: 'row between' }, h('h3', {}, 'Os meus tarifários'),
        ts.length ? h('button', { class: 'btn pri', disabled: ts.length >= MAX_TARIFARIOS || ocupado, onclick: () => abrirPassos(null) }, 'Novo tarifário') : null));
      if (V.erro) add(locais, h('div', { class: 'verdict err' }, V.erro));
      if (T.recusado != null && !ts.length) add(locais, h('div', { class: 'verdict off' }, 'Os tarifários gravados são de um formato anterior, que já não se lê. Configure de novo o seu tarifário atual.'));
      if (ocupado) add(locais, Pu.carregar('A gravar…'));
      if (!ts.length) {
        add(locais, h('div', { class: 'empty' }, h('big', {}, 'Configure o seu tarifário atual!'),
          h('p', { class: 'sub' }, 'Com os preços da sua fatura, os kWh passam a euros, e há um aviso quando outro tarifário sai mais barato. São poucos passos curtos; tenha a fatura à mão.'),
          h('button', { class: 'btn pri', onclick: () => abrirPassos(null) }, 'Começar')));
      } else {
        if (!atualDe('consumo')) add(locais, h('div', { class: 'verdict err' }, 'Nenhum tarifário está marcado como atual na energia consumida: não é possível mostrar euros.'));
        if (M.exporta && !atualDe('excedente')) add(locais, h('div', { class: 'verdict off' }, 'Nenhum tarifário está marcado como atual na energia injetada: as contas fazem-se como se não a vendesse.'));
        add(locais, avisoDaLei());
        add(locais, h('div', { class: 'cards' }, ts.map((t, i) => h('div', { class: 'card' + (t.atual_consumo || t.atual_excedente ? ' isatual' : '') }, resumo(t),
          V.confirm === i ? confirmar('Apagar este tarifário?', () => { ts.splice(i, 1); V.confirm = null; salvar(); }) :
            h('div', { class: 'row' },
              h('button', { class: 'btn sm', title: 'Subir', 'aria-label': 'Subir na lista', disabled: i === 0 || ocupado, onclick: () => { ts.splice(i - 1, 0, ts.splice(i, 1)[0]); salvar(); } }, '↑'),
              h('button', { class: 'btn sm', title: 'Descer', 'aria-label': 'Descer na lista', disabled: i === ts.length - 1 || ocupado, onclick: () => { ts.splice(i + 1, 0, ts.splice(i, 1)[0]); salvar(); } }, '↓'),
              h('button', { class: 'btn sm', disabled: ocupado, onclick: () => abrirPassos(i) }, 'Editar'),
              botaoAtual(t, () => { marcarAtual(t); salvar(); }),
              h('button', { class: 'btn sm', disabled: ts.length >= MAX_TARIFARIOS || ocupado, onclick: () => { const k = clone(t); k.atual_consumo = k.atual_excedente = false; k.nome = D.nomeQueCabe(k.nome, ' (cópia)'); k.data = hoje(); ts.splice(i + 1, 0, k); salvar(); } }, 'Copiar'),
              h('button', { class: 'btn sm danger', disabled: ocupado, onclick: () => { V.confirm = i; render(); } }, 'Apagar'))))));
        if (ts.length >= MAX_TARIFARIOS) add(locais, h('p', { class: 'note' }, `A lista está cheia, com ${MAX_TARIFARIOS} tarifários. Apague um para acrescentar outro.`));
      }
    }

    // ── os passos (criar e editar)
    // O Início só aparece ao criar; editar começa no Tarifário. Um de energia injetada salta a potência, a
    // energia e as taxas; um de consumida, a injetada. Os passos trabalham numa cópia do tarifário e do
    // cliente, e o Cancelar deita fora as duas.
    const PASSOS = ['Início', 'Tarifário', 'Potência', 'Energia consumida', 'Taxas', 'Energia injetada', 'Resumo'];
    const P_INICIO = 0, P_RESUMO = 6;
    const passoVisivel = (d, i, primeiro) => i >= primeiro && (i < 2 || i > 5 || (i < 5 ? !!(d.consumo && d.consumo.tipo === 'fixo') : !!d.excedente));
    const social = w => w.cli.cliente.tarifa_social === true;
    function abrirPassos(i) {
      const novo = i == null, cli = clone({ cliente: S.cliente, lei: S.lei }); let d;
      if (novo) { d = D.novoTarifario(MOD, atualDe('consumo') ? 'simples' : opcaoAtual(), CONTADOR.kva, cli.cliente.tarifa_social === true);
        porAtual(d, !atualDe('consumo')); }
      else d = clone(S.tarifarios[i]);
      if (d.nota == null) d.nota = ''; if (d.ligacao == null) d.ligacao = '';
      V.wiz = { i, d, cli, passo: novo ? P_INICIO : 1, familia: null, guarda: {} }; render();
    }
    const potDe = d => d.consumo.fixo.potencias[0], enDe = d => d.consumo.fixo.energias[0];
    const nomeSugerido = d => d.consumo && d.consumo.tipo === 'fixo' ? `Comercializador ${ROT[d.consumo.opcao].toLowerCase()}, ${fmtKva(potDe(d).kva)}` : 'Comercializador, energia injetada';
    // Passar de uma energia para a outra, sem perder o que já se escreveu em cada uma.
    function mudarEnergia(d, w, para) {
      const de = energiaDe(d), atual = ehAtual(d); if (de === para) return;
      w.guarda[de] = d[de]; delete d[de];
      d[para] = w.guarda[para] || (para === 'consumo' ? D.novoConsumo(MOD, opcaoAtual(), CONTADOR.kva, social(w)) : D.novoExcedente());
      porAtual(d, atual);
    }
    function semErros(p, erro) {
      const b = p.querySelector('input.bad'); if (!b) { erro.hidden = true; return true; }
      if (b.id === 'wz-ligacao') { erro.textContent = 'A hiperligação não é um endereço da internet. Copie-a do navegador, ou deixe vazio.'; erro.hidden = false; b.focus(); return false; }
      const n = p.querySelectorAll('input.bad').length; erro.textContent = `${n === 1 ? 'Há um valor' : 'Há ' + n + ' valores'} por corrigir, a vermelho. Escreva só algarismos e a vírgula; se não se aplica, escreva 0.`;
      erro.hidden = false; b.focus(); return false;
    }
    function renderPassos(v) {
      const w = V.wiz, d = w.d;
      const p = h('div', { class: 'panel' }), erro = h('div', { class: 'verdict err', hidden: true, role: 'alert' });
      const primeiro = w.i == null ? P_INICIO : 1, vis = PASSOS.map((_, i) => i).filter(i => passoVisivel(d, i, primeiro));
      if (!vis.includes(w.passo)) w.passo = vis.find(i => i > w.passo) ?? P_RESUMO;
      const k = vis.indexOf(w.passo);
      const ir = n => { if (n > w.passo && !semErros(p, erro)) return; w.passo = n; render(); };
      v.append(h('h3', {}, w.i == null ? 'Novo tarifário' : 'Editar tarifário'),
        h('div', { class: 'steps' }, vis.map((i, n) => h('button', { class: i === w.passo ? 'on' : '', onclick: () => ir(i) }, `${n + 1}. ${PASSOS[i]}`))), p);
      [passoInicio, passoTarifario, passoPotencia, passoEnergia, passoTaxas, passoExcedente, passoResumo][w.passo](p, d, w);
      add(p, erro, h('div', { class: 'navbtns' },
        h('button', { class: 'btn', onclick: () => { V.wiz = null; render(); } }, 'Cancelar'),
        h('div', { class: 'fim' }, k > 0 ? h('button', { class: 'btn', onclick: () => { w.passo = vis[k - 1]; render(); } }, 'Voltar') : null,
          w.passo < P_RESUMO ? h('button', { class: 'btn pri', onclick: () => ir(vis[k + 1]) }, w.passo === P_INICIO ? 'Começar' : 'Continuar') :
            h('button', { class: 'btn pri', disabled: w.i == null && S.tarifarios.length >= MAX_TARIFARIOS, onclick: () => { if (semErros(p, erro)) gravarPassos(); } }, 'Guardar'))));
    }
    function passoInicio(p) {
      add(p, h('div', { class: 'boasvindas' }, h('big', {}, 'Bem-vindo,'),
        h('p', {}, 'Aqui terá a oportunidade de introduzir os custos do seu tarifário atual de eletricidade.'),
        h('p', {}, 'Para tal, tenha consigo a sua fatura mais recente e siga os passos apresentados.'),
        h('p', {}, 'Perceber uma fatura de eletricidade em Portugal pode ser difícil, mas acredito que os próximos passos facilitarão o processo.'),
        h('p', {}, 'Para vídeos exemplificativos, aceda a pulso.fabiotec.pt.'),
        h('p', {}, h('b', {}, 'Boa sorte!'))));
    }
    const nomeOuSugerido = d => D.nomeQueCabe(d.nome) || D.nomeQueCabe(nomeSugerido(d));
    function passoTarifario(p, d, w) {
      const i = h('input', { type: 'text', id: 'wz-nome', maxlength: MAX_NOME, value: d.nome, placeholder: 'Este é o meu nome', style: 'width:100%;max-width:440px' }); i.oninput = () => { d.nome = i.value; };
      i.onblur = () => { const n = D.nomeQueCabe(i.value); if (n !== i.value) i.value = d.nome = n; };
      add(p, h('div', { class: 'qa' }, h('label', { class: 'q', for: 'wz-nome' }, 'Nome'), i));
      if (M.exporta || d.excedente) add(p, pergunta('De que energia é este tarifário?', [['consumo', 'Energia consumida'], ['excedente', 'Energia injetada']], energiaDe(d), x => mudarEnergia(d, w, x),
        'A energia consumida é a que compra à rede; a injetada é a que vende à rede. Cada uma tem o seu tarifário.'));
      if (d.consumo && d.consumo.tipo === 'fixo') add(p, pergunta('Qual é a opção tarifária?', OPCOES.map(o => [o, ROT[o]]), d.consumo.opcao, o => {
          const f = d.consumo.fixo; f.energias[0] = D.energiaNoutraOpcao(MOD, o, potDe(d).kva, social(w), f.energias[0]); d.consumo.opcao = o; },
          'Na fatura aparece como "Simples", "Bi-horário" ou "Tri-horário".'));
      if (podeSerAtual(d)) add(p, pergunta('É o seu tarifário atual?', SIMNAO, ehAtual(d), x => porAtual(d, x), ehAtual(d)
        ? (d.consumo ? 'É com este tarifário que se calculam os euros, e a opção tarifária dele passa a ser a que se mostra.' : 'É com este preço que se calcula o que rende a energia injetada.')
        : 'Fica na lista para comparar com o atual.'));
      if (d.consumo && d.consumo.tipo === 'fixo') add(p, pergunta('Tem tarifa social?', SIMNAO, w.cli.cliente.tarifa_social, x => temTarifaSocial(d, w, x),
          'Procure na fatura a expressão «Tarifa Social», ou um desconto sem explicação. ' + AVISO_CLIENTE), avisoDaTarifaSocial(d, w));
    }
    // A TAR que vem pré-preenchida, da tabela: muda com a potência e com a tarifa social, só onde o cliente não
    // escreveu outra (o valor ainda é o da tabela, ou zero).
    const daTabela = (k, ...valores) => !U(k.valor) || valores.some(v => v != null && U(k.valor) === U(v));
    function trocarTarDaTabela(d, deKva, deSocial, paraKva, paraSocial) {
      const pt = potDe(d), op = d.consumo.opcao, en = enDe(d);
      const nova = tarDaPotencia(MOD, paraKva, paraSocial) ?? tarDaPotencia(MOD, paraKva, false);
      if (nova != null && daTabela(pt.tar, tarDaPotencia(MOD, deKva, false), tarDaPotencia(MOD, deKva, true))) pt.tar.valor = nova;
      for (const pp of PERIODOS[op]) { const n = tarDaEnergia(MOD, paraKva, op, pp, paraSocial) ?? tarDaEnergia(MOD, paraKva, op, pp, false);
        if (n != null && daTabela(en[pp].tar, tarDaEnergia(MOD, deKva, op, pp, false), tarDaEnergia(MOD, deKva, op, pp, true))) en[pp].tar.valor = n; }
    }
    // Outra potência: larga a anterior, e o IVA da TAR passa ao dela. Acima do limite de potência do IVA reduzido no
    // consumo, o limite deixa de se aplicar a este tarifário (as contas põem-no a zero).
    function aplicarKva(d, w, k) {
      const e = potDe(d), antes = e.kva;
      e.tar.iva_pct = D.ivaDaTarDaPotencia(MOD, k);
      if (k <= MOD.tar_separada_ate_kva) e.separar_tar = true;
      e.kva = k; trocarTarDaTabela(d, antes, social(w), k, social(w));
    }
    function temTarifaSocial(d, w, sim) {
      const cl = w.cli.cliente, kva = potDe(d).kva, antes = cl.tarifa_social === true;
      cl.tarifa_social = sim; trocarTarDaTabela(d, kva, antes, kva, sim);
    }
    // Os preços que indicam uma tarifa social que o cliente não disse ter, numa potência que a pode ter: a TAR da
    // potência abaixo de 90 % da normal, ou o total da potência abaixo da própria TAR normal; e a TAR da energia
    // mais perto da social do que da normal. O total da energia não diz nada: o desconto confunde-se com a
    // diferença de preços entre comercializadores. Um preço por escrever (a zero) não conta.
    // parte: 'potencia' ou 'energia' olha só para essa; sem ela, para as duas.
    function indicaTarifaSocial(d, parte) {
      const e = potDe(d), en = enDe(d), op = d.consumo.opcao, n = tarDaPotencia(MOD, e.kva, false);
      if (tarDaPotencia(MOD, e.kva, true) == null || n == null) return false;
      const v = semIva(e.separar_tar ? e.tar : e.total);
      if (parte !== 'energia' && v && v < (e.separar_tar ? 0.9 : 1) * U(n)) return true;
      return parte !== 'potencia' && en.separar_tar && PERIODOS[op].some(pp => { const x = semIva(en[pp].tar), a = tarDaEnergia(MOD, e.kva, op, pp, false), b = tarDaEnergia(MOD, e.kva, op, pp, true);
        return x && a != null && b != null && Math.abs(x - U(b)) < Math.abs(x - U(a)); });
    }
    function avisoDaTarifaSocial(d, w, parte) {
      if (w.cli.cliente.tarifa_social === true || !indicaTarifaSocial(d, parte)) return null;
      return h('div', { class: 'verdict off' }, `Os preços que escreveu são mais baixos do que a tarifa de acesso às redes (TAR) normal: pode ter tarifa social. Confirme na fatura.`,
        h('div', { style: 'margin-top:12px' }, h('button', { type: 'button', class: 'btn sm', onclick: () => { temTarifaSocial(d, w, true); render(); } }, 'Tenho tarifa social')));
    }
    function notaDaTarDaPotencia(e, w, incluida) {
      const n = tarDaPotencia(MOD, e.kva, false), s = social(w) ? tarDaPotencia(MOD, e.kva, true) : null;
      if (n == null) return null;
      const valor = `${eurTab(s ?? n)} €/dia, sem IVA${s != null ? ', com tarifa social' : ''}`;
      return incluida ? `O preço indicado já inclui a tarifa de acesso às redes (TAR) definida pela ${ERSE}, que desde ${DESDE} é de ${valor}.`
        : `A tarifa de acesso às redes (TAR) definida pela ${ERSE} é de ${valor}, desde ${DESDE}.`;
    }
    function passoPotencia(p, d, w) {
      const e = potDe(d), ks = [e.tar, e.fornecedor, e.total];
      add(p, pergunta('Qual é a potência contratada?', ESCALOES.map(k => [k, k.toLocaleString('pt-PT') + (k === CONTADOR.kva ? ' ●' : '')]), e.kva, k => aplicarKva(d, w, k),
          `Em kVA. O contador tem ${fmtKva(CONTADOR.kva)} contratados (●); escolha a que paga na fatura ou simule com outra.`),
        pergunta('Na fatura, a tarifa de acesso às redes (TAR) da potência aparece numa linha à parte?', [[true, 'Sim, numa linha à parte'], [false, 'Não, apenas uma linha']], e.separar_tar, x => {
          e.separar_tar = x; if (x && !U(e.tar.valor)) e.tar.valor = tarDaPotencia(MOD, e.kva, social(w)) ?? tarDaPotencia(MOD, e.kva, false) ?? 0; }),
        pergunta('O IVA está incluído nos preços da potência?', SIMNAO, e.total.iva_incluido, x => ks.forEach(k => k.iva_incluido = x)),
        e.separar_tar ? [custo(TAR, e.tar, '€/dia', { negativo: true, nota: notaDaTarDaPotencia(e, w, false) }), custo('Comercializador', e.fornecedor, '€/dia')]
          : custo('Potência', e.total, '€/dia', { nota: notaDaTarDaPotencia(e, w, true) }),
        avisoDaTarifaSocial(d, w, 'potencia'));
    }
    const custosDaEnergia = (en, op) => PERIODOS[op].flatMap(pp => PARTES.map(k => en[pp][k]));
    function notaDaTarDaEnergia(d, w, pp, incluida) {
      const kva = potDe(d).kva, op = d.consumo.opcao, n = tarDaEnergia(MOD, kva, op, pp, false), s = social(w) ? tarDaEnergia(MOD, kva, op, pp, true) : null;
      if (n == null) return null;
      const valor = `${eurTab(s ?? n)} €/kWh, sem IVA${s != null ? ', com tarifa social' : ''}`;
      return incluida ? `O preço indicado já inclui a tarifa de acesso às redes (TAR) definida pela ${ERSE}, que desde ${DESDE} é de ${valor}.`
        : `A tarifa de acesso às redes (TAR) definida pela ${ERSE} é de ${valor}, desde ${DESDE}.`;
    }
    function passoEnergia(p, d, w) {
      const op = d.consumo.opcao, en = enDe(d), ks = custosDaEnergia(en, op), cl = w.cli.cliente, kva = potDe(d).kva;
      const temLimite = kva <= MOD.iva_reduzido_ate_kva, red = temLimite && cl.iva_reduzido_kwh_30dias > 0, lim = cl.iva_reduzido_kwh_30dias;
      add(p, pergunta('O IVA está incluído nos preços da energia?', SIMNAO, ks[0].iva_incluido, x => ks.forEach(k => k.iva_incluido = x)));
      if (temLimite) add(p, pergunta('Existe IVA diferenciado para o consumo?', SIMNAO, red, x => { cl.iva_reduzido_kwh_30dias = x ? MOD.iva_reduzido_kwh_30dias : 0; },
          'Na fatura, parte dos kWh paga uma taxa de IVA mais baixa, até um limite por cada 30 dias. ' + AVISO_CLIENTE),
        red ? pergunta('Qual é o limite?', [[200, 'Normal, 200 kWh'], [300, 'Família numerosa, 300 kWh'], ['outro', 'Outro']], [200, 300].includes(lim) && w.familia !== 'outro' ? lim : 'outro',
          x => { if (x === 'outro') { w.familia = 'outro'; } else { w.familia = null; cl.iva_reduzido_kwh_30dias = x; } }) : null,
        red && (w.familia === 'outro' || ![200, 300].includes(lim)) ? h('div', { class: 'field' }, h('span', {}, 'Limite, kWh por 30 dias'), numIn(cl, 'iva_reduzido_kwh_30dias')) : null);
      add(p, pergunta('Na fatura, a tarifa de acesso às redes (TAR) da energia aparece numa linha à parte?', [[true, 'Sim, numa linha à parte'], [false, 'Não, apenas uma linha']], en.separar_tar, x => {
          en.separar_tar = x; if (x) for (const pp of PERIODOS[op]) if (!U(en[pp].tar.valor)) en[pp].tar.valor = tarDaEnergia(MOD, kva, op, pp, social(w)) ?? tarDaEnergia(MOD, kva, op, pp, false) ?? 0; },
          'Se a fatura só diz que o preço "inclui as tarifas de acesso", responda "Não".'),
        h('h3', {}, `Os preços: ${ROT[op].toLowerCase()}, ${PERIODOS[op].length === 1 ? 'um preço para toda a energia' : 'um preço por período (' + PERIODOS[op].map(x => ROT[x].toLowerCase()).join(', ') + ')'}`));
      for (const pp of PERIODOS[op]) { const nome = op === 'simples' ? 'Energia' : ROT[pp];
        add(p, en.separar_tar ? h('div', { class: 'box' }, h('b', {}, nome), custo(TAR, en[pp].tar, '€/kWh', { reduzido: red, negativo: true, nota: notaDaTarDaEnergia(d, w, pp, false) }), custo('Comercializador', en[pp].fornecedor, '€/kWh', { reduzido: red })) :
          custo(nome, en[pp].total, '€/kWh', { reduzido: red, nota: notaDaTarDaEnergia(d, w, pp, true) })); }
      add(p, avisoDaTarifaSocial(d, w, 'energia'));
    }
    // As taxas. O que não se paga escreve-se a 0, e fica sem valor no ficheiro; a DGEG escolhe-se, porque depende
    // de o contrato ser de uma casa ou de uma empresa. A repartição é a do comercializador deste tarifário.
    function passoTaxas(p, d, w) {
      const cl = w.cli.cliente, lei = w.cli.lei, rep = d.consumo.reparticao_tarifa_social, red = potDe(d).kva <= MOD.iva_reduzido_ate_kva && cl.iva_reduzido_kwh_30dias > 0;
      const ks = [lei.dgeg, lei.iec_eur_kwh, rep.eur_kwh, rep.eur_dia, lei.cav].filter(Boolean), T_ = MOD.tabela;
      const mudarDgeg = q => {
        if (q === 'nao') { w.guardaDgeg = lei.dgeg || w.guardaDgeg; lei.dgeg = null; return; }
        const empresa = q === 'empresa', k = lei.dgeg || w.guardaDgeg || D.dgegDoModelo(MOD, empresa);
        if (daTabela(k, T_.dgeg_casa_ao_mes, T_.dgeg_empresa_ao_mes)) { const incluido = k.iva_incluido; Object.assign(k, D.dgegDoModelo(MOD, empresa)); k.iva_incluido = incluido; }
        cl.empresa = empresa; lei.dgeg = k;
      };
      add(p, h('p', { class: 'note' }, `Se não paga uma taxa, escreva 0. Estes dados são seus e valem para todos os tarifários, menos a repartição dos custos da Tarifa Social, que é de cada comercializador.`),
        notaDasTaxas(w.cli),
        pergunta('O IVA está incluído nos valores das taxas?', SIMNAO, ks[0].iva_incluido, x => ks.forEach(k => k.iva_incluido = x)),
        h('div', { class: 'box' }, h('b', {}, DGEG), pergunta(null, [['casa', 'Casa'], ['empresa', 'Empresa'], ['nao', 'Não pago']], !lei.dgeg ? 'nao' : cl.empresa ? 'empresa' : 'casa', mudarDgeg,
            'O valor é diferente num contrato de uma casa e no de uma empresa.'), lei.dgeg ? custo('Valor por mês', lei.dgeg, '€/mês') : null),
        h('div', { class: 'box' }, h('b', {}, 'Imposto especial de consumo (IEC)'), custo('Valor por kWh', lei.iec_eur_kwh, '€/kWh')),
        h('div', { class: 'box' }, h('b', {}, REPARTICAO), h('p', { class: 'note' }, 'Pode vir por kWh, por dia, ou das duas formas. Nem todas as faturas a mostram.'),
          custo('Por kWh', rep.eur_kwh, '€/kWh', { reduzido: red }), custo('Por dia', rep.eur_dia, '€/dia')),
        h('div', { class: 'box' }, h('b', {}, 'Contribuição audiovisual (CAV)'), pergunta('É paga mensalmente ou ao dia?', [['mes', 'Mensalmente'], ['dia', 'Ao dia']], lei.cav.cobranca, x => mudarCobranca(lei.cav, x)),
            custo(lei.cav.cobranca === 'dia' ? 'Valor por dia' : 'Valor por mês', lei.cav, unidCobranca(lei.cav))),
        pergunta('Assumir automaticamente os valores de Lei mais recentes?', SIMNAO, cl.assumir_valores_mais_recentes, x => cl.assumir_valores_mais_recentes = x,
          cl.assumir_valores_mais_recentes ? 'Quando existirem valores de Lei mais recentes, seja na tarifa de acesso às redes (TAR), na taxa da Direção-Geral de Energia e Geologia (DGEG), na contribuição audiovisual (CAV) ou no imposto especial de consumo (IEC), os introduzidos por si serão atualizados automaticamente. Esta regra aplica-se a todos os seus tarifários.'
            : 'Serão utilizados sempre os valores que introduziu. Quando existirem valores de Lei mais recentes, seja na tarifa de acesso às redes (TAR), na taxa da Direção-Geral de Energia e Geologia (DGEG), na contribuição audiovisual (CAV) ou no imposto especial de consumo (IEC), será apenas apresentada uma notificação.'));
    }
    function passoExcedente(p, d) {
      const x = d.excedente, k = x.fixo;
      if (!M.exporta) add(p, h('div', { class: 'verdict off' }, 'Não foi detetada energia enviada para a rede neste contador. Pode escrever o preço na mesma; entra nas contas quando houver exportação.'));
      add(p, h('p', { class: 'sub' }, 'O preço a que vende a energia que envia para a rede.'),
        pergunta('O preço da energia injetada já inclui IVA?', SIMNAO, k.iva_incluido, v => k.iva_incluido = v,
          (k.iva_incluido ? 'A receita sem IVA é o preço ÷ (1 + IVA); o IVA é a diferença.' : 'A receita é o preço × os kWh, sem IVA.') + ' O IVA da energia injetada é uma despesa sua, que o comercializador, dependendo do contrato, poderá entregar por si ao Estado.'),
        custo('Preço da energia injetada', k, '€/kWh', { ajuda: 'Num regime sem IVA, ponha o IVA a 0.' }));
    }
    const MAX_NOTA = 40;
    function passoResumo(p, d, w) {
      const tb = h('tbody'), cl = w.cli.cliente, lei = w.cli.lei, rep = d.consumo && d.consumo.reparticao_tarifa_social;
      const ivaTxt = (k, r) => (k.iva_incluido ? 'incluído, ' : '') + pct(k.iva_pct) + (r && 'iva_reduzido_pct' in k && k.iva_reduzido_pct !== k.iva_pct ? ` (reduzido ${pct(k.iva_reduzido_pct)})` : '');
      const lin = (nome, k, unid, r) => { if (!k || !U(k.valor)) return; tb.append(h('tr', {}, h('td', {}, nome), h('td', { class: 'r num' }, pr(U(k.valor)) + ' ' + unid), h('td', { class: 'r' }, ivaTxt(k, r)))); };
      const naoPaga = nome => tb.append(h('tr', {}, h('td', {}, nome), h('td', { class: 'r' }, 'Não pago'), h('td')));
      const grp = (n, sol) => tb.append(h('tr', { class: 'grp' + (sol ? ' sol' : '') }, h('td', { colspan: 3 }, n)));
      if (d.consumo && d.consumo.tipo === 'fixo') { const e = potDe(d), en = enDe(d), op = d.consumo.opcao, red = e.kva <= MOD.iva_reduzido_ate_kva && cl.iva_reduzido_kwh_30dias > 0;
        grp(`Potência, ${fmtKva(e.kva)}`);
        if (e.separar_tar) { lin(TAR, e.tar, '€/dia'); lin('Comercializador', e.fornecedor, '€/dia'); } else lin('Potência', e.total, '€/dia');
        grp('Energia' + (red ? `, IVA reduzido até ${cl.iva_reduzido_kwh_30dias} kWh por 30 dias` : ''));
        for (const pp of PERIODOS[op]) { const nm = op === 'simples' ? 'Energia' : ROT[pp];
          if (en.separar_tar) { lin(nm + ': tarifa de acesso às redes (TAR)', en[pp].tar, '€/kWh', red); lin(nm + ': comercializador', en[pp].fornecedor, '€/kWh', red); } else lin(nm, en[pp].total, '€/kWh', red); }
        grp('Taxas');
        const taxa = (nome, k, unid, r) => k && U(k.valor) ? lin(nome, k, unid, r) : naoPaga(nome);
        taxa(DGEG + (lei.dgeg ? cl.empresa ? ', de uma empresa' : ', de uma casa' : ''), lei.dgeg, '€/mês'); taxa('Imposto especial de consumo (IEC)', lei.iec_eur_kwh, '€/kWh');
        if (!U(rep.eur_kwh.valor) && !U(rep.eur_dia.valor)) naoPaga(REPARTICAO);
        lin(REPARTICAO + ', por kWh', rep.eur_kwh, '€/kWh', red); lin(REPARTICAO + ', por dia', rep.eur_dia, '€/dia');
        taxa('Contribuição audiovisual (CAV)', lei.cav, unidCobranca(lei.cav)); }
      if (d.excedente) { grp('Energia injetada', true); lin('Preço de venda', d.excedente.fixo, '€/kWh'); }
      const nota = h('input', { type: 'text', id: 'wz-nota', maxlength: MAX_NOTA, value: d.nota || '', style: 'width:100%;max-width:440px' }), conta = h('span', { class: 'note' }, `${(d.nota || '').length} de ${MAX_NOTA}`);
      nota.oninput = () => { d.nota = nota.value.slice(0, MAX_NOTA); conta.textContent = `${d.nota.length} de ${MAX_NOTA}`; };
      const lig = h('input', { type: 'text', inputmode: 'url', id: 'wz-ligacao', value: d.ligacao, placeholder: 'https://', style: 'width:100%;max-width:440px' });
      const verLig = () => { const u = D.lerLigacao(lig.value); lig.classList.toggle('bad', u == null); if (u != null) d.ligacao = u; }; lig.oninput = verLig;
      add(p, h('dl', { class: 'kv' }, h('dt', {}, 'Nome'), h('dd', {}, nomeOuSugerido(d)), d.consumo ? [h('dt', {}, 'Opção'), h('dd', {}, ROT[d.consumo.opcao])] : null,
          h('dt', {}, 'Atual'), h('dd', {}, ehAtual(d) ? 'Sim' : 'Não'),
          d.consumo ? [h('dt', {}, 'Tarifa social'), h('dd', {}, cl.tarifa_social == null ? 'Sem resposta' : cl.tarifa_social ? 'Sim' : 'Não')] : null),
        h('div', { class: 'tbl' }, h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'Custo'), h('th', { class: 'r' }, 'Preço'), h('th', { class: 'r' }, 'IVA'))), tb)),
        d.consumo && d.consumo.tipo === 'fixo' ? avisoDaTarifaSocial(d, w) : null,
        h('div', { class: 'field' }, h('span', {}, 'Nota (opcional)'), nota, conta),
        h('div', { class: 'field' }, h('span', {}, 'Hiperligação para o tarifário na internet (opcional)'), lig));
    }
    function gravarPassos() {
      const w = V.wiz, d = w.d; d.data = hoje(); d.nota = d.nota.trim(); d.nome = nomeOuSugerido(d);
      if (w.i == null) { if (S.tarifarios.length >= MAX_TARIFARIOS) return; S.tarifarios.push(d); } else S.tarifarios[w.i] = d;
      if (ehAtual(d)) marcarAtual(d);
      S.cliente = w.cli.cliente; S.lei = w.cli.lei;
      V.wiz = null; salvar();
    }

    function render() {
      uid = 0;
      Pu.troca(view, Pu.cabeca('Tarifários', 'Os preços da sua fatura'));
      if (V.wiz) renderPassos(view); else renderLista(view);
    }
    render();
  }
});
