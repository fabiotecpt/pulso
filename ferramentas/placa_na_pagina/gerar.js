// Compila o código da placa que a página usa (as regras do ICP do motor elétrico, o ponto de orvalho e as contas do dinheiro)
// para WebAssembly, num módulo só, e escreve-o em pagina/nucleo/placa_na_pagina.js, dentro de um script
// simples (base64), para a página continuar a ser uma lista de scripts que se juntam num ficheiro só.
// Corre-se com:  node gerar.js
'use strict';
const { execFileSync } = require('child_process'), fs = require('fs'), path = require('path'), os = require('os');

const AQUI = __dirname, RAIZ = path.join(AQUI, '..', '..'), MOTOR = path.join(RAIZ, 'mostrador');
const CLANG = 'C:\\Program Files\\LLVM\\bin\\clang++.exe';
const INC = path.join(RAIZ, 'ensaios', 'motor_eletrico', 'inc');   // o string.h mínimo dos ensaios
const INC_DAQUI = path.join(AQUI, 'inc');                          // o math.h, com o expf e o logf do browser
const WASM = path.join(os.tmpdir(), 'placa_na_pagina.wasm');
const DESTINO = path.join(RAIZ, 'pagina', 'nucleo', 'placa_na_pagina.js');

execFileSync(CLANG, ['--target=wasm32', '-O2', '-std=c++17', '-ffreestanding', '-fno-exceptions', '-fno-rtti', '-nostdlib',
  '-Wall', '-Wextra', '-I' + INC_DAQUI, '-I' + INC, '-I' + MOTOR, '-Wl,--no-entry', '-Wl,--gc-sections', '-Wl,-z,stack-size=65536',
  path.join(AQUI, 'placa_na_pagina.cpp'), path.join(MOTOR, 'motor_eletrico.cpp'), path.join(MOTOR, 'motor_de_energia.cpp'),
  path.join(MOTOR, 'contas_do_dinheiro.cpp'),
  '-o', WASM], { stdio: 'inherit' });

const bytes = fs.readFileSync(WASM);
fs.unlinkSync(WASM);
const linhas = bytes.toString('base64').match(/.{1,120}/g).map(l => `  '${l}'`).join(' +\n');
fs.writeFileSync(DESTINO, `// GERADO pelo ferramentas/placa_na_pagina/gerar.js: não se edita à mão.
// O código da placa que a página corre, em WebAssembly, num módulo só: as regras do ICP do motor elétrico
// (motor_eletrico.cpp: o limiar, se as fases contam, o limite por fase, o tempo de disparo e os contadores de
// tempo), o ponto de orvalho (orvalho.h) e as contas do dinheiro (contas_do_dinheiro.cpp). O expf e o logf vêm do browser. Carrega-se na primeira vez que se
// pede (Pulso.placa()), e não ao abrir a página.
'use strict';
(() => {
  const B64 =
${linhas};
  let pronto = null;
  Pulso.placa = () => pronto || (pronto = WebAssembly.instantiate(Uint8Array.from(atob(B64), c => c.charCodeAt(0)),
    { env: { expf: Math.exp, logf: Math.log } }).then(({ instance }) => instance.exports));
})();
`);
console.log(`${path.relative(RAIZ, DESTINO)}: ${bytes.length} bytes de WebAssembly`);
