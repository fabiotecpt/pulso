// O formato dos tarifários (o esquema 5) e as contas, que são as da placa em WebAssembly (documentação
// do dinheiro, 21): a montagem de cada tarifário com a tabela da lei, o IVA do excedente das ofertas, as
// combinações e as faturas. O ensaio.js refaz com elas as duas faturas, e o gerar_exemplos.js gera os
// ficheiros de exemplo.
'use strict';
Pulso.dinheiro = (() => {
const fmtKva=k=>k.toLocaleString('pt-PT',{minimumFractionDigits:2})+' kVA';
const OPCOES=['simples','bi_horario','tri_horario'];
const PERIODOS={simples:['consumo'],bi_horario:['vazio','fora_vazio'],tri_horario:['vazio','ponta','cheia']};
const ROT={simples:'Simples',bi_horario:'Bi-horário',tri_horario:'Tri-horário',consumo:'Energia',vazio:'Vazio',fora_vazio:'Fora de vazio',ponta:'Ponta',cheia:'Cheia',diario:'diário',semanal:'semanal',continente:'Continente',madeira:'Madeira',acores:'Açores',mes:'Mensalmente',dia:'Ao dia'};
const MAX_TARIFARIOS=10;
const MAX_NOME=40;
const VERSAO_ESQUEMA=5;
const PARTES=['tar','fornecedor','total'];

const clone=o=>JSON.parse(JSON.stringify(o));
const c=(v,iva)=>({valor:v,iva_incluido:false,iva_pct:iva});
const ck=(v,iva,red)=>({valor:v,iva_incluido:false,iva_pct:iva,iva_reduzido_pct:red});
const okNum=v=>typeof v==='number'&&isFinite(v);
// Um nome que cabe: até 40 caracteres e 64 bytes, o que o Mostrador aceita. Corta-se o nome, e não o sufixo.
const cabe=n=>n.length<=MAX_NOME&&new TextEncoder().encode(n).length<=64;
function nomeQueCabe(nome,sufixo=''){let n=nome.trim();while(n&&!cabe(n+sufixo))n=n.slice(0,-1).trimEnd();return n+sufixo}

// ───────────────────────── o modelo ─────────────────────────
// O modelo vem do Mostrador (/api/dinheiro/modelo): as taxas de IVA da região, as fronteiras da lei, os
// valores de partida e a tabela da lei inteira, em euros. Não se edita na página.
const potenciasDaLei=mod=>mod.tabela.potencias.map(p=>p.kva);
// A TAR da tabela, €/dia ou €/kWh: a normal, ou a social; null onde a tabela não a tem.
function tarDaPotencia(mod,kva,social){const p=mod.tabela.potencias.find(x=>x.kva===kva);return p?(social?p.tar_social:p.tar)??null:null}
function tarDaEnergia(mod,kva,op,periodo,social){
  const f=mod.tabela.energia.find(x=>kva<=x.ate_kva);if(!f||(social&&kva>f.social_ate_kva))return null;
  const o=(social?f.tar_social:f.tar)[op];return o&&okNum(o[periodo])?o[periodo]:null}
// O ano da tabela, para as notas ("em 2027").
// O endereço do tarifário na internet, completo: vazio sem ele, e null se não for um endereço que sirva.
const MAX_LIGACAO=200;
function lerLigacao(txt){const s=(txt||'').trim();if(!s)return'';
  try{const u=new URL(/^[a-z]+:\/\//i.test(s)?s:'https://'+s);return/^https?:$/.test(u.protocol)&&u.hostname.includes('.')&&u.href.length<=MAX_LIGACAO?u.href:null}catch(e){return null}}

// O cliente e os valores da lei de partida: casa, o limite do IVA reduzido do modelo, e a DGEG, a contribuição
// audiovisual e o IEC da tabela, ao mês.
function clienteDoModelo(mod){const r=mod.iva.reduzido_pct,n=mod.iva.normal_pct,T=mod.tabela;return{
  cliente:{atual_consumo:null,atual_excedente:null,empresa:false,iva_reduzido_kwh_30dias:mod.iva_reduzido_kwh_30dias,tarifa_social:null,
    assumir_valores_mais_recentes:true},
  lei:{tabela:T.inicio,dgeg:c(T.dgeg_casa_ao_mes,n),cav:{...c(T.cav_ao_mes,r),cobranca:'mes'},iec_eur_kwh:c(T.iec_eur_kwh,n)}}}
// A DGEG da tabela, de uma casa ou de uma empresa, ao mês.
const dgegDoModelo=(mod,empresa)=>c(empresa?mod.tabela.dgeg_empresa_ao_mes:mod.tabela.dgeg_casa_ao_mes,mod.iva.normal_pct);
// Os valores da lei do cliente. No ficheiro, o que ele não paga está a null. Nos passos escreve-se 0, e por isso
// ao ler o null passa a 0, e ao gravar o 0 volta a null: uma tabela nova não volta a cobrar o que ele não paga.
// Só fica a 0 uma taxa que na própria tabela valha 0. A DGEG não precisa: tem o "Não pago".
function normalizarLei(lei,mod){const M=clienteDoModelo(mod).lei,k=clone(lei);
  for(const q of['cav','iec_eur_kwh'])if(!k[q])k[q]={...M[q],valor:0};return k}
function limparLei(lei,mod){const T=mod.tabela,k=clone(lei),lei0={cav:T.cav_ao_mes,iec_eur_kwh:T.iec_eur_kwh};
  for(const q in lei0)if(k[q]&&!U(k[q].valor)&&lei0[q])k[q]=null;
  if(k.dgeg){if(!U(k.dgeg.valor))k.dgeg=null;else delete k.dgeg.cobranca}return k}

// ───────────────────────── os tarifários do cliente ─────────────────────────
// No ficheiro, cada período da energia e a potência trazem só o que usam (a TAR e o comercializador, ou o
// total), e a repartição dos custos da Tarifa Social, que é de cada comercializador, o que ele cobra (null no que
// não cobra). Na página têm os três, para os passos poderem trocar de um para o outro: normalizar() acrescenta os
// que faltam, e limpar() tira-os antes de gravar.
function energiaDoModelo(mod,op,kva,social){const r=mod.iva.reduzido_pct,n=mod.iva.normal_pct,e={separar_tar:false};
  PERIODOS[op].forEach(pp=>{e[pp]={tar:ck(tarDaEnergia(mod,kva,op,pp,social)??0,n,r),fornecedor:ck(0,n,r),total:ck(0,n,r)}});return e}
// A potência de partida: a TAR à parte até 3,45 kVA, já com o valor da tabela.
function potenciaDoModelo(mod,kva,social){const n=mod.iva.normal_pct,ivaTar=ivaDaTarDaPotencia(mod,kva);
  return{kva,energia:0,separar_tar:kva<=mod.tar_separada_ate_kva,tar:c(tarDaPotencia(mod,kva,social)??0,ivaTar),fornecedor:c(0,n),total:c(0,n)}}
// Uma energia de outra opção, com os preços que já havia nos períodos com o mesmo nome.
function energiaNoutraOpcao(mod,op,kva,social,antiga){const e=energiaDoModelo(mod,op,kva,social);e.separar_tar=antiga.separar_tar;
  for(const pp of PERIODOS[op])if(antiga[pp])e[pp]=antiga[pp];
  const outro=antiga.fora_vazio||antiga.cheia||antiga.consumo;
  if(op==='bi_horario'&&!antiga.fora_vazio&&outro)e.fora_vazio=outro;
  if(op==='simples'&&!antiga.consumo&&outro)e.consumo=outro;return e}
function novoConsumo(mod,op,kva,social){const r=mod.iva.reduzido_pct,n=mod.iva.normal_pct;return{tipo:'fixo',opcao:op,
  fixo:{energias:[energiaDoModelo(mod,op,kva,social)],potencias:[potenciaDoModelo(mod,kva,social)]},
  reparticao_tarifa_social:{eur_kwh:ck(mod.reparticao_tarifa_social_eur_kwh,n,r),eur_dia:c(0,n)}}}
const novoExcedente=()=>({tipo:'fixo',fixo:c(0,0)});
// Um tarifário é de consumo ou de excedente. A ligação é o endereço dele na internet, ou vazia. Só uma
// oferta pode trazer o condicionado, a condição para a contratar: guardada nos do cliente, entra sem ele.
const novoTarifario=(mod,op,kva,social)=>({nome:'',data:'',nota:'',ligacao:'',atual_consumo:false,atual_excedente:false,consumo:novoConsumo(mod,op,kva,social)});
function normalizar(t,mod){const cs=t.consumo;if(!cs||cs.tipo!=='fixo')return t;
  const p=cs.fixo.potencias[0],e=cs.fixo.energias[0],r=mod.iva.reduzido_pct,n=mod.iva.normal_pct;
  if(!p.tar)p.tar=c(0,ivaDaTarDaPotencia(mod,p.kva));if(!p.fornecedor)p.fornecedor=c(0,n);if(!p.total)p.total=c(0,n);
  for(const pp of PERIODOS[cs.opcao])for(const k of PARTES)if(!e[pp][k])e[pp][k]=ck(0,n,r);
  const rep=cs.reparticao_tarifa_social||{};cs.reparticao_tarifa_social={eur_kwh:rep.eur_kwh||ck(0,n,r),eur_dia:rep.eur_dia||c(0,n)};return t}
function limpar(t){const k=clone(t);delete k.atual_consumo;delete k.atual_excedente;delete k.condicionado;const cs=k.consumo;
  if(cs&&cs.tipo==='fixo'){const p=cs.fixo.potencias[0],e=cs.fixo.energias[0];
    if(p.separar_tar)delete p.total;else{delete p.tar;delete p.fornecedor}
    for(const pp of PERIODOS[cs.opcao]){if(e.separar_tar)delete e[pp].total;else{delete e[pp].tar;delete e[pp].fornecedor}}
    for(const pp of Object.keys(e))if(pp!=='separar_tar'&&!PERIODOS[cs.opcao].includes(pp))delete e[pp];
    const rep=cs.reparticao_tarifa_social;for(const q in rep)if(rep[q]&&!U(rep[q].valor))rep[q]=null}
  return k}

// ───────────────────────── as contas ─────────────────────────
// As contas são as da placa (contas_do_dinheiro.cpp), em WebAssembly (placa_na_pagina.js): aqui só se lhes
// dão o cliente e o tarifário, campo a campo, como vêm no ficheiro, e se lêem as linhas e os totais.
// Unidades: preço em 1e-8 €; energia em Wh; valores em 1e-11 €. O módulo carrega-se com preparar().
let W=null;
async function preparar(){if(!W)W=await Pulso.placa();return W}
const placa=()=>{if(!W)throw new Error('As contas do dinheiro ainda não foram preparadas (Pulso.dinheiro.preparar()).');return W};
// € → 1e-8 €, e o preço sem IVA, como a placa lê o ficheiro.
const U=v=>placa().dinParaOitoCasas(Number(v));
const semIva=k=>placa().dinSemIva(Number(k.valor),Number(k.iva_pct),k.iva_incluido?1:0);
// Um valor em 1e-11 € arredondado ao cêntimo (metade para longe do zero), como a placa.
const emCentimos=v=>placa().dinEmCentimos(v);
// A taxa da TAR da potência: a reduzida até 3,45 kVA.
const ivaDaTarDaPotencia=(mod,kva)=>placa().dinIvaDaTarDaPotencia(kva,mod.iva.reduzido_pct,mod.iva.normal_pct);
// A data das contas (AAAAMMDD) de um instante UTC, como a placa a dá à tabela da lei.
const dataDasContas=utc=>placa().dinDataDeUtc(utc);
const dataNum=s=>s&&/^\d{4}-\d\d-\d\d$/.test(s)?Number(s.replace(/-/g,'')):0;
// Os lugares dos custos no módulo (placa_na_pagina.cpp).
const L_POT=20,L_EN=23,L_EXC=17,L_REP={eur_kwh:40,eur_dia:41},L_LEI={dgeg:42,cav:43,iec_eur_kwh:44},L_MONTADO={tar:0,en:3,dgeg:12,cav:13,iec_eur_kwh:14};
const lugarEn=(p,parte)=>L_EN+3*p+PARTES.indexOf(parte);
function custo(lugar,k,comReduzido){W.dinCusto(lugar,Number(k.valor),Number(k.iva_pct),comReduzido?Number(k.iva_reduzido_pct):-1,k.iva_incluido?1:0,k.cobranca==='dia'?1:0)}
// O cliente e os valores da lei dele. O que ele não paga (null) não entra.
function carregarCliente(L){const cl=L.cliente,lei=L.lei;
  W.dinCliente(cl.empresa?1:0,Number(cl.iva_reduzido_kwh_30dias||0),cl.tarifa_social?1:0,cl.assumir_valores_mais_recentes?1:0,dataNum(lei.tabela));
  for(const q in L_LEI)if(lei[q])custo(L_LEI[q],lei[q],false)}
// A potência i do tarifário, a energia dela e a repartição, como a placa as lê: no cliente, cada custo com a sua taxa;
// numa oferta, só os números, com as taxas da região (iva).
function carregarPotencia(t,i,oferta,iva){const cs=t.consumo,p=cs.fixo.potencias[i],e=cs.fixo.energias[p.energia];
  const red=iva.reduzido_pct,nor=iva.normal_pct,ivaTar=W.dinIvaDaTarDaPotencia(p.kva,red,nor);
  W.dinPotencia(Number(p.kva),p.separar_tar?1:0);W.dinEnergia(e.separar_tar?1:0);
  const rep=cs.reparticao_tarifa_social||{};
  for(const q in L_REP)if(rep[q]!=null){if(oferta)W.dinCustoDaOferta(L_REP[q],Number(rep[q]),rep.iva_incluido?1:0,nor,q==='eur_kwh'?red:-1);else custo(L_REP[q],rep[q],q==='eur_kwh')}
  if(oferta){const inc=p.iva_incluido?1:0,ie=e.iva_incluido?1:0;
    if(p.separar_tar){W.dinCustoDaOferta(L_POT,Number(p.tar),inc,ivaTar,-1);W.dinCustoDaOferta(L_POT+1,Number(p.fornecedor),inc,nor,-1)}
    else{W.dinCustoDaOferta(L_POT,0,inc,ivaTar,-1);W.dinCustoDaOferta(L_POT+2,Number(p.total),inc,nor,-1)}
    PERIODOS[cs.opcao].forEach((pp,q)=>{const per=e[pp];
      for(const parte of e.separar_tar?['tar','fornecedor']:['total'])W.dinCustoDaOferta(lugarEn(q,parte),Number(per[parte]),ie,nor,red)});
  }else{
    if(p.separar_tar){custo(L_POT,p.tar,false);custo(L_POT+1,p.fornecedor,false)}
    else{W.dinCustoDaOferta(L_POT,0,0,ivaTar,-1);custo(L_POT+2,p.total,false)}
    PERIODOS[cs.opcao].forEach((pp,q)=>{for(const parte of e.separar_tar?['tar','fornecedor']:['total'])custo(lugarEn(q,parte),e[pp][parte],true)});
  }}
// Os nomes das linhas que o módulo devolve, pelo tipo (TipoDaLinha, no contas_do_dinheiro.h).
const UNIDADE=['dias','meses','kWh'];
function nomeDaLinha(tipo,periodo,op,kva){
  if(tipo<=2)return['Potência',[`Tarifa de acesso às redes (TAR), ${fmtKva(kva)}`,`Comercializador, ${fmtKva(kva)}`,`Potência, ${fmtKva(kva)}`][tipo]];
  if(tipo<=5){const pp=PERIODOS[op][periodo],nomeP=op==='simples'?'Energia':`Energia em ${ROT[pp].toLowerCase()}`;
    return['Energia',[`${nomeP}: tarifa de acesso às redes (TAR)`,`${nomeP}: comercializador`,nomeP][tipo-3]]}
  return['Taxas',{6:'Taxa de exploração da Direção-Geral de Energia e Geologia (DGEG)',7:'Imposto especial de consumo (IEC)',8:'Repartição dos custos da Tarifa Social (por kWh)',
    9:'Repartição dos custos da Tarifa Social (por dia)',10:'Contribuição audiovisual (CAV)'}[tipo]]}
// As contas do consumo. cen = {ciclo, cliente (o cliente e a lei), iva (as taxas da região), data (AAAAMMDD),
// trocos:[{rotulo, tar, potencia, oferta, dias, meses, consumo}]}: de cada troço conta-se a parte do consumo do
// tarifário, na potência dada (a posição na lista), montada como na placa, com a energia do ciclo da conta.
// Devolve as linhas, a base de cada taxa de IVA e os totais.
function contasDoConsumo(cen){
  placa();carregarCliente(cen.cliente);W.dinComecar();
  const linhas=[];let lidas=0;
  for(const t of cen.trocos){
    const cs=t.tar.consumo,i=t.potencia||0,kva=cs.fixo.potencias[i].kva,tit=cen.trocos.length>1?` (${t.rotulo})`:'';
    carregarPotencia(t.tar,i,!!t.oferta,cen.iva);W.dinMontar(OPCOES.indexOf(cs.opcao),t.oferta?1:0,cen.data);
    const d=t.consumo[cen.ciclo]||t.consumo.diario;
    const n=W.dinSomar(t.dias,t.meses,t.consumo.simples||0,d.vazio||0,d.ponta||0,d.cheia||0);
    for(;lidas<n;lidas++){const L=c=>W.dinLinha(lidas,c),un=UNIDADE[L(2)];
      const[grupo,nome]=nomeDaLinha(L(0),L(1),cs.opcao,kva);
      linhas.push({grupo,descr:nome+(L(3)?' (IVA reduzido)':'')+tit,qtd:un==='kWh'?L(5)/1000:L(5),unid:un,preco:L(6),base:L(7),pct:L(4)})}
  }
  const total=W.dinFechar(),porIva=new Map();
  for(let i=0;i<W.dinTaxas();i++)porIva.set(W.dinTaxa(i),W.dinBaseDaTaxa(i));
  return{linhas,porIva,base:W.dinTotalParte(0),iva:W.dinTotalParte(1),total};
}
// O preço do excedente nas contas: o IVA dele é do cliente, e por isso uma oferta usa a taxa do atual do
// excedente (atual, a parte do excedente dele), ou 0 % sem atual.
function carregarExcedente(x,oferta,atual){
  if(oferta)W.dinCustoDaOferta(L_EXC,Number(x.fixo.valor),x.fixo.iva_incluido?1:0,0,-1);else custo(L_EXC,x.fixo,false);
  W.dinPrecoDoExcedenteNasContas(oferta?1:0,atual?Number(atual.fixo.iva_pct):-1)}
// As contas do excedente: o IVA do excedente entrega-o o comercializador por conta do cliente, e é uma despesa
// dele. O que rende é a base sem IVA menos o IVA.
function contasDoExcedente(x,wh,oferta=false,atual=null){placa();carregarExcedente(x,oferta,atual);const receita=W.dinExcedente(wh);
  return{kwh:wh/1000,preco:W.dinExcedenteParte(3),pct:W.dinLido(L_EXC,1),base:W.dinExcedenteParte(0),iva:W.dinExcedenteParte(1),receita}}
// O que o ensaio das faturas usa: as faturas não têm excedente.
const calcular=cen=>contasDoConsumo(cen);
// Só é melhor uma alternativa que ganhe mais do que isto (1e-11 €): um cêntimo, como na placa.
const ganhoMinimo=()=>placa().dinGanhoMinimo();

// Os valores da lei na tabela, para este cliente e estes tarifários, como a placa os daria com "assumir os valores
// mais recentes": a DGEG, a contribuição audiovisual e o IEC que ele paga, e a TAR que está escrita à parte em
// cada tarifário. Cada um traz o custo do cliente (k) e o mesmo custo com o valor da tabela (novo).
function valoresDaTabela(L,tarifarios,iva,data){placa();const sai=[];
  const cliente={cliente:{...L.cliente,assumir_valores_mais_recentes:true},lei:{...L.lei,tabela:null}};
  const novo=(lugar,k)=>({...k,valor:W.dinLido(lugar,0)/1e8,iva_incluido:false});
  carregarCliente(cliente);W.dinPotencia(1.15,0);W.dinEnergia(0);W.dinMontar(0,0,data);
  for(const q in L_LEI)if(L.lei[q])sai.push({qual:q,k:L.lei[q],novo:novo(L_MONTADO[q],L.lei[q])});
  for(const t of tarifarios){const cs=t.consumo;if(!cs||cs.tipo!=='fixo')continue;
    const p=cs.fixo.potencias[0],e=cs.fixo.energias[0];if(!p.separar_tar&&!e.separar_tar)continue;
    carregarPotencia(t,0,false,iva);W.dinMontar(OPCOES.indexOf(cs.opcao),0,data);
    if(p.separar_tar)sai.push({qual:'tar_potencia',t,k:p.tar,novo:novo(L_MONTADO.tar,p.tar)});
    if(e.separar_tar)PERIODOS[cs.opcao].forEach((pp,q)=>sai.push({qual:'tar_energia',periodo:pp,t,k:e[pp].tar,novo:novo(L_MONTADO.en+3*q,e[pp].tar)}))}
  return sai}
// Os que diferem: mais de meia unidade na quarta casa, porque a fatura não mostra mais.
const diferencasDaTabela=(L,ts,iva,data)=>valoresDaTabela(L,ts,iva,data).filter(x=>Math.abs(semIva(x.k)-semIva(x.novo))>5000);

// Uma oferta (um remoto) que passa para os tarifários do cliente, na potência i: nasce com essa potência e a
// energia dela, com as taxas da região, e com a TAR social se o cliente a tem, como nas contas da oferta. O
// excedente leva a taxa que as contas lhe davam (a do atual do excedente). data é a da tabela (AAAAMMDD).
function ofertaParaCliente(o,i,L,iva,data,atualX,hoje){placa();
  const k={nome:nomeQueCabe(o.nome),data:hoje,nota:o.nota||'',ligacao:lerLigacao(o.ligacao)||'',atual_consumo:false,atual_excedente:false};
  const cs=o.consumo;
  if(cs&&cs.tipo==='fixo'){const p=cs.fixo.potencias[i],e=cs.fixo.energias[p.energia];
    carregarCliente(L);carregarPotencia(o,i,true,iva);W.dinOfertaParaCliente(OPCOES.indexOf(cs.opcao),data);
    const lido=(lugar,comReduzido)=>{const x={valor:W.dinLido(lugar,0)/1e8,iva_incluido:W.dinLido(lugar,3)===1,iva_pct:W.dinLido(lugar,1)};
      if(comReduzido)x.iva_reduzido_pct=W.dinLido(lugar,2);return x};
    const pot={kva:p.kva,energia:0,separar_tar:!!p.separar_tar,tar:lido(L_POT),fornecedor:lido(L_POT+1),total:lido(L_POT+2)};
    const en={separar_tar:!!e.separar_tar};
    PERIODOS[cs.opcao].forEach((pp,q)=>{en[pp]={};for(const parte of PARTES)en[pp][parte]=lido(lugarEn(q,parte),true)});
    k.nome=o.nome.endsWith(fmtKva(p.kva))?nomeQueCabe(o.nome):nomeQueCabe(o.nome,`, ${fmtKva(p.kva)}`);
    const rep=cs.reparticao_tarifa_social||{};
    k.consumo={tipo:'fixo',opcao:cs.opcao,fixo:{energias:[en],potencias:[pot]},
      reparticao_tarifa_social:{eur_kwh:rep.eur_kwh!=null?lido(L_REP.eur_kwh,true):null,eur_dia:rep.eur_dia!=null?lido(L_REP.eur_dia):null}};
  }else if(cs)k.consumo=clone(cs);
  const x=o.excedente;
  if(x&&x.tipo==='fixo'){carregarExcedente(x,true,atualX);
    k.excedente={tipo:'fixo',fixo:{valor:Number(x.fixo.valor),iva_incluido:!!x.fixo.iva_incluido,iva_pct:W.dinLido(L_EXC,1)}}}
  else if(x)k.excedente=clone(x);
  return k}

// ───────────────────────── os exemplos ─────────────────────────
// Os ficheiros de exemplo (gerar_exemplos.js), no Continente: o local, com o cliente, os valores da lei e seis
// tarifários, e o remoto, com as ofertas. Os preços das faturas são os das duas faturas ensaiadas.
const cv=(v,iva=23,red=6)=>ck(v,iva,red);
const REP=red=>({eur_kwh:cv(0.0020666,23,red),eur_dia:null});
const consumoDe=(op,kva,potencia,energia,red=6)=>({tipo:'fixo',opcao:op,fixo:{energias:[energia],potencias:[{kva,energia:0,...potencia}]},reparticao_tarifa_social:REP(red)});
const excedenteDe=(v,iva)=>({tipo:'fixo',fixo:iva==null?{valor:v,iva_incluido:false}:c(v,iva)});
// A CAV de janeiro vem ao dia: o valor da fatura, 2,85 × 12 / 365,25, com 8 casas.
const CAV_DIA=Math.round(2.85*12/365.25*1e8)/1e8;
function exemploLocal(){
  const jan={nome:'Fatura de janeiro simples, 6,90 kVA',data:'2026-01-01',nota:'',consumo:consumoDe('simples',6.9,
    {separar_tar:true,tar:c(0.127,23),fornecedor:c(0.0883,23)},{separar_tar:true,consumo:{tar:cv(0.0139),fornecedor:cv(0.094)}})};
  const abr={nome:'Fatura de abril simples, 20,70 kVA',data:'2026-04-01',nota:'',consumo:consumoDe('simples',20.7,
    {separar_tar:true,tar:c(1.0309,23),fornecedor:c(1.474,23)},{separar_tar:false,consumo:{total:cv(0.1505,23,23)}},23)};
  const pot={separar_tar:false,total:c(0.204,23)};
  const bi={nome:'EDP bi-horário, 6,90 kVA',data:'exemplo',nota:'',consumo:consumoDe('bi_horario',6.9,pot,{separar_tar:false,vazio:{total:cv(0.079)},fora_vazio:{total:cv(0.135)}})};
  const edpX={nome:'EDP, energia injetada',data:'exemplo',nota:'',excedente:excedenteDe(0.06,0)};
  const tri={nome:'EDP tri-horário, 6,90 kVA',data:'exemplo',nota:'',consumo:consumoDe('tri_horario',6.9,pot,{separar_tar:false,vazio:{total:cv(0.079)},ponta:{total:cv(0.172)},cheia:{total:cv(0.124)}})};
  // Só o excedente: quem lho compra não lhe vende a energia.
  const cop={nome:'Coopérnico, energia injetada',data:'exemplo',nota:'',excedente:excedenteDe(0.04,0)};
  return{versao_esquema:VERSAO_ESQUEMA,
    cliente:{atual_consumo:0,atual_excedente:5,empresa:false,iva_reduzido_kwh_30dias:200,tarifa_social:null,assumir_valores_mais_recentes:false},
    lei:{tabela:'2026-01-01',dgeg:c(0.07,23),cav:{...c(CAV_DIA,6),cobranca:'dia'},iec_eur_kwh:null},
    tarifarios:[jan,abr,bi,tri,edpX,cop].map(t=>({ligacao:'',...t}))};
}
// As ofertas: as duas EDP Digital, com várias potências e duas energias (até 10,35 kVA e a partir de 13,8),
// e outras inventadas, com as regiões, uma que traz a repartição dos custos da Tarifa Social, as da
// Endesa condicionadas uma à outra, uma de outra região e um indexado, que ainda não se calcula.
const LIGACAO_EXEMPLO='https://www.erse.pt/';
const ENERGIA_OFERTA=(op,precos)=>{const e={separar_tar:false,iva_incluido:false};PERIODOS[op].forEach((pp,i)=>e[pp]={total:precos[i]});return e};
const potenciasOferta=(lista)=>lista.map(([kva,energia,total])=>({kva,energia,separar_tar:false,iva_incluido:false,total}));
const oferta=(nome,regioes,op,energias,potencias,condicionado,reparticao)=>{const o={nome,regioes,nota:'',ligacao:LIGACAO_EXEMPLO,condicionado:condicionado||'',consumo:{tipo:'fixo',opcao:op,
  fixo:{energias:energias.map(p=>ENERGIA_OFERTA(op,p)),potencias:potenciasOferta(potencias)}}};if(reparticao!=null)o.consumo.reparticao_tarifa_social={eur_kwh:reparticao,eur_dia:null,iva_incluido:false};return o};
// Cada oferta diz o comercializador; as da Endesa só se contratam uma com a outra (so_com_o_mesmo).
const comComercializador=o=>{const c=o.nome.split(/[ ,]/)[0].toLowerCase();return{...o,comercializador:c,so_com_o_mesmo:c==='endesa'}};
function exemploRemoto(){return{versao_esquema:VERSAO_ESQUEMA,valido_ate:'2027-01-31',ofertas:[
  oferta('EDP Digital simples',['continente'],'simples',[[0.142],[0.1424]],
    [[3.45,0,0.2891],[4.6,0,0.4347],[5.75,0,0.5203],[6.9,0,0.578],[10.35,0,0.8485],[13.8,1,1.0943],[17.25,1,1.3777],[20.7,1,1.7068]]),
  oferta('EDP Digital bi-horário',['continente'],'bi_horario',[[0.0951,0.1645],[0.0988,0.1681]],
    [[3.45,0,0.4253],[4.6,0,0.5717],[5.75,0,0.6725],[6.9,0,0.7722],[10.35,0,1.0308],[13.8,1,1.2756],[17.25,1,1.6466],[20.7,1,1.9141]]),
  oferta('Galp simples, 6,90 kVA',['continente','madeira','acores'],'simples',[[0.105]],[[6.9,0,0.214]],'',0.0020666),
  oferta('Endesa bi-horário, 6,90 kVA',['continente'],'bi_horario',[[0.085,0.156]],[[6.9,0,0.3]],'Só para quem também vende a energia injetada à Endesa'),
  {nome:'Endesa, energia injetada',regioes:['continente'],nota:'',ligacao:'',condicionado:'Só para quem também compra a energia à Endesa',excedente:excedenteDe(0.05)},
  oferta('EEM bi-horário, 6,90 kVA',['madeira'],'bi_horario',[[0.085,0.156]],[[6.9,0,0.3]]),
  {nome:'Iberdrola, energia injetada',regioes:['continente'],nota:'',ligacao:'',condicionado:'',excedente:excedenteDe(0.045)},
  {nome:'Luzboa indexado, 6,90 kVA',regioes:['continente'],nota:'',ligacao:'',condicionado:'',consumo:{tipo:'indexado',opcao:'simples',indexado:{}}}].map(comComercializador)}}

// ───────────────────────── os ensaios: as duas faturas ─────────────────────────
// Cada fatura com o seu cliente: a de janeiro é de uma casa, com a contribuição audiovisual ao dia e sem IEC; a
// de abril, de uma empresa (a DGEG de 0,35 €/mês).
function ensaios(){
  const ex=exemploLocal(),jan=ex.tarifarios[0],abr=ex.tarifarios[1];
  const dez=clone(jan),dc=dez.consumo.fixo;dc.potencias[0].tar=c(0.1239,23);dc.energias[0].consumo.tar=cv(0.0116);
  const casa={cliente:ex.cliente,lei:ex.lei};
  const empresa={cliente:{...clone(ex.cliente),empresa:true},
    lei:{tabela:'2026-01-01',dgeg:c(0.35,23),cav:{...c(2.85,6),cobranca:'mes'},iec_eur_kwh:c(0.001,23)}};
  const iva={reduzido_pct:6,normal_pct:23},data=20260415;
  return[
   {id:'abril',titulo:'Fatura de abril: 20,70 kVA, simples, 31 dias',esperado:170.35,
    nota:'Esta fatura arredonda cada linha ao cêntimo, e multiplica os kWh com as décimas que não mostra. As contas daqui são exatas e arredondam só no fim, por isso podem diferir em 1 ou 2 cêntimos.',
    cen:{ciclo:'diario',cliente:empresa,iva,data,trocos:[{rotulo:'10/03 a 09/04',tar:abr,dias:31,meses:1,consumo:{simples:378000,diario:{vazio:109000,ponta:64000,cheia:205000}}}]}},
   {id:'janeiro',titulo:'Fatura de janeiro: 6,90 kVA, simples, a TAR muda a 1 de janeiro',esperado:137.93,
    nota:'Esta fatura soma os valores exatos e arredonda no fim, como as daqui. A TAR muda a meio, e o limite do IVA reduzido conta-se em cada troço (73 + 133 kWh). O ensaio usa dois troços para provar a conta; as contas de um mês usam só o preço que estiver gravado.',
    cen:{ciclo:'diario',cliente:casa,iva,data,trocos:[
      {rotulo:'21/12 a 31/12',tar:dez,dias:11,meses:1,consumo:{simples:372000,diario:{vazio:0,ponta:0,cheia:372000}}},
      {rotulo:'01/01 a 20/01',tar:jan,dias:20,meses:0,consumo:{simples:600000,diario:{vazio:0,ponta:0,cheia:600000}}}]}}];
}
return{OPCOES,PERIODOS,ROT,MAX_TARIFARIOS,MAX_NOME,VERSAO_ESQUEMA,PARTES,clone,c,ck,okNum,nomeQueCabe,
  potenciasDaLei,tarDaPotencia,tarDaEnergia,lerLigacao,clienteDoModelo,dgegDoModelo,normalizarLei,limparLei,
  energiaDoModelo,potenciaDoModelo,energiaNoutraOpcao,novoConsumo,novoExcedente,novoTarifario,normalizar,limpar,
  preparar,U,semIva,emCentimos,ivaDaTarDaPotencia,dataDasContas,dataNum,contasDoConsumo,contasDoExcedente,calcular,ganhoMinimo,valoresDaTabela,diferencasDaTabela,
  ofertaParaCliente,exemploLocal,exemploRemoto,ensaios,fmtKva};
})();

// ───────────── os tarifários do Mostrador, partilhados pelos Custos e pelos Tarifários ─────────────
// Lêem-se pelo descarregar do armazenamento, com o modelo da região (/api/dinheiro/modelo), e o local
// grava-se inteiro pela rota do dinheiro, que o valida antes de gravar. Na página, os dois atuais vão marcados
// em cada tarifário (atual_consumo, atual_excedente); no ficheiro, são as posições no cliente. Os consumos são
// as grandezas da agregacao_energia (a fatura até hoje e a estimativa); um intervalo qualquer faz-se no
// browser, pelos registos (provisório: o núcleo).
Pulso.tarifarios = (() => {
  const P = Pulso, D = Pulso.dinheiro;
  let local = null, remotos = null, modelo = null, recusado = null;
  async function ficheiro(nome) {
    try { return JSON.parse(await P.api.texto('/api/descarregar?nome=' + nome)); }
    catch (e) { if (/^404/.test(e.message)) return null; throw e; }
  }
  async function carregar(forcar) {
    if (local && !forcar) return { local, remotos, modelo };
    await D.preparar();
    const [l, r, m] = await Promise.all([ficheiro('tarifarios_local.json'), ficheiro('tarifarios_remoto.json'), P.api.json('/api/dinheiro/modelo')]);
    modelo = m;
    // Um ficheiro de outro esquema não se converte: o Mostrador recusa-o, e o atual refaz-se nos passos.
    recusado = l && l.versao_esquema !== D.VERSAO_ESQUEMA ? l.versao_esquema : null;
    if (l && !recusado && l.cliente && Array.isArray(l.tarifarios)) {
      local = { cliente: l.cliente, lei: l.lei, tarifarios: l.tarifarios.map((t, i) => ({ ...t, atual_consumo: i === l.cliente.atual_consumo, atual_excedente: i === l.cliente.atual_excedente })) };
    } else local = { ...D.clienteDoModelo(m), tarifarios: [] };
    if (local.cliente.assumir_valores_mais_recentes) atualizarLei(local);
    local.lei = D.normalizarLei(local.lei, m); local.tarifarios.forEach(t => D.normalizar(t, m));
    // As ofertas valem até ao fim do dia valido_ate, na hora legal; sem ele, o Mostrador recusa o ficheiro. Uma lista
    // caducada conta como se não tivesse chegado, até o servidor mandar outra.
    const p = P.hora.partes(P.agoraUtc()), hoje = p.ano * 10000 + p.mes * 100 + p.dia;
    const emVigor = r && D.dataNum(r.valido_ate) > 0 && hoje <= D.dataNum(r.valido_ate);
    const todas = emVigor && r.versao_esquema === D.VERSAO_ESQUEMA && Array.isArray(r.ofertas) ? r.ofertas : [];
    // O Mostrador deita fora as ofertas que não são da região dele; a página mostra o mesmo, sem os indexados,
    // que ainda não se calculam.
    const fixo = t => (t.consumo || t.excedente || {}).tipo === 'fixo';
    remotos = { bons: todas.filter(t => (t.regioes || []).includes(P.mundo.regiao) && fixo(t)), fora: todas.filter(t => !(t.regioes || []).includes(P.mundo.regiao)).length };
    return { local, remotos, modelo };
  }
  const dataHoje = () => D.dataDasContas(P.agoraUtc());
  const haTabelaNova = e => D.dataNum(modelo.tabela.inicio) > D.dataNum(e.lei.tabela);
  // Com "assumir os valores mais recentes", as contas da placa já usam a tabela mais nova: a página mostra os
  // mesmos valores, e o ficheiro fica com eles na gravação seguinte.
  function atualizarLei(e) {
    if (!haTabelaNova(e)) return;
    for (const { k, novo } of D.valoresDaTabela(e, e.tarifarios, modelo.iva, dataHoje())) Object.assign(k, novo);
    e.lei.tabela = modelo.tabela.inicio;
  }
  // O que na tabela mais recente é diferente dos valores do cliente: vazio se não há tabela mais nova.
  const diferencasDaLei = e => haTabelaNova(e) ? D.diferencasDaTabela({ cliente: e.cliente, lei: D.limparLei(e.lei, modelo) }, e.tarifarios, modelo.iva, dataHoje()) : [];
  // O ficheiro local, como o Mostrador o lê: o cliente com as posições dos dois atuais, a lei e os tarifários.
  function ficheiroLocal(estado) {
    const ts = estado.tarifarios, pos = parte => { const i = ts.findIndex(t => t['atual_' + parte] && t[parte]); return i < 0 ? null : i; };
    const { atual_consumo, atual_excedente, ...resto } = estado.cliente;
    return { versao_esquema: D.VERSAO_ESQUEMA, cliente: { atual_consumo: pos('consumo'), atual_excedente: pos('excedente'), ...resto }, lei: D.limparLei(estado.lei, modelo), tarifarios: ts.map(D.limpar) };
  }
  // Com os valores todos iguais aos da tabela mais nova, os do cliente passam a ser dela.
  async function gravar(estado) {
    estado.lei = D.limparLei(estado.lei, modelo);
    if (estado.cliente.assumir_valores_mais_recentes) atualizarLei(estado);
    else if (haTabelaNova(estado) && !diferencasDaLei(estado).length) estado.lei.tabela = modelo.tabela.inicio;
    await P.api.post('/api/dinheiro/tarifarios', JSON.stringify(ficheiroLocal(estado)));
    await carregar(true);
    await P.lerMundo().catch(() => {});   // a opção tarifária segue o atual do consumo
  }
  const atualDe = (parte) => local && local.tarifarios.find(t => t['atual_' + parte] && t[parte]);
  // O que as contas precisam além do tarifário: o cliente e a lei, as taxas da região e a data das contas.
  const contexto = () => ({ cliente: { cliente: local.cliente, lei: D.limparLei(local.lei, modelo) }, iva: modelo.iva, data: dataHoje() });

  // Os consumos de um âmbito da agregacao_energia: base 11600 (a fatura) ou 12400 (a estimativa).
  async function consumosDoMostrador() {
    const ns = [11012, 11013];
    for (const b of [11600, 12400]) ns.push(b, b + 1, b + 2, b + 3, b + 11, b + 12, b + 13, b + 20);
    ns.push(21102, 21202, 21040);
    const { v } = await P.api.estados(ns);
    const de = Date.parse(v[11012]) / 1000, ate = Date.parse(v[11013]) / 1000 + 1, agora = P.agoraUtc();
    const amb = (b, dias) => ({ dias, meses: 1, consumo: { simples: v[b] || 0, diario: { vazio: v[b + 1] || 0, ponta: v[b + 2] || 0, cheia: v[b + 3] || 0 },
      semanal: { vazio: v[b + 11] || 0, ponta: v[b + 12] || 0, cheia: v[b + 13] || 0 }, excedente: v[b + 20] || 0 } });
    const dias = Math.round((ate - de) / 86400), diasAteHoje = Math.max(1, Math.ceil((agora - de) / 86400));
    return { estimativa: amb(12400, dias), atehoje: amb(11600, diasAteHoje), de, ate, totalFatura: v[21102], totalEstimativa: v[21202],
      avaliacao: v[21040] };   // a avaliacaoCustos: o que os Custos abrem
  }
  // Os consumos de um intervalo qualquer, pelos registos: os três períodos nos dois ciclos, e o excedente.
  async function consumosDoIntervalo(de, ate) {
    const R = P.registos;
    const regs = await R.ler('energia', de - 300, Math.min(ate, P.agoraUtc()) + 300);
    const q = R.quartos(regs), cd = await R.classificador('tri_horario', 'diario'), cs = await R.classificador('tri_horario', 'semanal');
    const nome = { V: 'vazio', P: 'ponta', C: 'cheia' };
    // Antes do primeiro registo não há energia: o período começa no primeiro dia inteiro com registos, para os custos
    // fixos contarem os mesmos dias que a energia.
    let primeiro = Infinity; for (const k of q.keys()) if (k * 900 >= de && k * 900 < ate && k * 900 < primeiro) primeiro = k * 900;
    if (primeiro === Infinity) return { dias: 0, meses: 0, de, ate, cortado: true, consumo: null };
    const dia = P.hora.inicioDoDia(primeiro), desde = Math.max(de, dia === primeiro ? dia : P.hora.somarDias(dia, 1)), cortado = desde > de;
    de = desde;
    const c = { simples: 0, diario: { vazio: 0, ponta: 0, cheia: 0 }, semanal: { vazio: 0, ponta: 0, cheia: 0 }, excedente: 0 };
    for (const [k, e] of q) {
      if (k * 900 < de || k * 900 >= ate) continue;
      c.simples += e.c; c.excedente += e.x;
      const a = nome[cd(k)], b = nome[cs(k)]; if (a) c.diario[a] += e.c; if (b) c.semanal[b] += e.c;
    }
    for (const o of [c, c.diario, c.semanal]) for (const k in o) if (typeof o[k] === 'number') o[k] = Math.round(o[k]);
    const dias = Math.round((ate - de) / 86400);
    return { dias, meses: Math.max(1, Math.round(dias * 12 / 365.25)), de, ate, cortado, consumo: c };
  }

  // Os números como no protótipo.
  const fmt = {
    kva: k => k.toLocaleString('pt-PT', { minimumFractionDigits: 2 }) + ' kVA',
    eur: (x, d = 2) => Math.abs(x / 1e11).toLocaleString('pt-PT', { minimumFractionDigits: d, maximumFractionDigits: d }) + ' €',
    eurC: x => Math.abs(D.emCentimos(x) / 100).toLocaleString('pt-PT', { minimumFractionDigits: 2 }) + ' €',
    pr: p => (p / 1e8).toLocaleString('pt-PT', { minimumFractionDigits: 4, maximumFractionDigits: 8 }),
    qtd: (v, u) => v.toLocaleString('pt-PT', { minimumFractionDigits: u === 'kWh' ? 1 : 0, maximumFractionDigits: u === 'kWh' ? 1 : 0 }),
    pct: v => v.toLocaleString('pt-PT') + ' %',
    data: s => s && /^\d{4}-\d\d-\d\d$/.test(s) ? s.split('-').reverse().join('/') : s
  };
  return { carregar, gravar, ficheiroLocal, atualDe, contexto, diferencasDaLei, consumosDoMostrador, consumosDoIntervalo, fmt,
    get local() { return local; }, get remotos() { return remotos; }, get modelo() { return modelo; }, get recusado() { return recusado; } };
})();
