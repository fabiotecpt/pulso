// O formato dos tarifários, tal como ficou validado no protótipo dos custos, e as contas, que são as da
// placa em WebAssembly (documentação do dinheiro, 21). O ensaio.js refaz com elas as duas faturas, e o
// gerar_exemplos.js gera os ficheiros de exemplo.
'use strict';
Pulso.dinheiro = (() => {
const fmtKva=k=>k.toLocaleString('pt-PT',{minimumFractionDigits:2})+' kVA';
// Os escalões de BTN e os de BTE até 41,4 kVA; qualquer outra potência escreve-se em "Outra".
const ESCALOES=[1.15,2.3,3.45,4.6,5.75,6.9,10.35,13.8,17.25,20.7,27.6,34.5,41.4];
const OPCOES=['simples','bi_horario','tri_horario'];
const PERIODOS={simples:['consumo'],bi_horario:['vazio','fora_vazio'],tri_horario:['vazio','ponta','cheia']};
const ROT={simples:'Simples',bi_horario:'Bi-horário',tri_horario:'Tri-horário',consumo:'Energia',vazio:'Vazio',fora_vazio:'Fora de vazio',ponta:'Ponta',cheia:'Cheia',diario:'diário',semanal:'semanal',continente:'Continente',madeira:'Madeira',acores:'Açores',mes:'Mensalmente',dia:'Ao dia'};
const MAX_TARIFARIOS=10;
const VERSAO_ESQUEMA=4;

const clone=o=>JSON.parse(JSON.stringify(o));
const c=(v,iva)=>({valor:v,iva_incluido:false,iva_pct:iva});
const ck=(v,iva,red)=>({valor:v,iva_incluido:false,iva_pct:iva,iva_reduzido_pct:red});
const preco=(t,f,tot,iva=23,red=6)=>({tar:ck(t,iva,red),fornecedor:ck(f,iva,red),total:ck(tot,iva,red)});
// O IVA por região: a taxa reduzida e a normal (o IVA.md do projeto).
const IVA_DA_REGIAO={continente:[6,23],madeira:[5,22],acores:[4,16]};
// Até 3,45 kVA, a TAR da potência paga a taxa reduzida e o comercializador a normal: as duas vêm sempre à parte.
const TAR_POT_REDUZIDA_ATE_KVA=3.45;
// Um escalão do modelo: o IVA da potência e a DGEG dependem da potência. Serve também para uma potência escrita à mão.
function escalaoModelo(kva,reg='continente'){const[r,n]=IVA_DA_REGIAO[reg];const tarRed=kva<=TAR_POT_REDUZIDA_ATE_KVA;
  return{kva,separar_tar:tarRed,tar:c(0,tarRed?r:n),fornecedor:c(0,n),total:c(0,n),dgeg:{...c(kva<=6.9?0.07:0.35,n),cobranca:'mes'}}}
// O modelo: os valores pré-preenchidos de um tarifário novo, por região. Vive no firmware, não se edita na página
// e muda com uma atualização do firmware quando a lei mudar. O ficheiro dos tarifários não o leva.
function modeloDeFabrica(reg='continente'){const[r,n]=IVA_DA_REGIAO[reg];return{
  energia_periodo:preco(0,0,0,n,r),iva_reduzido_kwh_30dias:200,iva_reduzido_ate_kva:6.9,
  excedente:{valor:0,iva_incluido:false,iva_pct:0},
  cav:{...c(2.85,r),cobranca:'mes'},
  iec_eur_kwh:c(0.001,n),tarifa_social_eur_kwh:ck(0.0020666,n,r),tarifa_social_eur_dia:c(0,n),regiao:reg}}
function blocoEnergia(op,m,antigo){const b={separar_tar:antigo?antigo.separar_tar:false};
  for(const p of PERIODOS[op])b[p]=antigo&&antigo[p]?antigo[p]:clone(m.energia_periodo);
  if(op==='bi_horario'&&antigo&&!antigo.fora_vazio&&antigo.cheia)b.fora_vazio=antigo.cheia;
  if(op==='simples'&&antigo&&!antigo.consumo&&(antigo.cheia||antigo.fora_vazio))b.consumo=antigo.cheia||antigo.fora_vazio;return b}
function potenciaDoModelo(m,kva){const e=escalaoModelo(kva,m.regiao);const dgeg=e.dgeg;delete e.dgeg;return{potencia:e,dgeg}}
// Um tarifário tem as partes que tem: o consumo, o excedente, ou as duas. Cada parte diz o tipo (fixo ou indexado,
// e o indexado ainda não se calcula) e se depende das duas: uma parte que depende só entra em par com a outra.
// A opção, a potência e as taxas são do consumo. Os locais não guardam regiões; só os remotos as trazem.
function novoConsumo(m,op,kva){const{potencia,dgeg}=potenciaDoModelo(m,kva);
  return{depende_dos_dois:false,tipo:'fixo',opcao:op,fixo:{
    potencia,energia_eur_kwh:blocoEnergia(op,m),iva_reduzido_kwh_30dias:kva<=m.iva_reduzido_ate_kva?m.iva_reduzido_kwh_30dias:0,
    dgeg,cav:clone(m.cav),iec_eur_kwh:clone(m.iec_eur_kwh),tarifa_social_eur_kwh:clone(m.tarifa_social_eur_kwh),tarifa_social_eur_dia:clone(m.tarifa_social_eur_dia)}}}
function novoExcedente(m){return{depende_dos_dois:false,tipo:'fixo',fixo:clone(m.excedente)}}
function novoTarifario(m,partes,op,kva){const t={nome:'',data:'',nota:'',atual_consumo:false,atual_excedente:false};
  if(partes.includes('consumo'))t.consumo=novoConsumo(m,op,kva);
  if(partes.includes('excedente'))t.excedente=novoExcedente(m);return t}
const comExcedente=(m,v,dep=false)=>{const x=novoExcedente(m);x.fixo.valor=v;x.depende_dos_dois=dep;return x};

// A CAV de janeiro vem ao dia: o valor da fatura, 2,85 × 12 / 365,25, com 8 casas.
const CAV_DIA=Math.round(2.85*12/365.25*1e8)/1e8;
function tarifariosDeExemplo(m){
  const jan=novoTarifario(m,['consumo'],'simples',6.9),jc=jan.consumo.fixo;
  Object.assign(jan,{nome:'Fatura de janeiro simples, 6,90 kVA',atual_consumo:true,data:'2026-01-01'});
  Object.assign(jc.potencia,{separar_tar:true,tar:c(0.1270,23),fornecedor:c(0.0883,23)});
  jc.energia_eur_kwh={separar_tar:true,consumo:preco(0.0139,0.0940,0)};
  jc.iec_eur_kwh=c(0,23);jc.cav={...c(CAV_DIA,6),cobranca:'dia'};
  const abr=novoTarifario(m,['consumo'],'simples',20.7),ac=abr.consumo.fixo;
  Object.assign(abr,{nome:'Fatura de abril simples, 20,70 kVA',data:'2026-04-01'});
  Object.assign(ac.potencia,{separar_tar:true,tar:c(1.0309,23),fornecedor:c(1.4740,23)});
  ac.energia_eur_kwh={separar_tar:false,consumo:preco(0,0,0.1505,23,23)};
  ac.tarifa_social_eur_kwh=ck(0.0020666,23,23);
  // A EDP do exemplo compra o excedente só a quem lhe compra a energia: o excedente depende das duas.
  const bi=novoTarifario(m,['consumo'],'bi_horario',6.9),bc=bi.consumo.fixo;
  Object.assign(bi,{nome:'EDP bi-horário, 6,90 kVA',data:'exemplo'});
  bc.potencia.total=c(0.2040,23);bc.energia_eur_kwh={separar_tar:false,vazio:preco(0,0,0.0790),fora_vazio:preco(0,0,0.1350)};bc.cav={...c(CAV_DIA,6),cobranca:'dia'};
  bi.excedente=comExcedente(m,0.06,true);
  const tri=novoTarifario(m,['consumo'],'tri_horario',6.9);Object.assign(tri,{nome:'EDP tri-horário, 6,90 kVA',data:'exemplo'});
  tri.consumo.fixo=clone(bc);tri.consumo.fixo.energia_eur_kwh={separar_tar:false,vazio:preco(0,0,0.0790),ponta:preco(0,0,0.1720),cheia:preco(0,0,0.1240)};
  // Só o excedente: quem lho compra não lhe vende a energia.
  const cop=novoTarifario(m,['excedente'],null,null);Object.assign(cop,{nome:'Coopérnico, energia injetada',data:'exemplo',atual_excedente:true});
  cop.excedente=comExcedente(m,0.04);
  return[jan,abr,bi,tri,cop];
}
// Os tarifários remotos chegam do servidor, no mesmo formato, com as regiões. Estes são inventados.
function remotosDeExemplo(m){
  const a=novoTarifario(m,['consumo'],'simples',6.9);Object.assign(a,{nome:'Galp simples, 6,90 kVA',data:'exemplo',regioes:['continente','madeira','acores']});
  a.consumo.fixo.potencia.total=c(0.2140,23);a.consumo.fixo.energia_eur_kwh={separar_tar:false,consumo:preco(0,0,0.1050)};a.consumo.fixo.cav={...c(CAV_DIA,6),cobranca:'dia'};
  const b=novoTarifario(m,['consumo'],'bi_horario',6.9);Object.assign(b,{nome:'Endesa bi-horário, 6,90 kVA',data:'exemplo',regioes:['continente']});
  b.consumo.fixo.potencia.total=c(0.3000,23);b.consumo.fixo.energia_eur_kwh={separar_tar:false,vazio:preco(0,0,0.0850),fora_vazio:preco(0,0,0.1560)};
  b.excedente=comExcedente(m,0.05);
  const z=clone(b);Object.assign(z,{nome:'EEM bi-horário, 6,90 kVA',regioes:['madeira']});
  const x=novoTarifario(m,['excedente'],null,null);Object.assign(x,{nome:'Iberdrola, energia injetada',data:'exemplo',regioes:['continente']});x.excedente=comExcedente(m,0.045);
  // Um indexado: chega no mesmo ficheiro, mas ainda não se calcula.
  const ix={nome:'Luzboa indexado, 6,90 kVA',data:'exemplo',nota:'',atual_consumo:false,atual_excedente:false,regioes:['continente'],
    consumo:{depende_dos_dois:false,tipo:'indexado',opcao:'simples',indexado:{}}};
  return[a,b,z,x,ix];
}
// ───────────────────────── as contas ─────────────────────────
// As contas são as da placa (contas_do_dinheiro.cpp), em WebAssembly (placa_na_pagina.js): aqui só se lhes
// dão os tarifários, campo a campo, e se lêem as linhas e os totais. Unidades: preço em 1e-8 €; energia em
// Wh; valores em 1e-11 €. O módulo carrega-se com preparar(), antes da primeira conta.
let W=null;
async function preparar(){if(!W)W=await Pulso.placa();return W}
const placa=()=>{if(!W)throw new Error('As contas do dinheiro ainda não foram preparadas (Pulso.dinheiro.preparar()).');return W};
// € → 1e-8 €, e o preço sem IVA, como a placa lê o ficheiro.
const U=v=>placa().dinParaOitoCasas(Number(v));
const semIva=k=>placa().dinSemIva(Number(k.valor),Number(k.iva_pct),k.iva_incluido?1:0);
// Um valor em 1e-11 € arredondado ao cêntimo (metade para longe do zero), como a placa.
const emCentimos=v=>placa().dinEmCentimos(v);
const okNum=v=>typeof v==='number'&&isFinite(v);
// Os lugares dos custos no módulo (placa_na_pagina.cpp).
const LUGAR={pot:{tar:0,fornecedor:1,total:2},energia:(p,parte)=>3+3*p+{tar:0,fornecedor:1,total:2}[parte],dgeg:12,cav:13,iec:14,tsKwh:15,tsDia:16,excedente:17};
// Um custo do ficheiro para o módulo. A taxa reduzida só onde a placa a lê (a energia e a repartição por kWh).
function custo(lugar,k,comReduzido){W.dinCusto(lugar,Number(k.valor),Number(k.iva_pct),comReduzido?Number(k.iva_reduzido_pct):-1,k.iva_incluido?1:0,k.cobranca==='dia'?1:0)}
function carregarConsumo(cs){const f=cs.fixo,op=OPCOES.indexOf(cs.opcao),en=f.energia_eur_kwh;
  W.dinTarifario(op,Number(f.potencia.kva),f.potencia.separar_tar?1:0,en.separar_tar?1:0,Number(f.iva_reduzido_kwh_30dias||0));
  for(const parte of ['tar','fornecedor','total'])custo(LUGAR.pot[parte],f.potencia[parte],false);
  PERIODOS[cs.opcao].forEach((pp,p)=>{for(const parte of ['tar','fornecedor','total'])custo(LUGAR.energia(p,parte),en[pp][parte],true)});
  custo(LUGAR.dgeg,f.dgeg,false);custo(LUGAR.cav,f.cav,false);custo(LUGAR.iec,f.iec_eur_kwh,false);
  custo(LUGAR.tsKwh,f.tarifa_social_eur_kwh,true);custo(LUGAR.tsDia,f.tarifa_social_eur_dia,false)}
// Os nomes das linhas que o módulo devolve, pelo tipo (TipoDaLinha, no contas_do_dinheiro.h).
const UNIDADE=['dias','meses','kWh'];
function nomeDaLinha(tipo,periodo,op,kva){
  if(tipo<=2)return['Potência',[`Tarifa de acesso às redes (TAR), ${fmtKva(kva)}`,`Comercializador, ${fmtKva(kva)}`,`Potência, ${fmtKva(kva)}`][tipo]];
  if(tipo<=5){const pp=PERIODOS[op][periodo],nomeP=op==='simples'?'Energia':`Energia em ${ROT[pp].toLowerCase()}`;
    return['Energia',[`${nomeP}: TAR`,`${nomeP}: comercializador`,nomeP][tipo-3]]}
  return['Taxas',{6:'Taxa de exploração DGEG',7:'Imposto especial de consumo (IEC)',8:'Repartição dos custos da Tarifa Social (por kWh)',
    9:'Repartição dos custos da Tarifa Social (por dia)',10:'Contribuição audiovisual (CAV)'}[tipo]]}
// As contas do consumo. cen = {ciclo, trocos:[{rotulo, tar, dias, meses, consumo}]}; tar é o tarifário, e conta-se a parte
// do consumo dele, com a energia do ciclo da conta. Devolve as linhas, a base de cada taxa de IVA e os totais.
function contasDoConsumo(cen){
  placa();W.dinComecar();
  const linhas=[];let lidas=0;
  for(const t of cen.trocos){
    const cs=t.tar.consumo,tit=cen.trocos.length>1?` (${t.rotulo})`:'';
    carregarConsumo(cs);
    const d=t.consumo[cen.ciclo]||t.consumo.diario;
    const n=W.dinSomar(t.dias,t.meses,t.consumo.simples||0,d.vazio||0,d.ponta||0,d.cheia||0);
    for(;lidas<n;lidas++){const L=c=>W.dinLinha(lidas,c),un=UNIDADE[L(2)];
      const[grupo,nome]=nomeDaLinha(L(0),L(1),cs.opcao,cs.fixo.potencia.kva);
      linhas.push({grupo,descr:nome+(L(3)?' (IVA reduzido)':'')+tit,qtd:un==='kWh'?L(5)/1000:L(5),unid:un,preco:L(6),base:L(7),pct:L(4)})}
  }
  const total=W.dinFechar(),porIva=new Map();
  for(let i=0;i<W.dinTaxas();i++)porIva.set(W.dinTaxa(i),W.dinBaseDaTaxa(i));
  return{linhas,porIva,base:W.dinTotalParte(0),iva:W.dinTotalParte(1),total};
}
// As contas do excedente: o IVA do excedente entrega-o o comercializador por conta do cliente, e é uma despesa
// dele. O que rende é a base sem IVA menos o IVA.
function contasDoExcedente(x,wh){placa();custo(LUGAR.excedente,x.fixo,false);const receita=W.dinExcedente(wh);
  return{kwh:wh/1000,preco:W.dinExcedenteParte(3),pct:x.fixo.iva_pct,base:W.dinExcedenteParte(0),iva:W.dinExcedenteParte(1),receita}}
// O que o ensaio das faturas usa: as faturas não têm excedente.
const calcular=cen=>contasDoConsumo(cen);
// Uma combinação junta o consumo de um tarifário ao excedente de outro, ou do mesmo. Uma parte que depende
// das duas só combina com a outra parte do seu tarifário.
const combina=(oc,ox)=>(!oc.dep||(ox&&ox.t===oc.t))&&(!ox||!ox.dep||ox.t===oc.t);
// ───────────────────────── os ensaios: as duas faturas ─────────────────────────
function ensaios(){
  const ex=tarifariosDeExemplo(modeloDeFabrica());const jan=ex[0],abr=ex[1];
  const dez=clone(jan);dez.consumo.fixo.potencia.tar=c(0.1239,23);dez.consumo.fixo.energia_eur_kwh.consumo.tar=ck(0.0116,23,6);
  return[
   {id:'abril',titulo:'Fatura de abril: 20,70 kVA, simples, 31 dias',esperado:170.35,
    nota:'Esta fatura arredonda cada linha ao cêntimo, e multiplica os kWh com as décimas que não mostra. O Monitor faz as contas exatas e arredonda só no fim, por isso pode diferir em 1 ou 2 cêntimos.',
    cen:{ciclo:'diario',trocos:[{rotulo:'10/03 a 09/04',tar:abr,dias:31,meses:1,consumo:{simples:378000,diario:{vazio:109000,ponta:64000,cheia:205000}}}]}},
   {id:'janeiro',titulo:'Fatura de janeiro: 6,90 kVA, simples, a TAR muda a 1 de janeiro',esperado:137.93,
    nota:'Esta fatura soma os valores exatos e arredonda no fim, como o Monitor. A TAR muda a meio, e o limite do IVA reduzido conta-se em cada troço (73 + 133 kWh). O ensaio usa dois troços para provar a conta; o Monitor usa só o preço que estiver gravado.',
    cen:{ciclo:'diario',trocos:[
      {rotulo:'21/12 a 31/12',tar:dez,dias:11,meses:1,consumo:{simples:372000,diario:{vazio:0,ponta:0,cheia:372000}}},
      {rotulo:'01/01 a 20/01',tar:jan,dias:20,meses:0,consumo:{simples:600000,diario:{vazio:0,ponta:0,cheia:600000}}}]}}];
}
return{ESCALOES,OPCOES,PERIODOS,ROT,MAX_TARIFARIOS,VERSAO_ESQUEMA,clone,c,ck,preco,IVA_DA_REGIAO,TAR_POT_REDUZIDA_ATE_KVA,escalaoModelo,
  modeloDeFabrica,blocoEnergia,potenciaDoModelo,novoConsumo,novoExcedente,novoTarifario,comExcedente,tarifariosDeExemplo,remotosDeExemplo,
  preparar,U,semIva,emCentimos,okNum,contasDoConsumo,contasDoExcedente,calcular,combina,ensaios,fmtKva};
})();

