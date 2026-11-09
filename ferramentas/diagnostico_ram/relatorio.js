// Fotografia da contabilidade da RAM: lê a /api/diag, traduz os endereços com
// o addr2line e o .elf, e agrupa por chamador.
//   node relatorio.js <.elf> <pasta de saída> <etiqueta>
const fs = require("fs"), path = require("path"), http = require("http");
const { execFileSync } = require("child_process");
const [elf, pasta, etiqueta] = process.argv.slice(2);
const M = process.env.MOSTRADOR || "192.168.1.200";
const A2L = "C:/Users/Gigabyte/AppData/Local/Arduino15/packages/esp32/tools/esp-x32/" +
  fs.readdirSync("C:/Users/Gigabyte/AppData/Local/Arduino15/packages/esp32/tools/esp-x32")[0] +
  "/bin/xtensa-esp32s3-elf-addr2line.exe";

function get(acao) {
  return new Promise((ok, mau) => {
    http.get(`http://${M}/api/diag?acao=${acao}`, r => {
      let s = ""; r.setEncoding("latin1"); r.on("data", d => s += d); r.on("end", () => ok(s));
    }).on("error", mau);
  });
}
// Os embrulhos, que não dizem nada sobre quem pediu.
const RUIDO = /^(malloc|calloc|realloc|free|_malloc_r|_calloc_r|_realloc_r|__wrap_.*|heap_caps_.*|pvPortMalloc|pvPortCalloc|mem_malloc|mem_clib_.*|esp_.*_malloc.*|wifi_malloc|wifi_calloc|wifi_realloc|wifi_zalloc.*|.*_wrapper|.*_malloc_internal.*|operator new.*|__cxa.*)$/;

(async () => {
  fs.mkdirSync(pasta, { recursive: true });
  const resumo = await get("resumo");
  const sitiosCsv = await get("sitios");
  const passos = await get("passos");
  const falhas = await get("falhas");
  const linha = await get("linha");
  const tarefas = await get("tarefas");
  for (const [n, c] of [["resumo.txt", resumo], ["sitios.csv", sitiosCsv], ["passos.csv", passos], ["falhas.csv", falhas], ["linha.csv", linha], ["tarefas.csv", tarefas]])
    fs.writeFileSync(path.join(pasta, `${etiqueta}_${n}`), c);

  const linhas = sitiosCsv.trim().split("\n").slice(1).map(l => l.split(","));
  const sitios = linhas.map(c => ({
    i: +c[0], tarefa: c[1], atuais: +c[2], blocos: +c[3], pico: +c[4], noMin: +c[5], base: +c[6],
    reservas: +c[7], totalKb: +c[8], maior: +c[9], falhas: +c[10], aPsram: +c[11], f: c.slice(12, 20).filter(x => x !== "00000000"),
  }));
  const todos = [...new Set(sitios.flatMap(s => s.f))];
  const nomes = {};
  for (let i = 0; i < todos.length; i += 200) {
    const parte = todos.slice(i, i + 200);
    const saida = execFileSync(A2L, ["-f", "-e", elf, ...parte.map(x => "0x" + x)], { maxBuffer: 1 << 26 }).toString().trim().split(/\r?\n/);
    parte.forEach((x, j) => nomes[x] = saida[j * 2] || "?");
  }
  for (const s of sitios) {
    s.nomes = s.f.map(x => nomes[x]);
    s.chamador = s.nomes.find(n => n !== "??" && !RUIDO.test(n)) || s.nomes[0] || "?";
  }
  // Agrupa por chamador + o seguinte: dá a linha de cima da tabela.
  const grupos = {};
  for (const s of sitios) {
    const k = s.chamador;
    const g = grupos[k] = grupos[k] || { k, noMin: 0, base: 0, pico: 0, reservas: 0, totalKb: 0, maior: 0, falhas: 0, aPsram: 0, tarefas: new Set(), exemplo: s };
    g.noMin += s.noMin; g.base += s.base; g.pico += s.pico; g.reservas += s.reservas; g.totalKb += s.totalKb;
    g.maior = Math.max(g.maior, s.maior); g.falhas += s.falhas; g.aPsram += s.aPsram; g.tarefas.add(s.tarefa);
    if (s.noMin - s.base > g.exemplo.noMin - g.exemplo.base) g.exemplo = s;
  }
  const lista = Object.values(grupos).sort((a, b) => (b.noMin - b.base) - (a.noMin - a.base));
  const r = [];
  r.push(resumo);
  r.push("delta = bytes no mínimo - bytes na base (no zero)");
  r.push("delta\tnoMin\tbase\tpicoSoma\treservas\ttotalKb\tmaior\tfalhas\taPsram\ttarefas\tchamador  <-  cadeia do maior");
  for (const g of lista) {
    if (g.noMin === g.base && !g.falhas && !g.aPsram && g.totalKb < 50) continue;
    r.push([g.noMin - g.base, g.noMin, g.base, g.pico, g.reservas, g.totalKb, g.maior, g.falhas, g.aPsram, [...g.tarefas].join("+"),
      g.k + "  <-  " + g.exemplo.nomes.join(" < ")].join("\t"));
  }
  const soma = lista.reduce((t, g) => t + g.noMin - g.base, 0);
  r.push(`soma dos deltas: ${soma}`);
  if (falhas.trim().split("\n").length > 1) {
    r.push("--- falhas (ms,pedido,caps,livre,maior,sitio -> chamador)");
    for (const l of falhas.trim().split("\n").slice(1, 60)) {
      const c = l.split(","); const s = sitios.find(x => x.i === +c[5]);
      r.push(l + " -> " + (s ? s.tarefa + ": " + s.nomes.join(" < ") : "?"));
    }
  }
  const texto = r.join("\n");
  fs.writeFileSync(path.join(pasta, `${etiqueta}_relatorio.txt`), texto);
  console.log(texto);
})();
