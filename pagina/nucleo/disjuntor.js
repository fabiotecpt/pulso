// O disjuntor do contador (o ICP), simulado sobre os registos: quantas vezes cortaria a luz em cada
// potência contratada. As regras (o limiar, se as fases contam, o limite por fase, a curva e o contador de
// tempo) são as do motor elétrico, o mesmo código da placa, em WebAssembly (icp_do_motor.js); aqui só se
// lhe dão os registos. Num trifásico, conta o total e, quando as fases contam, também cada uma.
//
// Conta o consumo; com o controlo da exportação ligado no contador, também a injeção, cada sentido com o
// seu contador de tempo, porque o contador vigia cada um em separado. A média gravada é do minuto inteiro,
// e num minuto com os dois sentidos fica abaixo do que se viveu: desfaz-se pelos segundos de cada sentido
// (os de importar estão no registo; os de injetar são os restantes).
//
// Um pico curto também se dilui na média. Por isso cada minuto julga-se uma segunda vez com a máxima dos
// 5 min dele, no mesmo sentido, durante o tempo que essa máxima pode ter durado sem passar da média:
// segundos × média / máxima.
//
// Conta também os cortes que aconteceram mesmo: as médias param (o Mostrador ficou sem luz) num intervalo
// de 5 min cuja máxima passou o limiar da contratada. O firmware grava essa máxima durante o excesso, antes
// de a luz cair. O corte entra na potência contratada e nas mais baixas.
'use strict';
Pulso.disjuntor = (() => {
  // icp: as funções do motor (Pulso.icpDoMotor()). k10 é a tolerância em décimas. dia(utc) diz o dia legal
  // de um instante. Devolve um simulador a que se dão os registos por ordem, aos blocos.
  function criar({ icp, tri, contratada, escaloes, q = 50, k10 = tri ? 13 : 12, spmf = 0, soASoma = true, somaAte = 6900,
    exportacao = false, dia = utc => Math.floor(utc / 86400) }) {
    const SERIES = tri ? 4 : 1, SENTIDOS = exportacao ? 2 : 1;   // o total e, num trifásico, as fases; o consumo e a injeção
    const total = Pulso.registos.totalDaAparente;
    // O limite de cada série numa potência; 0 quando a série não conta (as fases até 6,9 kVA, de fábrica).
    const fasesContam = va => tri && !!icp.icpControlaAsFases(va, soASoma ? 1 : 0, somaAte);
    const limite = (va, s) => !s ? va : fasesContam(va) ? icp.icpLimitePorFase(va, spmf, k10) : 0;
    let contador = 0;
    const linhas = escaloes.map(va => ({ va, fases: fasesContam(va), porFase: tri && fasesContam(va) ? limite(va, 1) : null,
      cortes: new Array(SERIES).fill(0), dias: Array.from({ length: SERIES }, () => new Set()), porSentido: new Array(SENTIDOS).fill(0),
      limites: Array.from({ length: SERIES }, (_, s) => limite(va, s)),
      contadores: Array.from({ length: SERIES }, () => Array.from({ length: SENTIDOS }, () => contador++)),
      ultimo: Array.from({ length: SERIES }, () => new Float64Array(SENTIDOS).fill(-Infinity)) }));
    for (const l of linhas) for (const cs of l.contadores) for (const c of cs) icp.icpReiniciar(c);
    const limiaresReais = Array.from({ length: SERIES }, (_, s) => { const x = limite(contratada, s); return x ? icp.icpLimiar(k10, x) : Infinity; });
    const cortar = (l, s, d, utc) => { l.cortes[s]++; l.dias[s].add(dia(utc)); l.porSentido[d]++; l.ultimo[s][d] = utc; icp.icpReiniciar(l.contadores[s][d]); };
    let conhecidos = 0, anterior = null;

    // O que o disjuntor viu num minuto, num sentido: a potência (VA) e durante quantos segundos.
    const visto = (x, d) => {
      if (!x) return [0, 60];
      const seg = d ? 60 - Math.min(60, x.seg) : Math.min(60, x.seg), media = d ? x.e : x.i;
      return seg ? [media * 60 / seg, seg] : [0, 60];
    };
    const maximasDe = x => !x ? [null, null] : [x.i, x.e];

    // minutos e extremos: os registos do mesmo intervalo, com os que faltam a null (R.lerBloco).
    function somar(minutos, extremos) {
      const maximas = new Map(extremos.map(e => [e.utc, (tri ? [e.smaxTotal, ...e.smax] : [e.smaxTotal]).map(maximasDe)]));
      for (const r of minutos) {
        const m = maximas.get(Math.floor(r.utc / 300) * 300), soma = total(r.s);
        if (!soma) {
          // O primeiro minuto em falta depois de um conhecido: foi o disjuntor?
          if (anterior === r.utc - 60 && m) for (let s = 0; s < SERIES; s++) for (let d = 0; d < SENTIDOS; d++) if (m[s][d] != null && m[s][d] > limiaresReais[s])
            // se a simulação já cortou nos 5 min anteriores, é o mesmo corte
            for (const l of linhas) if (l.va <= contratada && l.limites[s] && r.utc - l.ultimo[s][d] > 300) cortar(l, s, d, r.utc);
          continue;
        }
        conhecidos++;
        const seguido = anterior === r.utc - 60; anterior = r.utc;
        const series = (tri ? [soma, ...r.s] : [soma]).map(x => Array.from({ length: SENTIDOS }, (_, d) => visto(x, d)));
        const inicio = r.utc * 1000;
        for (const l of linhas) for (let s = 0; s < SERIES; s++) {
          const lim = l.limites[s]; if (!lim) continue;
          for (let d = 0; d < SENTIDOS; d++) {
            const c = l.contadores[s][d], [va, segundos] = series[s][d];
            if (!seguido) icp.icpReiniciar(c);
            // O contador de tempo anda desde a leitura anterior; corta se o disparo cair dentro deste minuto.
            const disparo = icp.icpAmostrar(c, inicio, va, q, k10, lim);
            if (disparo >= 0 && disparo <= inicio + segundos * 1000) { cortar(l, s, d, r.utc); continue; }
            const pico = m && m[s][d];
            const tPico = pico ? icp.icpTempoDeDisparoMs(q, k10, lim, pico) : -1;
            if (tPico >= 0 && segundos * Math.min(1, va / pico) * 1000 >= tPico) cortar(l, s, d, r.utc);
            // Deixou este sentido a meio do minuto: o contador de tempo recomeçou.
            else if (segundos < 60) icp.icpAmostrar(c, inicio + segundos * 1000, 0, q, k10, lim);
          }
        }
      }
    }
    // Por potência, os cortes e os dias de cada série, os cortes de cada sentido e o limite por fase; e a mais
    // baixa sem nenhum corte, se houver.
    function resultado() {
      const out = linhas.map(l => ({ va: l.va, fases: l.fases, porFase: l.porFase, cortes: l.cortes, dias: l.dias.map(d => d.size), porSentido: l.porSentido,
        total: l.cortes.reduce((a, b) => a + b, 0) }));
      return { linhas: out, recomendada: (out.find(l => !l.total) || {}).va ?? null, minutosConhecidos: conhecidos };
    }
    return { somar, resultado };
  }
  return { criar };
})();
