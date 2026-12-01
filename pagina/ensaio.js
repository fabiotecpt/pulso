// Refaz as duas faturas com as contas do protótipo (index.html) e sai com erro se alguma não bater.
// Corre-se com: node ensaio.js
const fs=require('fs'),path=require('path');
let s=fs.readFileSync(path.join(__dirname,'index.html'),'utf8');
s=s.split('<script>')[1].split('// ───────────────────────── o estado da página')[0];
const fmtKva=k=>k+' kVA';
const correr=new Function('fmtKva',s+';return ensaios().map(e=>({e,r:calcular(e.cen)}));');
let falhas=0;
for(const{e,r}of correr(fmtKva)){
  const cent=Math.round(r.total/1e9),esperado=Math.round(e.esperado*100),dif=cent-esperado;
  // A de abril arredonda linha a linha: aceita-se 1 ou 2 cêntimos; a de janeiro tem de bater ao cêntimo.
  const tol=e.id==='abril'?2:0,ok=Math.abs(dif)<=tol;if(!ok)falhas++;
  console.log(`${ok?'certo':'FALHA'}  ${e.id}: ${(cent/100).toFixed(2)} € contra ${e.esperado.toFixed(2)} € da fatura (${dif>=0?'+':''}${dif} cent.)`);
}
process.exit(falhas?1:0);
