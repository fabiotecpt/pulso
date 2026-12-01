// O Armazenamento: o que o Mostrador guarda na flash dele (o espaço e os meses de cada registo),
// e a cópia de segurança automática dos dados, que vem com a subscrição (ainda por fazer).
'use strict';
Pulso.seccao({
  id: 'armazenamento', rotulo: 'Armazenamento', icone: 'armazenamento',
  async abrir(v) {
    const P = Pulso, h = P.h, M = P.mundo;
    P.add(v, P.cabeca('Armazenamento', 'Os registos que o Mostrador guarda'));
    // Os registos de cada família: [o rótulo, os meses, o mês mais antigo]; num trifásico, as famílias trifásicas.
    const FAMILIAS = M.tri
      ? [['Energia', 7012, 7013], ['Tensão e potência', 7016, 7017], ['Extremos', 7020, 7021], ['Ambiente', 7058, 7059]]
      : [['Energia', 7010, 7011], ['Tensão e potência', 7014, 7015], ['Extremos', 7018, 7019], ['Ambiente', 7058, 7059]];
    const ns = [7004, 7005, 7006, 7001, ...FAMILIAS.flatMap(f => f.slice(1))];
    await P.api.descrever(ns);
    const { v: x } = await P.api.estados(ns);
    const mb = b => b == null ? '—' : P.num(b / 1048576, 1);
    const mes = iso => iso ? new Date(Date.parse(iso)).toLocaleDateString('pt-PT', { month: 'long', year: 'numeric', timeZone: 'UTC' }) : '—';
    const usado = x[7004] != null && x[7005] != null ? (x[7004] - x[7005]) / x[7004] : null;
    P.add(v, h('div', { class: 'panel' },
      h('div', { class: 'row between' }, h('h3', {}, 'Espaço na flash'), h('span', { class: 'note' }, P.textoDe(7001, x[7001]))),
      h('div', { class: 'repartida', style: 'height:12px;border-radius:6px' }, h('span', { style: `flex:${usado || 0};background:var(--accent)` }), h('span', { style: `flex:${1 - (usado || 0)}` })),
      h('p', { class: 'note' }, `${mb(x[7005])} MB livres de ${mb(x[7004])} MB (${P.textoDe(7006, x[7006])}). Quando o espaço acaba, o Mostrador apaga os meses mais antigos.`)));
    P.add(v, h('div', { class: 'panel' }, h('h3', {}, 'Os registos'),
      h('div', { class: 'tbl' }, h('table', {},
        h('thead', {}, h('tr', {}, h('th', {}, 'Registo'), h('th', { class: 'r' }, 'Meses'), h('th', {}, 'Desde'))),
        h('tbody', {}, FAMILIAS.map(([rot, nMeses, nDesde]) => h('tr', {}, h('td', {}, rot), h('td', { class: 'r' }, x[nMeses] ?? '—'), h('td', {}, mes(x[nDesde])))))))));
    // A cópia de segurança: com a subscrição, os ficheiros copiam-se sozinhos para fora de casa.
    const ativa = P.subAtiva();
    P.add(v, h('div', { class: 'panel' },
      h('div', { class: 'row between' }, h('h3', {}, 'Cópia de segurança automática'), P.marcaDaSubscricao()),
      h('p', { class: 'texto' }, ativa
        ? 'A cópia de segurança automática dos registos chega numa próxima versão do Mostrador, e fica incluída na sua subscrição.'
        : 'Com a subscrição, os registos do Mostrador vão ter uma cópia de segurança automática fora de casa: se o Mostrador se avariar, os dados não se perdem.')));
  }
});