// ───────────── os tarifários do Mostrador, partilhados pelos Custos e pelos Tarifários ─────────────
// Lêem-se pelo descarregar do armazenamento, e o local grava-se inteiro pela rota do dinheiro, que o
// valida antes de gravar. Os consumos são as grandezas da agregacao_energia (a fatura até hoje e a
// estimativa); um intervalo qualquer faz-se no browser, pelos registos (provisório: o núcleo).
Pulso.tarifarios = (() => {
  const P = Pulso, D = P.dinheiro;
  let local = null, remotos = null;
  async function ficheiro(nome) {
    try { return JSON.parse(await P.api.texto('/api/descarregar?nome=' + nome)); }
    catch (e) { if (/^404/.test(e.message)) return null; throw e; }
  }
  async function carregar(forcar) {
    if (local && !forcar) return { local, remotos };
    const [l, r] = await Promise.all([ficheiro('tarifarios_local.json'), ficheiro('tarifarios_remoto.json')]);
    local = l && l.tarifarios ? l : { versao_esquema: D.VERSAO_ESQUEMA, tarifarios: [] };
    const todos = r && r.tarifarios ? r.tarifarios : [];
    // O Mostrador deita fora os remotos que não são da região dele; a página mostra o mesmo.
    remotos = { bons: todos.filter(t => (t.regioes || []).includes(P.mundo.regiao)), fora: todos.filter(t => !(t.regioes || []).includes(P.mundo.regiao)).length };
    return { local, remotos };
  }
  async function gravar(tarifarios) {
    const corpo = JSON.stringify({ versao_esquema: D.VERSAO_ESQUEMA, tarifarios });
    await P.api.post('/api/dinheiro/tarifarios', corpo);
    await carregar(true);
    await P.lerMundo().catch(() => {});   // a opção tarifária segue o atual do consumo
  }
  const atualDe = (parte) => local && local.tarifarios.find(t => t['atual_' + parte] && t[parte]);

  // Os consumos de um âmbito da agregacao_energia: base 11600 (a fatura) ou 12400 (a estimativa).
  async function consumosDoMostrador() {
    const ns = [11012, 11013];
    for (const b of [11600, 12400]) ns.push(b, b + 1, b + 2, b + 3, b + 11, b + 12, b + 13, b + 20);
    ns.push(21102, 21202);
    const { v } = await P.api.estados(ns);
    const de = Date.parse(v[11012]) / 1000, ate = Date.parse(v[11013]) / 1000 + 1, agora = P.agoraUtc();
    const amb = (b, dias) => ({ dias, meses: 1, consumo: { simples: v[b] || 0, diario: { vazio: v[b + 1] || 0, ponta: v[b + 2] || 0, cheia: v[b + 3] || 0 },
      semanal: { vazio: v[b + 11] || 0, ponta: v[b + 12] || 0, cheia: v[b + 13] || 0 }, excedente: v[b + 20] || 0 } });
    const dias = Math.round((ate - de) / 86400), diasAteHoje = Math.max(1, Math.ceil((agora - de) / 86400));
    return { estimativa: amb(12400, dias), atehoje: amb(11600, diasAteHoje), de, ate, totalFatura: v[21102], totalEstimativa: v[21202] };
  }
  // Os consumos de um intervalo qualquer, pelos registos: os três períodos nos dois ciclos, e o excedente.
  async function consumosDoIntervalo(de, ate) {
    const R = P.registos;
    const regs = await R.ler('energia', de - 300, Math.min(ate, P.agoraUtc()) + 300);
    const q = R.quartos(regs), cd = await R.classificador('tri_horario', 'diario'), cs = await R.classificador('tri_horario', 'semanal');
    const nome = { V: 'vazio', P: 'ponta', C: 'cheia' };
    const c = { simples: 0, diario: { vazio: 0, ponta: 0, cheia: 0 }, semanal: { vazio: 0, ponta: 0, cheia: 0 }, excedente: 0 };
    for (const [k, e] of q) {
      if (k * 900 < de || k * 900 >= ate) continue;
      c.simples += e.c; c.excedente += e.x;
      const a = nome[cd(k)], b = nome[cs(k)]; if (a) c.diario[a] += e.c; if (b) c.semanal[b] += e.c;
    }
    for (const o of [c, c.diario, c.semanal]) for (const k in o) if (typeof o[k] === 'number') o[k] = Math.round(o[k]);
    const dias = Math.round((ate - de) / 86400);
    return { dias, meses: Math.max(1, Math.round(dias * 12 / 365.25)), consumo: c };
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
  return { carregar, gravar, atualDe, consumosDoMostrador, consumosDoIntervalo, fmt, get local() { return local; }, get remotos() { return remotos; } };
})();
