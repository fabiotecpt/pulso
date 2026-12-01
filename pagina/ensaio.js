// Refaz as duas faturas com as contas da página (nucleo/dinheiro.js) e sai com erro se alguma não bater.
// Corre-se com: node ensaio.js
const fs=require('fs'),path=require('path');
const s=fs.readFileSync(path.join(__dirname,'nucleo','dinheiro.js'),'utf8');
const Pulso={};new Function('Pulso',s)(Pulso);const D=Pulso.dinheiro;
let falhas=0;
for(const e of D.ensaios()){const r=D.calcular(e.cen);
  const cent=Math.round(r.total/1e9),esperado=Math.round(e.esperado*100),dif=cent-esperado;
  // A de abril arredonda linha a linha: aceita-se 1 ou 2 cêntimos; a de janeiro tem de bater ao cêntimo.
  const tol=e.id==='abril'?2:0,ok=Math.abs(dif)<=tol;if(!ok)falhas++;
  console.log(`${ok?'certo':'FALHA'}  ${e.id}: ${(cent/100).toFixed(2)} € contra ${e.esperado.toFixed(2)} € da fatura (${dif>=0?'+':''}${dif} cent.)`);
}
process.exit(falhas?1:0);
