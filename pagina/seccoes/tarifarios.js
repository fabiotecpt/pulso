// Os tarifários: escrever e ver os locais e os remotos, à parte da comparação, que fica nos Custos.
// Vem do protótipo dos custos (os passos, o formato, as perguntas), agora sobre o Mostrador: os
// tarifários lêem-se do ficheiro dele e gravam-se pela rota do dinheiro, que valida antes de gravar.
'use strict';
Pulso.seccao({
  id: 'tarifarios', rotulo: 'Tarifários', icone: 'tarifarios',
  async abrir(view) {
    const Pu = Pulso, M = Pu.mundo, D = Pu.dinheiro, T = Pu.tarifarios, h = Pu.h, add = Pu.add;
    const { ESCALOES, OPCOES, PERIODOS, ROT, MAX_TARIFARIOS, clone, U, semIva, okNum, blocoEnergia, potenciaDoModelo, novoConsumo, novoExcedente, novoTarifario, TAR_POT_REDUZIDA_ATE_KVA } = D;
    const { kva: fmtKva, pr, pct, data: dataPt } = T.fmt;
    await D.preparar();   // o preço sem IVA e a leitura dos preços são os da placa
    const MODELO = D.modeloDeFabrica(M.regiao);
    const CONTADOR = { kva: M.kva || 6.9 };
    const opcaoAtual = () => M.opcao || 'tri_horario';
    const V = { confirm: null, wiz: null, erro: null, aGravar: false };
    let S = null;

    add(view, Pu.carregar('A ler os tarifários do Monitor…'));
    await T.carregar(true);
    S = { tarifarios: clone(T.local.tarifarios) };

    const atualDe = parte => S.tarifarios.find(t => t['atual_' + parte] && t[parte]);
    const hoje = () => { const p = Pu.hora.partes(Pu.agoraUtc()); return `${p.ano}-${String(p.mes).padStart(2, '0')}-${String(p.dia).padStart(2, '0')}`; };
    // Grava a lista inteira no Mostrador; com erro, mostra-o e volta ao que lá está.
    async function salvar() {
      V.aGravar = true; V.erro = null; render();
      try { await T.gravar(S.tarifarios); S = { tarifarios: clone(T.local.tarifarios) }; }
      catch (e) { V.erro = 'O Monitor recusou a gravação: ' + e.message; await T.carregar(true); S = { tarifarios: clone(T.local.tarifarios) }; }
      V.aGravar = false; render();
    }

    // ── peças dos passos (do protótipo)
    let uid = 0; const nid = p => (p || 'f') + (++uid);
    const fmtIn = v => okNum(v) ? String(v).replace('.', ',') : '';
    // Números: só algarismos e uma vírgula; o ponto escrito passa a vírgula; nada de sinal menos.
    function numIn(obj, key, cls = 'n', onset, aoSair) {
      const i = h('input', { type: 'text', inputmode: 'decimal', class: cls, id: nid('n'), value: fmtIn(obj[key]), autocomplete: 'off' });
      const ver = () => { const s = i.value, v = s === '' || s === ',' ? NaN : Number(s.replace(',', '.')); const ok = okNum(v);
        i.classList.toggle('bad', !ok); if (ok) i.removeAttribute('aria-invalid'); else i.setAttribute('aria-invalid', 'true');
        if (ok && obj[key] !== v) { obj[key] = v; onset && onset(v); } return ok; };
      i.addEventListener('input', () => { let s = i.value.replace(/\./g, ',').replace(/[^0-9,]/g, ''); const k = s.indexOf(','); if (k >= 0) s = s.slice(0, k + 1) + s.slice(k + 1).replace(/,/g, '');
        if (s !== i.value) i.value = s; ver(); });
      i.addEventListener('blur', () => { let s = i.value; if (s === ',') s = ''; else { if (s.startsWith(',')) s = '0' + s; if (s.endsWith(',')) s = s.slice(0, -1); }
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
    function custo(rotulo, k, unid, { reduzido = false, ajuda } = {}) {
      return h('div', { class: 'cost' }, h('div', { class: 'lbl' }, rotulo, ajuda ? h('small', {}, ajuda) : null),
        h('div', { class: 'field' }, h('span', {}, `${unid}, ${k.iva_incluido ? 'com' : 'sem'} IVA`), numIn(k, 'valor')),
        h('div', { class: 'row', style: 'gap:8px;flex-wrap:nowrap' }, h('div', { class: 'field' }, h('span', {}, 'IVA %'), numIn(k, 'iva_pct', 'pct')),
          reduzido && 'iva_reduzido_pct' in k ? h('div', { class: 'field' }, h('span', {}, 'IVA reduzido %'), numIn(k, 'iva_reduzido_pct', 'pct')) : null));
    }
    function mudarCobranca(k, para) { if (k.cobranca === para) return; const v = Number(k.valor) || 0;
      k.valor = para === 'dia' ? Math.round(v * 12 / 365.25 * 1e4) / 1e4 : Math.round(v * 365.25 / 12 * 100) / 100; k.cobranca = para; }
    const unidCobranca = k => k.cobranca === 'dia' ? '€/dia' : '€/mês';

    // ── os resumos
    const precoPot = e => e.separar_tar ? semIva(e.tar) + semIva(e.fornecedor) : semIva(e.total);
    const ROT_TIPO = { fixo: 'Fixo', indexado: 'Indexado' };
    const ehExemplo = t => /exemplo/i.test(t.data || '');
    function resumoConsumo(t) {
      const cs = t.consumo;
      const cab = h('div', { class: 't' }, 'Energia consumida', t.atual_consumo ? h('span', { class: 'tag atual' }, 'Atual') : null, cs.depende_dos_dois ? h('span', { class: 'tag' }, 'Só em par') : null,
        cs.tipo !== 'fixo' ? h('span', { class: 'tag ex' }, ROT_TIPO[cs.tipo] || cs.tipo) : null);
      if (cs.tipo !== 'fixo') return h('div', { class: 'parte c' }, cab, h('p', { class: 'note' }, `${ROT_TIPO[cs.tipo] || cs.tipo}: o Monitor ainda não o calcula, por isso fica fora da comparação.`));
      const f = cs.fixo, en = f.energia_eur_kwh, pe = k => en.separar_tar ? semIva(k.tar) + semIva(k.fornecedor) : semIva(k.total);
      return h('div', { class: 'parte c' }, cab,
        h('div', { class: 'v' }, `${ROT[cs.opcao]} · ${fmtKva(f.potencia.kva)} · ${pr(precoPot(f.potencia))} €/dia`),
        h('div', { class: 'v' }, PERIODOS[cs.opcao].map(p => (cs.opcao === 'simples' ? '' : ROT[p] + ' ') + pr(pe(en[p]))).join(' · ') + ' €/kWh, sem IVA'));
    }
    function resumoExcedente(t) {
      const x = t.excedente;
      const cab = h('div', { class: 't' }, 'Energia injetada', t.atual_excedente ? h('span', { class: 'tag atual sol' }, 'Atual') : null, x.depende_dos_dois ? h('span', { class: 'tag' }, 'Só em par') : null,
        x.tipo !== 'fixo' ? h('span', { class: 'tag ex' }, ROT_TIPO[x.tipo] || x.tipo) : null);
      if (x.tipo !== 'fixo') return h('div', { class: 'parte x' }, cab, h('p', { class: 'note' }, `${ROT_TIPO[x.tipo] || x.tipo}: ainda não se calcula.`));
      return h('div', { class: 'parte x' }, cab, h('div', { class: 'v' }, `${pr(semIva(x.fixo))} €/kWh sem IVA · IVA ${pct(x.fixo.iva_pct)}`));
    }
    function resumo(t, remoto) {
      return [h('div', { class: 'row' }, remoto ? h('span', { class: 'tag subs' }, 'Remoto') : null, ehExemplo(t) ? h('span', { class: 'tag ex' }, 'Exemplo') : null),
        h('div', { class: 'nm' }, t.nome || '(sem nome)'),
        t.consumo ? resumoConsumo(t) : null, t.excedente && (M.exporta || t.atual_excedente) ? resumoExcedente(t) : null,
        t.nota ? h('p', { class: 'note' }, t.nota) : null,
        !remoto ? h('p', { class: 'note' }, /^\d{4}-/.test(t.data) ? 'Gravado a ' + dataPt(t.data) : ehExemplo(t) ? 'Exemplo' : 'Sem data: o relógio não estava acertado') : null];
    }
    // Os dois atuais marcam-se em separado. O atual do consumo dá a opção tarifária ao Mostrador (10007).
    function marcarAtual(t, parte) { S.tarifarios.forEach(x => x['atual_' + parte] = false); t['atual_' + parte] = true; }
    const podeSerAtual = (t, parte) => t[parte] && t[parte].tipo === 'fixo' && (parte === 'consumo' || M.exporta);
    const botoesAtual = (t, acao) => [
      podeSerAtual(t, 'consumo') && !t.atual_consumo ? h('button', { class: 'btn sm', onclick: () => acao('consumo') }, 'Atual na consumida') : null,
      podeSerAtual(t, 'excedente') && !t.atual_excedente ? h('button', { class: 'btn sm', onclick: () => acao('excedente') }, 'Atual na injetada') : null];
    const confirmar = (texto, sim, simRot = 'Apagar') => h('div', { class: 'confirm' }, h('span', {}, texto),
      h('button', { class: 'btn sm danger', onclick: sim }, simRot), h('button', { class: 'btn sm', onclick: () => { V.confirm = null; render(); } }, 'Cancelar'));
    // Um remoto marcado como atual passa para os locais (uma vez só): o servidor troca a lista dos remotos.
    function remotoComoAtual(t, parte) {
      let k = S.tarifarios.find(x => x.nome === t.nome);
      if (!k) { if (S.tarifarios.length >= MAX_TARIFARIOS) return; k = clone(t); delete k.regioes; k.data = hoje(); k.atual_consumo = k.atual_excedente = false; S.tarifarios.push(k); }
      marcarAtual(k, parte); salvar();
    }

    function renderLista(v) {
      const locais = h('div', { class: 'panel' }); v.append(locais);
      const ts = S.tarifarios, ocupado = V.aGravar;
      add(locais, h('div', { class: 'row between' }, h('h3', {}, 'Os seus tarifários'),
        ts.length ? h('button', { class: 'btn pri', disabled: ts.length >= MAX_TARIFARIOS || ocupado, onclick: () => abrirPassos(null) }, 'Novo tarifário') : null),
        ts.length ? h('p', { class: 'note' }, `Pode criar até ${MAX_TARIFARIOS} tarifários.`) : null);
      if (V.erro) add(locais, h('div', { class: 'verdict err' }, V.erro));
      if (ocupado) add(locais, Pu.carregar('A gravar no Monitor…'));
      if (!ts.length) {
        add(locais, h('div', { class: 'empty' }, h('big', {}, 'Configure o seu tarifário atual!'),
          h('p', { class: 'sub' }, 'Com os preços da sua fatura, o Monitor passa os kWh para euros e avisa quando outro tarifário sai mais barato. São poucos passos curtos; tenha a fatura à mão.'),
          h('button', { class: 'btn pri', onclick: () => abrirPassos(null) }, 'Começar')));
      } else {
        if (!atualDe('consumo')) add(locais, h('div', { class: 'verdict err' }, 'Nenhum tarifário está marcado como atual na energia consumida: o Monitor não consegue mostrar euros.'));
        if (M.exporta && !atualDe('excedente')) add(locais, h('div', { class: 'verdict off' }, 'Nenhum tarifário está marcado como atual na energia injetada: as contas fazem-se como se não a vendesse.'));
        add(locais, h('div', { class: 'cards' }, ts.map((t, i) => h('div', { class: 'card' + (t.atual_consumo || t.atual_excedente ? ' isatual' : '') }, resumo(t),
          V.confirm === i ? confirmar('Apagar este tarifário?', () => { ts.splice(i, 1); V.confirm = null; salvar(); }) :
            h('div', { class: 'row' },
              h('button', { class: 'btn sm', title: 'Subir', 'aria-label': 'Subir na lista', disabled: i === 0 || ocupado, onclick: () => { ts.splice(i - 1, 0, ts.splice(i, 1)[0]); salvar(); } }, '↑'),
              h('button', { class: 'btn sm', title: 'Descer', 'aria-label': 'Descer na lista', disabled: i === ts.length - 1 || ocupado, onclick: () => { ts.splice(i + 1, 0, ts.splice(i, 1)[0]); salvar(); } }, '↓'),
              h('button', { class: 'btn sm', disabled: ocupado, onclick: () => abrirPassos(i) }, 'Editar'),
              botoesAtual(t, parte => { marcarAtual(t, parte); salvar(); }),
              h('button', { class: 'btn sm', disabled: ts.length >= MAX_TARIFARIOS || ocupado, onclick: () => { const k = clone(t); k.atual_consumo = k.atual_excedente = false; k.nome += ' (cópia)'; k.data = hoje(); ts.splice(i + 1, 0, k); salvar(); } }, 'Copiar'),
              h('button', { class: 'btn sm danger', disabled: ocupado, onclick: () => { V.confirm = i; render(); } }, 'Apagar'))))));
        if (ts.length >= MAX_TARIFARIOS) add(locais, h('p', { class: 'note' }, 'A lista está cheia. Apague um tarifário para acrescentar outro.'));
      }
      const rem = h('div', { class: 'panel' }); v.append(rem);
      add(rem, h('div', { class: 'row between' }, h('h3', {}, 'Tarifários remotos'), h('span', { class: 'tag subs' }, 'Subscrição')),
        h('p', { class: 'note' }, 'Ofertas atualizadas de diferentes comercializadores no mercado. Necessita que o produto esteja ligado à internet e adicionado na sua conta em pulso.fabiotec.pt.'));
      if (!Pu.subAtiva()) {
        add(rem, h('div', { class: 'empty' }, h('big', {}, 'Compare com as ofertas do mercado'),
          h('p', { class: 'sub' }, 'Com a subscrição ativa, o Monitor recebe as ofertas dos comercializadores e compara-as com o seu consumo. Subscreva em pulso.fabiotec.pt.')));
        return;
      }
      const { bons, fora } = T.remotos;
      add(rem, bons.length ? h('div', { class: 'cards' }, bons.map(t => h('div', { class: 'card' }, resumo(t, true), h('div', { class: 'row' }, botoesAtual(t, parte => remotoComoAtual(t, parte)))))) :
        h('p', { class: 'sub' }, 'Ainda não chegaram ofertas do servidor.'),
        h('p', { class: 'note' }, 'Marcar um remoto como atual passa-o para os seus tarifários: o servidor troca a lista dos remotos, e o atual não pode desaparecer com ela.' + (fora ? ` Recebidos ${bons.length + fora}; ${fora === 1 ? 'um é' : fora + ' são'} de outra região e ficaram de fora.` : '')));
    }

    // ── os passos (criar e editar)
    // O Início só aparece ao criar; editar começa no Tarifário. Sem a parte do consumo saltam-se a potência,
    // a energia e as taxas; sem a do excedente, o excedente.
    const PASSOS = ['Início', 'Tarifário', 'Potência', 'Energia consumida', 'Taxas', 'Energia injetada', 'Resumo'];
    const P_INICIO = 0, P_RESUMO = 6;
    const passoVisivel = (d, i, primeiro) => i >= primeiro && (i < 2 || i > 5 || (i < 5 ? !!d.consumo : !!d.excedente));
    function abrirPassos(i) {
      const novo = i == null; let d;
      if (novo) { d = novoTarifario(MODELO, M.exporta ? ['consumo', 'excedente'] : ['consumo'], atualDe('consumo') ? 'simples' : opcaoAtual(), CONTADOR.kva);
        d.atual_consumo = !atualDe('consumo'); d.atual_excedente = M.exporta && !atualDe('excedente'); }
      else d = clone(S.tarifarios[i]);
      if (d.nota == null) d.nota = '';
      V.wiz = { i, d, passo: novo ? P_INICIO : 1, nomeAuto: novo, familia: null, kvaOutra: !!d.consumo && !ESCALOES.includes(d.consumo.fixo.potencia.kva), guardaC: null, guardaX: null }; render();
    }
    const nomeSugerido = d => d.consumo ? `Comercializador ${ROT[d.consumo.opcao].toLowerCase()}, ${fmtKva(d.consumo.fixo.potencia.kva)}` : 'Comercializador, energia injetada';
    function mudarPartes(d, w, qual) {
      const querC = qual !== 'excedente', querX = qual !== 'consumo';
      if (querC && !d.consumo) d.consumo = w.guardaC || novoConsumo(MODELO, opcaoAtual(), CONTADOR.kva);
      if (!querC && d.consumo) { w.guardaC = d.consumo; delete d.consumo; d.atual_consumo = false; }
      if (querX && !d.excedente) d.excedente = w.guardaX || novoExcedente(MODELO);
      if (!querX && d.excedente) { w.guardaX = d.excedente; delete d.excedente; d.atual_excedente = false; }
      if (!(d.consumo && d.excedente)) { if (d.consumo) d.consumo.depende_dos_dois = false; if (d.excedente) d.excedente.depende_dos_dois = false; }
    }
    function semErros(p, erro) {
      const b = p.querySelector('input.bad'); if (!b) { erro.hidden = true; return true; }
      const n = p.querySelectorAll('input.bad').length; erro.textContent = `${n === 1 ? 'Há um valor' : 'Há ' + n + ' valores'} por corrigir, a vermelho. Escreva só algarismos e a vírgula; se não se aplica, escreva 0.`;
      erro.hidden = false; b.focus(); return false;
    }
    function renderPassos(v) {
      const w = V.wiz, d = w.d; if (w.nomeAuto) d.nome = nomeSugerido(d);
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
    function passoTarifario(p, d, w) {
      if (M.exporta || d.excedente) {
        const id = nid('q'), tem = { consumo: !!d.consumo, excedente: !!d.excedente };
        const alterna = parte => { const c = parte === 'consumo' ? !tem.consumo : tem.consumo, x = parte === 'excedente' ? !tem.excedente : tem.excedente;
          if (!c && !x) return; mudarPartes(d, w, c && x ? 'ambas' : c ? 'consumo' : 'excedente'); render(); };
        add(p, h('div', { class: 'qa' }, h('p', { class: 'q', id }, 'O que inclui este tarifário?'),
          h('div', { class: 'choice', role: 'group', 'aria-labelledby': id }, [['consumo', 'Energia consumida'], ['excedente', 'Energia injetada']].map(([k, l]) =>
            h('button', { type: 'button', 'aria-pressed': String(tem[k]), onclick: () => alterna(k) }, l))),
          h('p', { class: 'note' }, 'A energia consumida é a que compra à rede; a injetada é a que vende à rede. Podem ser da mesma empresa ou de empresas diferentes.')));
      }
      if (d.consumo && d.excedente) {
        const nota = v => v ? 'Será avaliada de forma independente para obter a oferta mais barata.' : 'Será avaliada em conjunto com a outra componente para obter a oferta mais barata.';
        add(p, pergunta('A oferta da energia consumida é independente?', SIMNAO, !d.consumo.depende_dos_dois, v => d.consumo.depende_dos_dois = !v, nota(!d.consumo.depende_dos_dois)),
          pergunta('A oferta da energia injetada é independente?', SIMNAO, !d.excedente.depende_dos_dois, v => d.excedente.depende_dos_dois = !v, nota(!d.excedente.depende_dos_dois)));
      }
      if (d.consumo) add(p, pergunta('Qual é a opção tarifária?', OPCOES.map(o => [o, ROT[o]]), d.consumo.opcao, o => { d.consumo.opcao = o; d.consumo.fixo.energia_eur_kwh = blocoEnergia(o, MODELO, d.consumo.fixo.energia_eur_kwh); },
          'Na fatura aparece como "Simples", "Bi-horário" ou "Tri-horário".'),
        pergunta('É a quem compra a energia consumida hoje?', SIMNAO, d.atual_consumo, x => d.atual_consumo = x, d.atual_consumo ? 'O Monitor usa este tarifário para os euros, e a opção tarifária dele passa a ser a do Monitor.' : 'Fica na lista para comparar com o atual.'));
      if (d.excedente && M.exporta) add(p, pergunta('É a quem vende a energia injetada hoje?', SIMNAO, d.atual_excedente, x => d.atual_excedente = x));
      const i = h('input', { type: 'text', id: 'wz-nome', value: d.nome, style: 'width:100%;max-width:440px' }); i.oninput = () => { d.nome = i.value; w.nomeAuto = false; };
      add(p, h('div', { class: 'field' }, h('span', {}, 'Nome'), i), h('p', { class: 'note' }, 'Troque "Comercializador" pelo nome da empresa.'));
    }
    function aplicarKva(f, k) {
      const e = f.potencia, novo = potenciaDoModelo(MODELO, k), antigo = potenciaDoModelo(MODELO, e.kva);
      e.tar.iva_pct = novo.potencia.tar.iva_pct; e.fornecedor.iva_pct = e.total.iva_pct = novo.potencia.total.iva_pct;
      if (k <= TAR_POT_REDUZIDA_ATE_KVA) e.separar_tar = true;
      if (U(f.dgeg.valor) === U(antigo.dgeg.valor) && f.dgeg.cobranca === 'mes') f.dgeg.valor = novo.dgeg.valor;
      if (k > MODELO.iva_reduzido_ate_kva) f.iva_reduzido_kwh_30dias = 0;
      e.kva = k;
    }
    function passoPotencia(p, d, w) {
      const f = d.consumo.fixo, e = f.potencia, ks = [e.tar, e.fornecedor, e.total], alvo = { kva: e.kva };
      add(p, pergunta('Qual é a potência contratada?', [...ESCALOES.map(k => [k, k.toLocaleString('pt-PT') + (k === CONTADOR.kva ? ' ●' : '')]), ['outra', 'Outra']], w.kvaOutra ? 'outra' : e.kva, k => {
          if (k === 'outra') { w.kvaOutra = true; return; } w.kvaOutra = false; aplicarKva(f, k); },
        `Em kVA. O contador tem ${fmtKva(CONTADOR.kva)} contratados (●); escolha a que paga na fatura.`),
        w.kvaOutra ? h('div', { class: 'field' }, h('span', {}, 'Potência contratada, kVA'), numIn(alvo, 'kva', 'n', v => { if (v > 0) aplicarKva(f, v); }, () => render())) : null,
        pergunta('Na fatura, a tarifa de acesso às redes (TAR) da potência aparece numa linha à parte?', [[true, 'Sim, numa linha à parte'], [false, 'Não, apenas uma linha']], e.separar_tar, x => e.separar_tar = x),
        pergunta('O IVA está incluído nos preços da potência?', SIMNAO, e.total.iva_incluido, x => ks.forEach(k => k.iva_incluido = x)),
        e.separar_tar ? [custo('Tarifa de acesso às redes (TAR)', e.tar, '€/dia'), custo('Comercializador', e.fornecedor, '€/dia')] : custo('Potência', e.total, '€/dia'));
    }
    const custosDaEnergia = (en, op) => PERIODOS[op].flatMap(pp => [en[pp].tar, en[pp].fornecedor, en[pp].total]);
    function passoEnergia(p, d, w) {
      const f = d.consumo.fixo, op = d.consumo.opcao, en = f.energia_eur_kwh, ks = custosDaEnergia(en, op), red = f.iva_reduzido_kwh_30dias > 0, lim = f.iva_reduzido_kwh_30dias;
      add(p, pergunta('O IVA está incluído nos preços da energia?', SIMNAO, ks[0].iva_incluido, x => ks.forEach(k => k.iva_incluido = x)),
        pergunta('Existe IVA diferenciado para o consumo?', SIMNAO, red, x => { f.iva_reduzido_kwh_30dias = x ? MODELO.iva_reduzido_kwh_30dias : 0; },
          'Na fatura, parte dos kWh paga uma taxa de IVA mais baixa, até um limite por cada 30 dias.'),
        red ? pergunta('Qual é o limite?', [[200, 'Normal, 200 kWh'], [300, 'Família numerosa, 300 kWh'], ['outro', 'Outro']], [200, 300].includes(lim) && w.familia !== 'outro' ? lim : 'outro',
          x => { if (x === 'outro') { w.familia = 'outro'; } else { w.familia = null; f.iva_reduzido_kwh_30dias = x; } }) : null,
        red && (w.familia === 'outro' || ![200, 300].includes(lim)) ? h('div', { class: 'field' }, h('span', {}, 'Limite, kWh por 30 dias'), numIn(f, 'iva_reduzido_kwh_30dias')) : null,
        pergunta('Na fatura, a tarifa de acesso às redes (TAR) da energia aparece numa linha à parte?', [[true, 'Sim, numa linha à parte'], [false, 'Não, apenas uma linha']], en.separar_tar, x => en.separar_tar = x,
          'Se a fatura só diz que o preço "inclui as tarifas de acesso", responda "Não".'),
        h('h3', {}, `Os preços: ${ROT[op].toLowerCase()}, ${PERIODOS[op].length === 1 ? 'um preço para toda a energia' : 'um preço por período (' + PERIODOS[op].map(x => ROT[x].toLowerCase()).join(', ') + ')'}`));
      for (const pp of PERIODOS[op]) { const nome = op === 'simples' ? 'Energia' : ROT[pp];
        add(p, en.separar_tar ? h('div', { class: 'box' }, h('b', {}, nome), custo('Tarifa de acesso às redes (TAR)', en[pp].tar, '€/kWh', { reduzido: red }), custo('Comercializador', en[pp].fornecedor, '€/kWh', { reduzido: red })) :
          custo(nome, en[pp].total, '€/kWh', { reduzido: red })); }
    }
    function passoTaxas(p, d) {
      const f = d.consumo.fixo, red = f.iva_reduzido_kwh_30dias > 0, ts = f.tarifa_social_eur_kwh, td = f.tarifa_social_eur_dia, cav = f.cav, g = f.dgeg;
      const todas = [g, f.iec_eur_kwh, ts, td, cav];
      add(p, pergunta('O IVA está incluído nos valores das taxas?', SIMNAO, g.iva_incluido, x => todas.forEach(k => k.iva_incluido = x)),
        h('div', { class: 'box' }, h('b', {}, 'Taxa de exploração DGEG'),
          pergunta('É cobrada mensalmente ou ao dia?', [['mes', 'Mensalmente'], ['dia', 'Ao dia']], g.cobranca, x => mudarCobranca(g, x)),
          custo(g.cobranca === 'dia' ? 'Valor por dia' : 'Valor por mês', g, unidCobranca(g))),
        h('div', { class: 'box' }, h('b', {}, 'Imposto especial de consumo (IEC)'), h('p', { class: 'note' }, 'Se o IEC não aparece na sua fatura, está isento. Deixe a zero.'),
          custo('IEC', f.iec_eur_kwh, '€/kWh')),
        h('div', { class: 'box' }, h('b', {}, 'Repartição dos custos da Tarifa Social'), h('p', { class: 'note' }, 'Pode vir por kWh, por dia, ou das duas formas. Se estes custos não aparecem na sua fatura, é porque não os paga. Deixe a zero.'),
          custo('Por kWh', ts, '€/kWh', { reduzido: red }), custo('Por dia', td, '€/dia')),
        h('div', { class: 'box' }, h('b', {}, 'Contribuição audiovisual (CAV)'), h('p', { class: 'note' }, 'Se a CAV não aparece na sua fatura, está isento. Deixe a zero.'),
          pergunta('É paga mensalmente ou ao dia?', [['mes', 'Mensalmente'], ['dia', 'Ao dia']], cav.cobranca, x => mudarCobranca(cav, x)),
          custo(cav.cobranca === 'dia' ? 'Valor por dia' : 'Valor por mês', cav, unidCobranca(cav))));
    }
    function passoExcedente(p, d) {
      const x = d.excedente, k = x.fixo;
      if (!M.exporta) add(p, h('div', { class: 'verdict off' }, 'O Monitor não detetou energia enviada para a rede neste contador. Pode escrever o preço na mesma; entra nas contas quando houver exportação.'));
      add(p, h('p', { class: 'sub' }, 'O preço a que vende a energia que envia para a rede.'),
        pergunta('O preço da energia injetada já inclui IVA?', SIMNAO, k.iva_incluido, v => k.iva_incluido = v,
          (k.iva_incluido ? 'A receita sem IVA é o preço ÷ (1 + IVA); o IVA é a diferença.' : 'A receita é o preço × os kWh, sem IVA.') + ' O IVA da energia injetada é uma despesa sua, que o comercializador entrega por si.'),
        custo('Preço da energia injetada', k, '€/kWh', { ajuda: 'Num regime sem IVA, ponha o IVA a 0.' }));
    }
    const MAX_NOTA = 40;
    function passoResumo(p, d) {
      const tb = h('tbody');
      const ivaTxt = (k, r) => (k.iva_incluido ? 'incluído, ' : '') + pct(k.iva_pct) + (r && 'iva_reduzido_pct' in k && k.iva_reduzido_pct !== k.iva_pct ? ` (reduzido ${pct(k.iva_reduzido_pct)})` : '');
      const lin = (nome, k, unid, r) => { if (!U(k.valor)) return; tb.append(h('tr', {}, h('td', {}, nome), h('td', { class: 'r num' }, pr(U(k.valor)) + ' ' + unid), h('td', { class: 'r' }, ivaTxt(k, r)))); };
      const grp = (n, sol) => tb.append(h('tr', { class: 'grp' + (sol ? ' sol' : '') }, h('td', { colspan: 3 }, n)));
      if (d.consumo) { const f = d.consumo.fixo, en = f.energia_eur_kwh, red = f.iva_reduzido_kwh_30dias > 0, op = d.consumo.opcao;
        grp(`Potência, ${fmtKva(f.potencia.kva)}`);
        if (f.potencia.separar_tar) { lin('TAR', f.potencia.tar, '€/dia'); lin('Comercializador', f.potencia.fornecedor, '€/dia'); } else lin('Potência', f.potencia.total, '€/dia');
        grp('Energia' + (red ? `, IVA reduzido até ${f.iva_reduzido_kwh_30dias} kWh por 30 dias` : ''));
        for (const pp of PERIODOS[op]) { const nm = op === 'simples' ? 'Energia' : ROT[pp];
          if (en.separar_tar) { lin(nm + ': TAR', en[pp].tar, '€/kWh', red); lin(nm + ': comercializador', en[pp].fornecedor, '€/kWh', red); } else lin(nm, en[pp].total, '€/kWh', red); }
        grp('Taxas');
        lin('Taxa de exploração DGEG', f.dgeg, unidCobranca(f.dgeg)); lin('Imposto especial de consumo (IEC)', f.iec_eur_kwh, '€/kWh');
        lin('Tarifa Social, por kWh', f.tarifa_social_eur_kwh, '€/kWh', red); lin('Tarifa Social, por dia', f.tarifa_social_eur_dia, '€/dia');
        lin('Contribuição audiovisual (CAV)', f.cav, unidCobranca(f.cav)); }
      if (d.excedente) { grp('Energia injetada' + (d.excedente.depende_dos_dois ? ', só com a consumida deste tarifário' : ''), true); lin('Preço de venda', d.excedente.fixo, '€/kWh'); }
      const nota = h('input', { type: 'text', id: 'wz-nota', maxlength: MAX_NOTA, value: d.nota || '', style: 'width:100%;max-width:440px' }), conta = h('span', { class: 'note' }, `${(d.nota || '').length} de ${MAX_NOTA}`);
      nota.oninput = () => { d.nota = nota.value.slice(0, MAX_NOTA); conta.textContent = `${d.nota.length} de ${MAX_NOTA}`; };
      const atual = [d.atual_consumo ? 'na consumida' : null, d.atual_excedente ? 'na injetada' : null].filter(Boolean);
      add(p, h('dl', { class: 'kv' }, h('dt', {}, 'Nome'), h('dd', {}, d.nome), d.consumo ? [h('dt', {}, 'Opção'), h('dd', {}, ROT[d.consumo.opcao])] : null,
          h('dt', {}, 'Atual'), h('dd', {}, atual.length ? 'Sim, ' + atual.join(' e ') : 'Não')),
        h('div', { class: 'tbl' }, h('table', {}, h('thead', {}, h('tr', {}, h('th', {}, 'Custo'), h('th', { class: 'r' }, 'Preço'), h('th', { class: 'r' }, 'IVA'))), tb)),
        h('p', { class: 'note' }, 'Os custos a zero não aparecem. Depois de guardar, os euros deste tarifário veem-se nos Custos.'),
        h('div', { class: 'field' }, h('span', {}, 'Nota (opcional)'), nota, conta));
    }
    function gravarPassos() {
      const w = V.wiz, d = w.d; d.data = hoje(); d.nota = (d.nota || '').trim();
      if (w.i == null) { if (S.tarifarios.length >= MAX_TARIFARIOS) return; S.tarifarios.push(d); } else S.tarifarios[w.i] = d;
      if (d.atual_consumo) marcarAtual(d, 'consumo'); if (d.atual_excedente) marcarAtual(d, 'excedente');
      V.wiz = null; salvar();
    }

    function render() {
      uid = 0;
      Pu.troca(view, Pu.cabeca('Tarifários', 'Os preços da sua fatura, e as ofertas do mercado'));
      if (V.wiz) renderPassos(view); else renderLista(view);
    }
    render();
  }
});
