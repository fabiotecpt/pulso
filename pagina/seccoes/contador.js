// O Contador: só o que é do contador, como o Mostrador o apurou, numa lista de texto (o nome à
// esquerda, o valor à direita), num cartão só e em grupos separados por um traço fino: a ligação, os
// períodos, os totais e quando se apurou. Uma linha que não existe no mundo em vigor (a energia
// exportada sem exportação) não se mostra.
'use strict';
Pulso.seccao({
  id: 'contador', rotulo: 'Contador', icone: 'contador',
  async abrir(v) {
    const P = Pulso, h = P.h;
    const GRUPOS = [
      [[9004, 'Potência contratada'], [9002, 'Ligação'], [9003, 'Exportação'], [3006, 'Região'], [9008, 'Versão HAN']],
      [[9006, 'Ciclo horário'], [9007, 'Número de períodos'], [9005, 'Calendário ativo'], [11, 'Período do contador'], [10004, 'Período ERSE']],
      [[22, 'Energia importada'], [23, 'Energia exportada']],
      [[9010, 'Apurado']]];
    const ns = GRUPOS.flat().map(([n]) => n);
    await P.api.descrever(ns);
    const { v: x, inexistentes } = await P.api.estados(ns);
    const valor = n => {
      const y = x[n];
      if (y == null) return '—';
      switch (n) {
        case 9004: return P.num(y / 1000, 2, 2) + ' kVA';
        case 9002: return y === 'trifasico' ? 'Trifásica' : 'Monofásica';
        case 9003: return y ? 'Ativa' : 'Desativa';
        case 9005: return String(y).trim();
        case 22: case 23: return P.kwh(y) + ' kWh';
        case 9010: return P.horaLegal(Date.parse(y), { dateStyle: 'medium', timeStyle: 'short' });
        default: return P.textoDe(n, y);
      }
    };
    const grupos = GRUPOS.map(g => g.filter(([n]) => !inexistentes.has(n))).filter(g => g.length);
    P.add(v, h('div', { class: 'cartao lista' },
      P.cabeca('Contador', 'As características da sua ligação à rede'),
      grupos.map(g => [h('hr'), g.map(([n, rot]) => h('div', { class: 'linha' }, h('small', {}, rot), h('span', {}, valor(n))))])));
  }
});
