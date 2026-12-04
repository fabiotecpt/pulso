// O disjuntor do contador (o ICP), simulado sobre os registos: quantas vezes cortaria a luz em cada
// potência contratada. A curva é a do firmware (Tdisp = Q / (S / limite − k), só acima de k × limite),
// corrida sobre as médias de 1 min; num trifásico, no total e, acima de 6,9 kVA, também em cada fase, que
// tem um terço da potência.
//
// Conta a aparente importada. A média gravada é do minuto inteiro, e num minuto com os dois sentidos fica
// abaixo do que se viveu: desfaz-se pelos segundos em que se importou. Com o controlo da exportação ligado
// no contador, conta o maior dos dois sentidos.
//
// Um pico curto também se dilui na média. Por isso cada minuto julga-se uma segunda vez com a máxima dos
// 5 min dele, durante o tempo que essa máxima pode ter durado sem passar da média: 60 × média / máxima.
//
// Conta também os cortes que aconteceram mesmo: as médias param (o Mostrador ficou sem luz) num intervalo
// de 5 min cuja máxima passou k × a contratada. O firmware grava essa máxima durante o excesso, antes de
// a luz cair. O corte entra na potência contratada e nas mais baixas.
//
// PROVISÓRIO: em JavaScript, até o motor elétrico correr no browser em WebAssembly (a página, nas gerais).
'use strict';
Pulso.disjuntor = (() => {
  // dia(utc) diz o dia legal de um instante; fases(va), se o contador controla cada fase nessa potência.
  // Devolve um simulador a que se dão os registos por ordem, aos blocos.
  function criar({ tri, contratada, escaloes, q = 50, k = tri ? 1.3 : 1.2, maximaPorFase = 0, exportacao = false, fases = () => true, dia = utc => Math.floor(utc / 86400) }) {
    const SERIES = tri ? 4 : 1;   // o total e, num trifásico, as fases
    const total = Pulso.registos.totalDaAparente;
    // Sem limite, uma fase nunca corta.
    const limite = (va, s) => !s ? va : fases(va) ? Math.max(va / 3, maximaPorFase / k) : Infinity;
    const linhas = escaloes.map(va => ({ va, fases: tri && fases(va), cortes: new Array(SERIES).fill(0), dias: Array.from({ length: SERIES }, () => new Set()),
      limites: Array.from({ length: SERIES }, (_, s) => limite(va, s)), tempo: new Float64Array(SERIES), ultimo: new Float64Array(SERIES).fill(-Infinity) }));
    const cortar = (l, s, utc) => { l.cortes[s]++; l.dias[s].add(dia(utc)); l.ultimo[s] = utc; l.tempo[s] = 0; };
    const limitesReais = Array.from({ length: SERIES }, (_, s) => limite(contratada, s));
    let conhecidos = 0, anterior = null;

    // O que o disjuntor viu num minuto: a potência (VA) e durante quantos segundos. Uma fase só tem um
    // sentido de cada vez: com a exportação controlada, o que conta nela é a soma dos dois.
    const visto = (x, s) => !x ? [0, 60] : exportacao ? [s || !tri ? x.i + x.e : Math.max(x.i, x.e), 60] : x.seg ? [x.i * 60 / x.seg, x.seg] : [0, 60];
    const maximaDe = x => !x ? null : exportacao ? Math.max(x.i, x.e) : x.i;

    // minutos e extremos: os registos do mesmo intervalo, com os que faltam a null (R.lerBloco).
    function somar(minutos, extremos) {
      const maximas = new Map(extremos.map(e => [e.utc, (tri ? [e.smaxTotal, ...e.smax] : [e.smaxTotal]).map(maximaDe)]));
      for (const r of minutos) {
        const m = maximas.get(Math.floor(r.utc / 300) * 300), soma = total(r.s);
        if (!soma) {
          // O primeiro minuto em falta depois de um conhecido: foi o disjuntor?
          if (anterior === r.utc - 60 && m) for (let s = 0; s < SERIES; s++) if (m[s] != null && m[s] > k * limitesReais[s])
            // se a simulação já cortou nos 5 min anteriores, é o mesmo corte
            for (const l of linhas) if (l.va <= contratada && l.limites[s] < Infinity && r.utc - l.ultimo[s] > 300) cortar(l, s, r.utc);
          continue;
        }
        conhecidos++;
        const seguido = anterior === r.utc - 60; anterior = r.utc;
        const series = (tri ? [soma, ...r.s] : [soma]).map(visto);
        for (const l of linhas) for (let s = 0; s < SERIES; s++) {
          const [va, segundos] = series[s], x = va / l.limites[s], pico = m && m[s] != null ? m[s] / l.limites[s] : 0;
          if (!seguido || x <= k) l.tempo[s] = 0;
          if (x > k) l.tempo[s] += segundos;
          if (x > k && l.tempo[s] >= q / (x - k)) { cortar(l, s, r.utc); continue; }
          if (pico > k && segundos * Math.min(1, va / m[s]) >= q / (pico - k)) cortar(l, s, r.utc);
          else if (segundos < 60) l.tempo[s] = 0;   // deixou de importar a meio do minuto: o contador de tempo recomeçou
        }
      }
    }
    // Por potência, os cortes e os dias de cada série; e a mais baixa sem nenhum corte, se houver.
    function resultado() {
      const out = linhas.map(l => ({ va: l.va, fases: l.fases, cortes: l.cortes, dias: l.dias.map(d => d.size), total: l.cortes.reduce((a, b) => a + b, 0) }));
      return { linhas: out, recomendada: (out.find(l => !l.total) || {}).va ?? null, minutosConhecidos: conhecidos };
    }
    return { somar, resultado };
  }
  return { criar };
})();
