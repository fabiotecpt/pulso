// O Contador: as características da ligação, como o Mostrador as apurou do contador, e a subscrição.
'use strict';
Pulso.seccao({
  id: 'contador', rotulo: 'Contador', icone: 'contador',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo;
    P.add(v, P.cabeca('Contador', 'As características da sua ligação à rede'));
    const PRINCIPAIS = [9004, 9002, 9003, 9006, 10007, 3006];
    const OUTROS = [9005, 9007, 9008, 22, 23, 11, 10004, 10014, 9010];
    const ns = [...PRINCIPAIS, ...OUTROS];
    await P.api.descrever(ns);
    const { v: x, inexistentes } = await P.api.estados(ns);
    const t = n => P.textoDe(n, x[n]);
    const cartao = (rot, valor, det, cls = '') => h('div', { class: 'mos ' + cls }, h('small', {}, rot), h('div', { class: 'v', style: 'font-size:1.3rem' }, valor), det ? h('div', { class: 'd' }, det) : null);
    const sub = P.subAtiva();
    P.add(v, h('div', { class: 'grelha' },
      cartao('Potência contratada', P.num(x[9004] / 1000, 2, 2) + ' kVA', 'a que o contador tem configurada'),
      cartao('Ligação', x[9002] === 'trifasico' ? 'Trifásica' : 'Monofásica', x[9002] === 'trifasico' ? 'três fases' : 'uma fase'),
      cartao('Exportação', x[9003] ? 'Ativa' : 'Desativa', x[9003] ? 'o contador conta a energia injetada' : 'o contador não conta energia injetada', x[9003] ? 'sol' : ''),
      cartao('Ciclo horário', t(9006), 'como se dividem os períodos ao longo da semana'),
      cartao('Opção tarifária', x[10007] == null ? 'Sem tarifário definido' : t(10007), x[10007] == null ? 'defina o atual nos Tarifários' : 'do seu tarifário atual'),
      cartao('Região', t(3006), 'a hora legal e as tarifas da região'),
      cartao('Subscrição', sub ? 'Ativa' : 'Inativa', P.subscricaoForcada() !== 'mostrador' ? 'forçada no PC (Configuração)'
        : sub && M.subscricaoAte ? 'válida até ' + new Date(Date.parse(M.subscricaoAte)).toLocaleDateString('pt-PT', { timeZone: P.fuso() }) : '', sub ? 'eur' : '')));
    P.add(v, h('details', { class: 'pormenor panel' }, h('summary', {}, 'Mais sobre o contador'),
      h('div', {}, h('dl', { class: 'kv' }, OUTROS.filter(n => !inexistentes.has(n) && P.descricao(n)).map(n => [h('dt', {}, P.descricao(n).rotulo), h('dd', {}, n === 9010 && x[n] ? P.horaLegal(Date.parse(x[n]), { dateStyle: 'medium', timeStyle: 'short' }) : t(n))])))));
  }
});
