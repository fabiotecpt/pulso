// O disjuntor do contador (o ICP), simulado sobre os registos: quantas vezes cortaria a luz em cada
// potência contratada. A curva é a do firmware (Tdisp = Q / (S / limite − k), só acima de k × limite),
// corrida sobre as médias de 1 min; num trifásico, no total e em cada fase, que tem um terço da potência.
//
// Conta também os cortes que aconteceram mesmo: as médias param (o Mostrador ficou sem luz) num intervalo
// de 5 min cuja máxima passou k × a contratada. O firmware grava essa máxima durante o excesso, antes de
// a luz cair. O corte entra na potência contratada e nas mais baixas.
//
// PROVISÓRIO: em JavaScript, até o motor elétrico correr no browser em WebAssembly (a página, nas gerais).
'use strict';
Pulso.disjuntor = (() => {
  // dia(utc) diz o dia legal de um instante. Devolve um simulador a que se dão os registos por ordem, aos blocos.
  function criar({ tri, contratada, escaloes, q = 50, k = tri ? 1.3 : 1.2, maximaPorFase = 0, dia = utc => Math.floor(utc / 86400) }) {
    const SERIES = tri ? 4 : 1;   // o total e, num trifásico, as fases
    const limite = (va, s) => s ? Math.max(va / 3, maximaPorFase / k) : va;
    const linhas = escaloes.map(va => ({ va, cortes: new Array(SERIES).fill(0), dias: Array.from({ length: SERIES }, () => new Set()),
      limites: Array.from({ length: SERIES }, (_, s) => limite(va, s)), tempo: new Float64Array(SERIES), ultimo: new Float64Array(SERIES).fill(-Infinity) }));
    const cortar = (l, s, utc) => { l.cortes[s]++; l.dias[s].add(dia(utc)); l.ultimo[s] = utc; };
    const limitesReais = Array.from({ length: SERIES }, (_, s) => limite(contratada, s));
    let conhecidos = 0, anterior = null;

    // minutos e extremos: os registos do mesmo intervalo, com os que faltam a null (R.lerBloco).
    function somar(minutos, extremos) {
      const maximas = new Map(extremos.map(e => [e.utc, tri ? [e.smaxTotal, ...e.smax] : [e.smaxTotal]]));
      for (const r of minutos) {
        const fases = r.s.filter(x => x != null);
        if (!fases.length) {
          // O primeiro minuto em falta depois de um conhecido: foi o disjuntor?
          if (anterior === r.utc - 60) {
            const m = maximas.get(Math.floor(r.utc / 300) * 300);
            if (m) for (let s = 0; s < SERIES; s++) if (m[s] != null && m[s] > k * limitesReais[s])
              // se a simulação já cortou nos 5 min anteriores, é o mesmo corte
              for (const l of linhas) if (l.va <= contratada && r.utc - l.ultimo[s] > 300) cortar(l, s, r.utc);
          }
          continue;
        }
        conhecidos++;
        const seguido = anterior === r.utc - 60; anterior = r.utc;
        const valores = tri ? [fases.reduce((a, b) => a + b, 0), ...r.s] : [r.s[0]];
        for (const l of linhas) for (let s = 0; s < SERIES; s++) {
          const x = valores[s] == null ? 0 : valores[s] / l.limites[s];
          if (!seguido || x <= k) l.tempo[s] = 0;
          if (x <= k) continue;
          l.tempo[s] += 60;
          if (l.tempo[s] >= q / (x - k)) { l.tempo[s] = 0; cortar(l, s, r.utc); }
        }
      }
    }
    // Por potência, os cortes e os dias de cada série; e a mais baixa sem nenhum corte, se houver.
    function resultado() {
      const out = linhas.map(l => ({ va: l.va, cortes: l.cortes, dias: l.dias.map(d => d.size), total: l.cortes.reduce((a, b) => a + b, 0) }));
      return { linhas: out, recomendada: (out.find(l => !l.total) || {}).va ?? null, minutosConhecidos: conhecidos };
    }
    return { somar, resultado };
  }
  return { criar };
})();
