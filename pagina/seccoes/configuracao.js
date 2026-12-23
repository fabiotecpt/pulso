// A configuração do produto: os parâmetros, montados a partir das linhas deles (o rótulo, a ajuda,
// a unidade, as casas, as opções e a restrição vêm do /api/configuracao), o tema, e o estado do
// produto. Gravar é um lote, tudo ou nada. O Mostrador reinicia se uma das alterações o pedir (o
// "reinicia" de cada dado); sem nenhuma dessas, aplica-as logo e a página relê-se.
// Só no PC: a escolha do mundo simulado pelo abrir.js e a subscrição forçada, para ensaiar.
'use strict';
Pulso.seccao({
  id: 'config', rotulo: 'Configuração', icone: 'config', fundo: true,
  async abrir(v) {
    const P = Pulso, h = P.h, add = P.add;
    add(v, P.cabeca('Configuração', 'O produto, o aspeto da página e os parâmetros'));

    // ── só no PC
    if (P.pc) {
      const sim = h('div', { class: 'panel', style: 'border-style:dashed' });
      const escolha = (rot, opcoes, atual, pick, nota) => h('div', { class: 'qa' }, h('p', { class: 'q' }, rot),
        h('div', { class: 'choice' }, opcoes.map(([k, l]) => h('button', { type: 'button', 'aria-pressed': String(atual === k), onclick: () => pick(k) }, l))), nota ? h('p', { class: 'note' }, nota) : null);
      add(sim, h('div', { class: 'row between' }, h('h3', {}, 'Só no PC: simular'), h('span', { class: 'tag ex' }, 'abrir.js')),
        escolha('O mundo do contador', P.pc.mundos.map(m => [m, P.nomeDoMundo(m)]), P.pc.mundo, m => P.mudarMundo(m),
          'A bancada é monofásica com exportação, e passa tal como está. Os outros três inventam as fases e tiram a exportação a partir dela: servem para ver a página, e não provam nada sobre esses contadores.'),
        escolha('O sentido', Object.entries(P.SENTIDOS), P.pc.sentido || 'mostrador', s => P.mudarSentido(s),
          'Força a ativa a importar ou a exportar, para ver os dois efeitos na página. A exportar, num trifásico, uma fase injeta e as outras consomem, e o "rende agora" calcula-se a 0,10 €/kWh. Sem exportação no mundo, a exportar não se aplica.'),
        escolha('A subscrição', [['mostrador', 'A do aparelho'], ['ativa', 'Ativa'], ['inativa', 'Inativa']], P.subscricaoForcada(), s => { P.guardar('sim.subscricao', s); P.reabrir(); },
          `Por omissão, a do aparelho (agora ${P.mundo.subscricao ? 'ativa' : 'inativa'}). Ativa ou inativa forçam-na só nesta página e neste browser, para ensaiar: no aparelho nada muda.`),
        escolha('Ver como num telemóvel', [['', 'Não'], ...P.TAMANHOS_DE_TELEMOVEL.map(t => [String(t[0]), `${t[2]}, ${t[0]} × ${t[1]}`])], String((P.telemovel() || [''])[0]),
          k => P.mudarTelemovel(P.TAMANHOS_DE_TELEMOVEL.find(t => String(t[0]) === k) || null),
          'A página abre dentro de uma moldura com a largura e a altura de um telemóvel, e porta-se como lá. Também se liga e desliga pelo ícone do telemóvel, na barra.'),
        h('p', { class: 'note' }, `O /api vai para ${P.pc.mostrador}.`));
      add(v, sim);
    }

    // ── o aspeto
    add(v, h('div', { class: 'panel' }, h('h3', {}, 'Aspeto'),
      h('div', { class: 'qa' }, h('p', { class: 'q' }, 'Tema da página'),
        h('div', { class: 'choice' }, P.TEMAS.map(([k, l]) => h('button', { type: 'button', 'aria-pressed': String(P.tema() === k), onclick: () => { P.mudarTema(k); P.reabrir(); } }, l))),
        h('p', { class: 'note' }, 'Automático segue o modo claro ou escuro do aparelho. Fica guardado neste browser, e cada aparelho tem o seu.'))));

    // ── o produto
    const prod = h('div', { class: 'panel' }, h('h3', {}, 'O produto'), P.carregar()); add(v, prod);
    const NP = [8001, 8005, 8016, 8019, 7006, 4013, 2004, 3001];
    P.api.descrever(NP).then(() => P.api.estados(NP)).then(({ v: x, inexistentes }) => {
      const dur = s => { if (s == null) return '—'; const d = Math.floor(s / 86400), hh = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60); return (d ? d + ' d ' : '') + hh + ' h ' + m + ' min'; };
      const ROTULOS = { 8019: 'RAM interna livre', 7006: 'Flash livre', 3001: 'Hora', 2004: 'Leitura do contador' };
      const linhas = NP.filter(n => !inexistentes.has(n) && P.descricao(n)).map(n => [h('dt', {}, ROTULOS[n] || P.descricao(n).rotulo),
        h('dd', {}, n === 8005 ? dur(typeof x[n] === 'number' ? x[n] / 1000 : null) : P.textoDe(n, x[n]))]);
      P.troca(prod, h('h3', {}, 'O produto'), h('dl', { class: 'kv' }, linhas));
    }).catch(e => P.troca(prod, h('h3', {}, 'O produto'), P.falha(e)));

    // ── os parâmetros
    const NOMES = { rede: 'Rede', relogio: 'Hora', sondagem_mundo: 'Contador', agregacao_energia: 'Energia', agregacao_eletrica: 'Potência e tensão',
      ota: 'Atualizações', ligacao_remota: 'Ligação remota', ecra: 'Ecrã', ambiente: 'Ambiente', dinheiro: 'Dinheiro', erse: 'Tarifas' };
    const params = h('div', { style: 'display:flex;flex-direction:column;gap:14px' }, P.carregar('A ler os parâmetros…')); add(v, params);
    let dados;
    try { dados = (await P.api.json('/api/configuracao?forma=descritiva&ocultar=1')).dados.filter(d => d.existe !== false); }
    catch (e) { P.troca(params, P.falha(e)); return; }

    const mudancas = new Map();       // número → valor novo, já na escala do dado
    const barra = h('div', { class: 'barra-gravar', hidden: true });
    const escala = d => Math.pow(10, d.decimais || 0);
    function campo(d) {
      const ro = d.alteravel === false, mudou = (valor, ok = true) => {
        if (!ok) { mudancas.set(d.numero, undefined); }
        else if (valor === d.valor || (d.ofuscado && valor === '')) mudancas.delete(d.numero);
        else mudancas.set(d.numero, valor);
        linha.classList.toggle('mudou', mudancas.has(d.numero)); atualizarBarra();
      };
      let el;
      if (d.tipo === 'opcao') {
        el = h('select', { disabled: ro }, (d.opcoes || []).map(o => h('option', { value: o.texto, selected: o.texto === d.valor ? true : null }, o.rotulo)));
        el.onchange = () => mudou(el.value);
      } else if (d.tipo === 'booleano') {
        el = h('select', { disabled: ro }, h('option', { value: '1', selected: d.valor ? true : null }, 'Sim'), h('option', { value: '0', selected: !d.valor ? true : null }, 'Não'));
        el.onchange = () => mudou(el.value === '1');
      } else if (d.tipo === 'inteiro') {
        const casas = d.decimais || 0, r = d.restricao || {};
        el = h('input', { type: 'text', inputmode: 'decimal', disabled: ro, value: d.valor == null ? '' : P.num(d.valor / escala(d), casas, casas).replace(/\s/g, '') });
        el.oninput = () => {
          const s = el.value.replace(/\./g, ',').replace(/[^0-9,]/g, ''); if (s !== el.value) el.value = s;
          const x = s === '' ? NaN : Math.round(Number(s.replace(',', '.')) * escala(d));
          const ok = isFinite(x) && (r.minimo == null || x >= r.minimo) && (r.maximo == null || x <= r.maximo);
          el.classList.toggle('bad', !ok); mudou(x, ok);
        };
      } else {
        const r = d.restricao || {};
        el = h('input', { type: d.ofuscado ? 'password' : 'text', disabled: ro, value: d.ofuscado ? '' : (d.valor ?? ''), placeholder: d.ofuscado ? 'sem alteração' : '', autocomplete: 'off' });
        el.oninput = () => {
          const n = el.value.length, ok = (d.ofuscado && n === 0) || ((r.comprimentoMinimo == null || n >= r.comprimentoMinimo) && (r.comprimentoMaximo == null || n <= r.comprimentoMaximo));
          el.classList.toggle('bad', !ok); mudou(el.value, ok);
        };
      }
      const r = d.restricao || {}, limites = d.tipo === 'inteiro' && (r.minimo != null || r.maximo != null)
        ? `De ${P.num(r.minimo / escala(d), d.decimais || 0)} a ${P.num(r.maximo / escala(d), d.decimais || 0)}${d.unidade ? ' ' + d.unidade : ''}.` : '';
      const linha = h('div', { class: 'param' }, h('label', { class: 'lbl' }, d.rotulo || d.nome, d.unidade && d.tipo === 'inteiro' ? h('span', { class: 'note' }, ' (' + d.unidade + ')') : null,
        d.ajuda || limites ? h('small', {}, [d.ajuda, limites].filter(Boolean).join(' ')) : null), el);
      return linha;
    }
    // Agrupados pela tarefa dona, pela ordem do bloco.
    const porTarefa = new Map();
    for (const d of dados.sort((a, b) => a.numero - b.numero)) { if (!porTarefa.has(d.tarefa)) porTarefa.set(d.tarefa, []); porTarefa.get(d.tarefa).push(d); }
    P.troca(params, [...porTarefa].map(([t, ds]) => h('details', { class: 'pormenor panel' }, h('summary', {}, NOMES[t] || t, h('span', { class: 'note', style: 'font-weight:400;margin-left:6px' }, `${ds.length} parâmetro${ds.length > 1 ? 's' : ''}`)),
      h('div', {}, ds.map(campo)))), barra);

    // Se o que está por gravar reinicia o aparelho: basta uma alteração que o peça.
    const porNumero = new Map(dados.map(d => [d.numero, d]));
    const reinicia = () => [...mudancas.keys()].some(n => (porNumero.get(n) || {}).reinicia !== false);
    function atualizarBarra() {
      const invalidos = [...mudancas.values()].filter(x => x === undefined).length, n = mudancas.size, r = reinicia();
      barra.hidden = n === 0;
      P.troca(barra, h('span', {}, invalidos ? `${invalidos} valor${invalidos > 1 ? 'es' : ''} por corrigir` : `${n} alteraç${n > 1 ? 'ões' : 'ão'} por gravar.${r ? ' Gravar reinicia o aparelho.' : ''}`),
        h('div', { class: 'row' }, h('button', { class: 'btn sm', onclick: () => P.reabrir() }, 'Desfazer'),
          h('button', { class: 'btn sm pri', disabled: !!invalidos, onclick: r ? confirmar : gravar }, r ? 'Gravar e reiniciar' : 'Gravar')));
    }
    function confirmar() {
      P.troca(barra, h('span', {}, 'Gravar obriga a reiniciar: são uns segundos sem resposta. Continuar?'),
        h('div', { class: 'row' }, h('button', { class: 'btn sm', onclick: atualizarBarra }, 'Cancelar'), h('button', { class: 'btn sm pri', onclick: gravar }, 'Sim, gravar')));
    }
    async function gravar() {
      const corpo = {}; for (const [n, x] of mudancas) corpo[n] = x;
      P.troca(barra, P.carregar('A gravar…'));
      // O tempo desde o arranque (tempoDesdeOArranqueMs, 8005) antes de gravar: o Monitor voltou quando ele
      // recomeça e a API responde (um 503, ainda a arrancar, conta como não ter voltado). Uma resposta antes
      // do reinício traz o tempo a crescer, e não recarrega a página.
      const TEMPO = 8005, ESPERA_S = 180;
      let antes = null;
      try { antes = (await P.api.estados([TEMPO])).v[TEMPO] ?? null; } catch (e) { /* sem o tempo, basta a resposta */ }
      let resposta = {};
      try { resposta = JSON.parse(await P.api.post('/api/configuracao', JSON.stringify(corpo)) || '{}'); }
      catch (e) { P.troca(barra, h('span', {}, 'A gravação foi recusada: ' + e.message), h('button', { class: 'btn sm', onclick: atualizarBarra }, 'Voltar')); return; }
      // Sem reinício, o aparelho já as aplicou: a página relê-se, com os valores novos.
      if (resposta.reinicia === false) { await P.lerMundo().catch(() => {}); P.reabrir(); return; }
      esperar();
      // A contagem decrescente; no fim, a pergunta para tentar outra vez.
      function esperar() {
        const t0 = Date.now(), texto = h('span', {});
        P.troca(barra, h('div', { class: 'carregar' }, texto));
        const contar = () => {
          const falta = Math.max(0, ESPERA_S - Math.floor((Date.now() - t0) / 1000));
          texto.textContent = `Gravado. A reiniciar… ${Math.floor(falta / 60)}:${String(falta % 60).padStart(2, '0')}`;
        };
        contar();
        const relogio = setInterval(contar, 1000);
        const tentar = async () => {
          if (!barra.isConnected) { clearInterval(relogio); return; }
          try {
            const agora = (await P.api.estados([TEMPO])).v[TEMPO];
            if (agora != null && (antes == null || agora < antes)) { clearInterval(relogio); location.reload(); return; }
          } catch (e) { /* ainda não voltou */ }
          if (Date.now() - t0 < ESPERA_S * 1000) { setTimeout(tentar, 2000); return; }
          clearInterval(relogio);
          P.troca(barra, h('span', {}, 'Está a demorar mais do que o costume.'), h('button', { class: 'btn sm pri', onclick: esperar }, 'Tentar outra vez'));
        };
        setTimeout(tentar, 2000);
      }
    }
  }
});
