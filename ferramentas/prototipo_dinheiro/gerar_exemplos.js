// Gera os dois ficheiros de exemplo do formato dos tarifários, a partir do index.html:
// tarifarios_local.json (o ficheiro local, só com os tarifários do cliente) e
// tarifarios_remoto.json (o que o servidor manda, com as regiões e um indexado).
// Corre-se com: node gerar_exemplos.js
const fs=require('fs'),path=require('path');
let s=fs.readFileSync(path.join(__dirname,'index.html'),'utf8');
s=s.split('<script>')[1].split('// ───────────────────────── o estado da página')[0];
const fmtKva=k=>k.toLocaleString('pt-PT',{minimumFractionDigits:2})+' kVA';
const{local,remoto}=new Function('fmtKva',s+';return{local:{versao_esquema:3,tarifarios:tarifariosDeExemplo(MODELO)},remoto:{versao_esquema:3,tarifarios:remotosDeExemplo(MODELO)}};')(fmtKva);
for(const[nome,obj]of[['tarifarios_local.json',local],['tarifarios_remoto.json',remoto]]){
  const txt=JSON.stringify(obj,null,2)+'\n';fs.writeFileSync(path.join(__dirname,nome),txt);
  console.log(`${nome}: ${obj.tarifarios.length} tarifários, ${(Buffer.byteLength(JSON.stringify(obj))/1024).toFixed(1)} KB sem espaços`)}
