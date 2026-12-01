// Gera os dois ficheiros de exemplo do formato dos tarifários, a partir do nucleo/dinheiro.js:
// tarifarios_local.json (o ficheiro local, só com os tarifários do cliente) e
// tarifarios_remoto.json (o que o servidor manda, com as regiões e um indexado).
// Corre-se com: node gerar_exemplos.js
const fs=require('fs'),path=require('path');
const s=fs.readFileSync(path.join(__dirname,'nucleo','dinheiro.js'),'utf8');
const Pulso={};new Function('Pulso',s)(Pulso);const D=Pulso.dinheiro,M=D.modeloDeFabrica();
const local={versao_esquema:D.VERSAO_ESQUEMA,tarifarios:D.tarifariosDeExemplo(M)},remoto={versao_esquema:D.VERSAO_ESQUEMA,tarifarios:D.remotosDeExemplo(M)};
for(const[nome,obj]of[['tarifarios_local.json',local],['tarifarios_remoto.json',remoto]]){
  const txt=JSON.stringify(obj,null,2)+'\n';fs.writeFileSync(path.join(__dirname,nome),txt);
  console.log(`${nome}: ${obj.tarifarios.length} tarifários, ${(Buffer.byteLength(JSON.stringify(obj))/1024).toFixed(1)} KB sem espaços`)}
