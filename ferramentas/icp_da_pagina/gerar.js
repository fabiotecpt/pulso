// Compila o ICP do motor elétrico para WebAssembly e escreve-o na página, em
// pagina/nucleo/icp_do_motor.js, dentro de um script simples (base64), para a
// página continuar a ser uma lista de scripts que se juntam num ficheiro só.
// Corre-se com:  node gerar.js
'use strict';
const { execFileSync } = require('child_process'), fs = require('fs'), path = require('path'), os = require('os');

const AQUI = __dirname, RAIZ = path.join(AQUI, '..', '..'), MOTOR = path.join(RAIZ, 'mostrador');
const CLANG = 'C:\\Program Files\\LLVM\\bin\\clang++.exe';
const INC = path.join(RAIZ, 'ensaios', 'motor_eletrico', 'inc');   // o string.h mínimo dos ensaios
const WASM = path.join(os.tmpdir(), 'icp_da_pagina.wasm');
const DESTINO = path.join(RAIZ, 'pagina', 'nucleo', 'icp_do_motor.js');

execFileSync(CLANG, ['--target=wasm32', '-O2', '-std=c++17', '-ffreestanding', '-fno-exceptions', '-fno-rtti', '-nostdlib',
  '-Wall', '-Wextra', '-I' + INC, '-I' + MOTOR, '-Wl,--no-entry', '-Wl,--gc-sections', '-Wl,-z,stack-size=65536',
  path.join(AQUI, 'icp_da_pagina.cpp'), path.join(MOTOR, 'motor_eletrico.cpp'), path.join(MOTOR, 'motor_de_energia.cpp'),
  '-o', WASM], { stdio: 'inherit' });

const bytes = fs.readFileSync(WASM);
fs.unlinkSync(WASM);
const linhas = bytes.toString('base64').match(/.{1,120}/g).map(l => `  '${l}'`).join(' +\n');
fs.writeFileSync(DESTINO, `// GERADO pelo ferramentas/icp_da_pagina/gerar.js: não se edita à mão.
// As regras do ICP do motor elétrico (motor_eletrico.cpp, o mesmo da placa), em WebAssembly: o limiar, se as
// fases contam, o limite por fase, o tempo de disparo e os contadores de tempo. Carrega-se na primeira vez que
// se pede (Pulso.icpDoMotor()), e não ao abrir a página.
'use strict';
(() => {
  const B64 =
${linhas};
  let pronto = null;
  Pulso.icpDoMotor = () => pronto || (pronto = WebAssembly.instantiate(Uint8Array.from(atob(B64), c => c.charCodeAt(0)))
    .then(({ instance }) => instance.exports));
})();
`);
console.log(`${path.relative(RAIZ, DESTINO)}: ${bytes.length} bytes de WebAssembly`);
