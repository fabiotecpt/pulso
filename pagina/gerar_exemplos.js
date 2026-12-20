// Gera os dois ficheiros de exemplo do formato dos tarifários (o esquema 5), a partir do nucleo/dinheiro.js:
// tarifarios_local.json (o cliente, os valores da lei e os tarifários do cliente, com uma potência cada) e
// tarifarios_remoto.json (as ofertas que o servidor manda, com as regiões, várias potências e um indexado).
// Corre-se com: node gerar_exemplos.js
const fs=require('fs'),path=require('path');
const Pulso={};new Function('Pulso',fs.readFileSync(path.join(__dirname,'nucleo','dinheiro.js'),'utf8'))(Pulso);const D=Pulso.dinheiro;
for(const[nome,obj,lista]of[['tarifarios_local.json',D.exemploLocal(),'tarifarios'],['tarifarios_remoto.json',D.exemploRemoto(),'ofertas']]){
  const txt=JSON.stringify(obj,null,2)+'\n';fs.writeFileSync(path.join(__dirname,nome),txt);
  console.log(`${nome}: ${obj[lista].length} ${lista}, ${(Buffer.byteLength(JSON.stringify(obj))/1024).toFixed(1)} KB sem espaços`)}
