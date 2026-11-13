// Copia as letras do site (Poppins e Martian Mono, SIL OFL 1.1) dos pacotes do
// npm para publico/estatico/letras, para a página não carregar nada de
// terceiros. Corre-se depois do npm install, quando se mudar de versão.

import { copyFileSync, mkdirSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const raiz = join(dirname(fileURLToPath(import.meta.url)), "..");
const destino = join(raiz, "publico", "estatico", "letras");
mkdirSync(destino, { recursive: true });

const letras = [
  ["poppins", "poppins-latin-300-normal.woff2"],
  ["poppins", "poppins-latin-400-normal.woff2"],
  ["poppins", "poppins-latin-500-normal.woff2"],
  ["martian-mono", "martian-mono-latin-400-normal.woff2"],
  ["martian-mono", "martian-mono-latin-600-normal.woff2"],
];
for (const [pacote, ficheiro] of letras) {
  copyFileSync(join(raiz, "node_modules", "@fontsource", pacote, "files", ficheiro), join(destino, ficheiro));
}
copyFileSync(join(raiz, "node_modules", "@fontsource", "poppins", "LICENSE"), join(destino, "LICENCA_POPPINS.txt"));
copyFileSync(join(raiz, "node_modules", "@fontsource", "martian-mono", "LICENSE"), join(destino, "LICENCA_MARTIAN_MONO.txt"));
console.log(`${letras.length} letras em ${destino}`);
