const fs = require('fs');
const path = require('path');
const bytes = fs.readFileSync(path.join(__dirname, 'ensaio.wasm'));
let memoria;
const decoder = new TextDecoder('utf-8');
WebAssembly.instantiate(bytes, {
  env: {
    imprimir: (p, n) => console.log(decoder.decode(new Uint8Array(memoria.buffer, p, n))),
  },
}).then(({ instance }) => {
  memoria = instance.exports.memory;
  process.exitCode = instance.exports.correr() === 0 ? 0 : 1;
});
