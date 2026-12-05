// Os registos da flash, lidos pelo /api/ler, e as contas que a página faz sobre eles.
// O formato de cada família está no armazenamento.h do firmware: big-endian, e o que não existe a 0xFF.
//
// PROVISÓRIO: a hora legal e a energia por período fazem-se aqui em JavaScript, até os motores
// correrem no browser em WebAssembly (a página, nas gerais). A energia por período confere-se
// com o que o Mostrador publica para hoje (conferirHoje), para se ver quando diverge.
'use strict';
(() => {
  const P = Pulso;
  const FAMILIAS = {
    energia:       { tam: 8,  passo: 300 },
    tri_energia:   { tam: 24, passo: 300 },
    mono_eletrico: { tam: 6,  passo: 60 },
    tri_eletrico:  { tam: 18, passo: 60 },
    mono_extremos: { tam: 8,  passo: 300 },
    tri_extremos:  { tam: 28, passo: 300 },
    ambiente:      { tam: 9,  passo: 900 }
  };
  const SEM16 = 0xFFFF, SEM32 = 0xFFFFFFFF;
  const u16 = (b, o) => (b[o] << 8) | b[o + 1];
  const u32 = (b, o) => ((b[o] << 24) >>> 0) + (b[o + 1] << 16) + (b[o + 2] << 8) + b[o + 3];
  const v16 = (b, o) => { const x = u16(b, o); return x === SEM16 ? null : x; };
  const v32 = (b, o) => { const x = u32(b, o); return x === SEM32 ? null : x; };
  const v8 = (b, o) => b[o] === 0xFF ? null : b[o];
  const tC = (b, o) => { const x = u16(b, o); return x === SEM16 ? null : x - 32768; };   // décimas de °C

  // A aparente de uma série vem em 4 B: 13 bits da importada, 13 da exportada e 6 dos segundos do minuto
  // a importar (os extremos não os têm). Cada potência é um código de 13 bits, com o passo a crescer com
  // ela: [primeiro código, VA, passo]. O formato está no motor_eletrico.h.
  const ESCALOES_DA_APARENTE = [[7800, 55000, 500], [7000, 15000, 50], [5000, 5000, 5], [0, 0, 1]];
  const vaDoCodigo = c => { const [c0, va, passo] = ESCALOES_DA_APARENTE.find(e => c >= e[0]); return va + (c - c0) * passo; };
  const vAp = (b, o) => { const x = u32(b, o); return x === SEM32 ? null : { i: vaDoCodigo(x >>> 19), e: vaDoCodigo((x >>> 6) & 0x1FFF), seg: x & 0x3F }; };

  // Um registo cru → um objeto. As tensões em décimas de V, a aparente em VA, a energia em Wh.
  const DESCODIFICAR = {
    energia: (b, o) => ({ ap: v32(b, o), am: v32(b, o + 4) }),
    tri_energia: (b, o) => ({ ap: [v32(b, o), v32(b, o + 4), v32(b, o + 8)], am: [v32(b, o + 12), v32(b, o + 16), v32(b, o + 20)] }),
    mono_eletrico: (b, o) => ({ v: [v16(b, o)], s: [vAp(b, o + 2)] }),
    tri_eletrico: (b, o) => ({ v: [v16(b, o), v16(b, o + 2), v16(b, o + 4)], s: [vAp(b, o + 6), vAp(b, o + 10), vAp(b, o + 14)] }),
    mono_extremos: (b, o) => ({ vmin: [v16(b, o)], vmax: [v16(b, o + 2)], smax: [vAp(b, o + 4)], smaxTotal: vAp(b, o + 4) }),
    tri_extremos: (b, o) => ({ vmin: [v16(b, o), v16(b, o + 4), v16(b, o + 8)], vmax: [v16(b, o + 2), v16(b, o + 6), v16(b, o + 10)],
      smax: [vAp(b, o + 12), vAp(b, o + 16), vAp(b, o + 20)], smaxTotal: vAp(b, o + 24) }),
    ambiente: (b, o) => ({ tmed: tC(b, o), tmin: tC(b, o + 2), tmax: tC(b, o + 4), hmed: v8(b, o + 6), hmin: v8(b, o + 7), hmax: v8(b, o + 8) })
  };
  const vazio = o => Object.values(o).every(x => x == null || (Array.isArray(x) && x.every(y => y == null)));

  // Os dias UTC já fechados guardam-se em memória: o passado não muda, e voltar atrás no gráfico não pede de novo.
  const cache = new Map();
  const DIA = 86400;
  // Um bloco de registos, sem o guardar: serve também para ler muitos meses e deitar fora.
  async function lerBloco(familia, desde, quantos) {
    const f = FAMILIAS[familia];
    const b = await P.api.binario(`/api/ler?familia=${familia}&desde=${desde}&quantos=${quantos}`);
    const n = Math.floor(b.length / f.tam), out = [];
    for (let i = 0; i < n; i++) { const r = DESCODIFICAR[familia](b, i * f.tam); r.utc = desde + i * f.passo; r.vazio = vazio(r); out.push(r); }
    return out;
  }
  // Os registos de [desde, ate), um por intervalo da família; os que faltam vêm com vazio = true.
  // aoLer recebe a fração já lida, de 0 a 1.
  async function ler(familia, desde, ate, aoLer = () => {}) {
    const f = FAMILIAS[familia], agora = P.agoraUtc();
    desde = Math.floor(desde / f.passo) * f.passo;
    const out = [];
    // Um intervalo longo pede-se aos blocos de 30 dias, sem guardar: um pedido por dia eram centenas.
    if (ate - desde > 32 * DIA) {
      for (let t = desde; t < Math.min(ate, agora); t += 30 * DIA) {
        const n = Math.min(30 * DIA, ate - t) / f.passo;
        for (const r of await lerBloco(familia, t, Math.min(65535, Math.ceil(n)))) if (r.utc < ate) out.push(r);
        aoLer(Math.min(1, (t + 30 * DIA - desde) / (ate - desde)));
      }
      return out;
    }
    for (let dia = Math.floor(desde / DIA) * DIA; dia < ate; dia += DIA) {
      const fechado = dia + DIA <= agora - 600, k = familia + '|' + dia;
      let regs = fechado ? cache.get(k) : null;
      if (!regs) {
        if (dia > agora) break;
        regs = await lerBloco(familia, dia, DIA / f.passo);
        if (fechado) cache.set(k, regs);
      }
      // o registo do intervalo em curso ainda não fechou: fica de fora
      for (const r of regs) if (r.utc >= desde && r.utc < ate && r.utc + f.passo <= agora) out.push(r);
      aoLer(Math.min(1, Math.max(0, dia + DIA - desde) / (ate - desde)));
    }
    return out;
  }

  // ───────────── a hora legal (provisória) ─────────────
  const formatadores = new Map();
  function partes(utc, fuso = P.fuso()) {
    let f = formatadores.get(fuso);
    if (!f) { f = new Intl.DateTimeFormat('en-GB', { timeZone: fuso, hourCycle: 'h23', year: 'numeric', month: 'numeric', day: 'numeric', hour: 'numeric', minute: 'numeric', weekday: 'short' }); formatadores.set(fuso, f); }
    const o = {}; for (const p of f.formatToParts(new Date(utc * 1000))) o[p.type] = p.value;
    const ano = +o.year, mes = +o.month, dia = +o.day, hora = +o.hour, min = +o.minute;
    return { ano, mes, dia, hora, min, semana: o.weekday, desvio: (Date.UTC(ano, mes - 1, dia, hora, min) / 1000 - Math.floor(utc / 60) * 60) };
  }
  // O UTC da meia-noite legal do dia (ano, mês, dia).
  function meiaNoite(ano, mes, dia) {
    let g = Date.UTC(ano, mes - 1, dia) / 1000;
    for (let i = 0; i < 3; i++) { const p = partes(g); g = Date.UTC(ano, mes - 1, dia) / 1000 - p.desvio; }
    return g;
  }
  const inicioDoDia = utc => { const p = partes(utc); return meiaNoite(p.ano, p.mes, p.dia); };
  const somarDias = (utc, n) => { const p = partes(utc + 43200); const d = new Date(Date.UTC(p.ano, p.mes - 1, p.dia + n)); return meiaNoite(d.getUTCFullYear(), d.getUTCMonth() + 1, d.getUTCDate()); };
  const inicioDoMes = utc => { const p = partes(utc); return meiaNoite(p.ano, p.mes, 1); };
  const somarMeses = (utc, n) => { const p = partes(utc + 43200); const d = new Date(Date.UTC(p.ano, p.mes - 1 + n, 1)); return meiaNoite(d.getUTCFullYear(), d.getUTCMonth() + 1, 1); };

  // ───────────── a energia por quarto e por período (provisória) ─────────────
  // Os ΔA+ e ΔA− de cada 5 min, somados ao quarto, e o balanço do quarto inteiro: o consumo
  // é o que sobra do A+, o excedente o que sobra do A−. Uma lacuna reparte-se por igual no
  // tempo (o motor reparte-a pelo perfil: por isso o conferirHoje).
  function deltas(regs, chave, fase) {
    const val = r => fase == null ? r[chave] : r[chave][fase];
    const q = new Map(); let ant = null;
    for (const r of regs) {
      const x = val(r); if (x == null) continue;
      if (ant) {
        const passos = (r.utc - ant.utc) / 300, d = x - ant.x;
        if (d >= 0 && passos >= 1) for (let i = 0; i < passos; i++) { const k = Math.floor((ant.utc + i * 300) / 900); q.set(k, (q.get(k) || 0) + d / passos); }
      }
      ant = { utc: r.utc, x };
    }
    return q;
  }
  // Devolve Map(quarto → {c, x}) em Wh: o consumo e o excedente do quarto.
  function quartos(regs, fase) {
    const imp = deltas(regs, 'ap', fase), exp = deltas(regs, 'am', fase), out = new Map();
    for (const k of new Set([...imp.keys(), ...exp.keys()])) {
      const a = imp.get(k) || 0, b = exp.get(k) || 0;
      out.set(k, { c: Math.max(0, a - b), x: Math.max(0, b - a) });
    }
    return out;
  }

  // O total de um minuto: a soma das fases em cada sentido. Uma fase a injetar não desconta nas que consomem.
  const totalDaAparente = s => { const t = { i: 0, e: 0, seg: 0 }; let ha = false; for (const x of s) if (x) { ha = true; t.i += x.i; t.e += x.e; t.seg = Math.max(t.seg, x.seg); } return ha ? t : null; };

  // O máximo nos cabos de uns extremos, com os dois sentidos juntos. No total de um trifásico, os 6 bits dizem
  // em que ponto está entre o maior dos dois e a soma deles; sem eles, é o maior.
  const nosCabos = x => { const maior = Math.max(x.i, x.e), menor = Math.min(x.i, x.e); return x.seg > 62 ? maior : maior + Math.round(menor * x.seg / 62); };

  // O sentido em que aconteceu um máximo publicado. Só se a exportação contar para o disjuntor é que pode ser a
  // injetar, e vê-se no registo dos 5 min em que aconteceu (o nascimento dele). fase: 0 é o total.
  const sentidos = new Map();
  async function sentidoDoMaximo(nascimento, fase) {
    if (!P.mundo.icp.exportacao) return 'a consumir';
    if (!nascimento) return null;
    const t = Math.floor(Date.parse(nascimento) / 300000) * 300, k = t + '|' + fase;
    if (sentidos.has(k)) return sentidos.get(k);
    const [r] = await lerBloco(P.mundo.tri ? 'tri_extremos' : 'mono_extremos', t, 1).catch(() => []), x = r && (fase ? r.smax[fase - 1] : r.smaxTotal);
    const s = x ? (x.e > x.i ? 'a injetar' : 'a consumir') : null;
    if (s && t + 300 <= P.agoraUtc()) sentidos.set(k, s);
    return s;
  }

  // A tabela da ERSE, lida uma vez.
  let erse = null;
  async function tabelaErse() { if (!erse) erse = await P.api.json('/api/erse'); return erse; }
  // Os períodos de cada opção, com o rótulo e a cor.
  const PERIODOS = {
    simples: [['S', 'Consumo', 'accent']],
    bi_horario: [['V', 'Vazio', 'vazio'], ['F', 'Fora de vazio', 'fora']],
    tri_horario: [['V', 'Vazio', 'vazio'], ['C', 'Cheia', 'cheia'], ['P', 'Ponta', 'ponta']]
  };
  // Uma função quarto → letra do período, na opção e no ciclo dados.
  async function classificador(opcao, ciclo) {
    if (opcao === 'simples') return () => 'S';
    const t = await tabelaErse(), reg = t[P.mundo.regiao] || t.continente, tab = (reg[ciclo] || reg.diario)[opcao === 'bi_horario' ? 'bi' : 'tri'];
    const legal = 'verao_legal' in tab, verao = new Set(t.epocas.verao_meses);
    const memo = new Map();
    return (quarto) => {
      const utc = quarto * 900, hk = Math.floor(utc / 3600);
      let p = memo.get(hk);
      if (!p) {
        p = partes(utc);
        const jan = partes(Date.UTC(p.ano, 0, 15) / 1000).desvio, jul = partes(Date.UTC(p.ano, 6, 15) / 1000).desvio;
        p.verao = legal ? p.desvio > Math.min(jan, jul) : verao.has(p.mes);
        memo.set(hk, p);
      }
      const min = new Date((utc + p.desvio) * 1000).getUTCMinutes();
      const ep = tab[legal ? (p.verao ? 'verao_legal' : 'inverno_legal') : (p.verao ? 'verao_meses' : 'inverno_meses')];
      const folha = typeof ep === 'string' ? ep : ep[p.semana === 'Sat' ? 'sabado' : p.semana === 'Sun' ? 'domingo' : 'uteis'];
      return folha[p.hora * 4 + Math.floor(min / 15)] || '?';
    };
  }
  // A opção dos gráficos: a bi-horária, se for a do tarifário atual (10007); de resto, a tri-horária, que o
  // contador conta sempre: mesmo num tarifário simples, diz a que horas se gasta.
  const opcaoDosGraficos = () => P.mundo.opcao === 'bi_horario' ? 'bi_horario' : 'tri_horario';

  // Os números de hoje, por período, no ciclo do contador, e a soma que a página faz dos mesmos quartos.
  async function conferirHoje() {
    const semanal = P.mundo.ciclo === 'semanal', base = semanal ? 11211 : 11201;
    const ns = [11011, base, base + 1, base + 2, base + 19, base + 20, base + 21];
    const { v } = await P.api.estados(ns);
    const desde = Date.parse(v[11011]) / 1000, agora = P.agoraUtc();
    const regs = await ler('energia', desde - 300, agora);
    const q = quartos(regs), cls = await classificador('tri_horario', P.mundo.ciclo);
    const soma = { V: 0, P: 0, C: 0 }; const fimFechado = Math.floor(agora / 900);
    for (const [k, e] of q) if (k * 900 >= desde && k < fimFechado) { const l = cls(k); if (l in soma) soma[l] += e.c; }
    const mostrador = { V: v[base], P: v[base + 1], C: v[base + 2] };
    const dif = ['V', 'P', 'C'].reduce((s, l) => s + Math.abs((soma[l] || 0) - (mostrador[l] || 0)), 0);
    const total = ['V', 'P', 'C'].reduce((s, l) => s + (mostrador[l] || 0), 0);
    return { pagina: soma, mostrador, diferencaWh: dif, bate: dif <= Math.max(50, total * 0.02) };
  }

  P.registos = { FAMILIAS, ler, lerBloco, totalDaAparente, nosCabos, sentidoDoMaximo, quartos, classificador, PERIODOS, opcaoDosGraficos, conferirHoje, tabelaErse };
  P.hora = { partes, meiaNoite, inicioDoDia, somarDias, inicioDoMes, somarMeses };
})();
