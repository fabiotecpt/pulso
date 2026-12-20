// ============================================================================
//  placa_na_pagina.cpp — O código da placa que a página corre, numa porta em C
//
//  A página usa as mesmas regras da placa, compiladas para WebAssembly num
//  módulo só. Aqui só se lhes dá uma porta em C, por assunto, com números
//  que o JavaScript passa sem BigInt (os VA e os instantes em double, que os
//  guardam exatos):
//    o ICP do motor_eletrico.cpp  a potência contratada recomendada; os
//                                 contadores de tempo vivem aqui, numa
//                                 tabela, e a página diz qual usa
//    o orvalho.h                  o ponto de orvalho de cada quarto de hora
//                                 do gráfico do ambiente
//    o contas_do_dinheiro.cpp     as contas dos tarifários dos Custos, com a
//                                 montagem de cada um pela tabela da lei;
//                                 o tarifário, o cliente e a fatura vivem aqui, um de cada vez, e a
//                                 página enche-os campo a campo
// ============================================================================

#include "contas_do_dinheiro.h"
#include "motor_eletrico.h"
#include "orvalho.h"

#include <string.h>

extern "C" void* memset(void* d, int v, size_t n) {
  unsigned char* p = (unsigned char*)d;
  while (n--) *p++ = (unsigned char)v;
  return d;
}
extern "C" void* memcpy(void* d, const void* s, size_t n) {
  unsigned char*       a = (unsigned char*)d;
  const unsigned char* b = (const unsigned char*)s;
  while (n--) *a++ = *b++;
  return d;
}

#define EXPORTA(nome) extern "C" __attribute__((export_name(#nome)))

//  Chega para 13 escalões × 4 séries × 2 sentidos, com folga.
static const int CONTADORES = 1024;
static ContadorDoIcp contadores[CONTADORES];

static bool valido(int i) { return i >= 0 && i < CONTADORES; }

EXPORTA(icpLimiar) double icpLimiar(int toleranciaEmDecimas, double limiteVa) {
  return (double)eletricoLimiarDoIcp((uint8_t)toleranciaEmDecimas, (int64_t)limiteVa);
}

EXPORTA(icpControlaAsFases) int icpControlaAsFases(double contratadaVa, int soASoma, double contratadaMaximaDaSomaVa) {
  return eletricoIcpControlaAsFases((int64_t)contratadaVa, soASoma != 0, (int64_t)contratadaMaximaDaSomaVa) ? 1 : 0;
}

EXPORTA(icpLimitePorFase) double icpLimitePorFase(double contratadaVa, double potenciaMaximaPorFaseVa, int toleranciaEmDecimas) {
  return (double)eletricoLimiteDoIcpPorFase((int64_t)contratadaVa, (int64_t)potenciaMaximaPorFaseVa, (uint8_t)toleranciaEmDecimas);
}

//  Em ms; −1 abaixo do limiar.
EXPORTA(icpTempoDeDisparoMs) double icpTempoDeDisparoMs(int constanteQ, int toleranciaEmDecimas, double limiteVa, double aparenteVa) {
  return (double)eletricoTempoDeDisparoMs((uint16_t)constanteQ, (uint8_t)toleranciaEmDecimas, (int64_t)limiteVa, (int64_t)aparenteVa);
}

EXPORTA(icpReiniciar) void icpReiniciar(int i) {
  if (valido(i)) memset(&contadores[i], 0, sizeof(ContadorDoIcp));
}

//  Uma leitura nova no contador i. Devolve o instante previsto do disparo, em
//  ms, ou −1 fora do excesso.
EXPORTA(icpAmostrar) double icpAmostrar(int i, double instanteEmMs, double aparenteVa, int constanteQ,
                                        int toleranciaEmDecimas, double limiteVa) {
  if (!valido(i)) return -1;
  ContadorDoIcp& c = contadores[i];
  eletricoAmostrarIcp(c, (int64_t)instanteEmMs, (int64_t)aparenteVa, (uint16_t)constanteQ,
                      (uint8_t)toleranciaEmDecimas, (int64_t)limiteVa);
  return c.emExcesso ? (double)c.disparoPrevistoEmMs : -1;
}

// ---------------------------------------------------------------------------
//  O ambiente
// ---------------------------------------------------------------------------

//  O ponto de orvalho, em °C, da temperatura (°C) e da humidade (%); NaN sem
//  humidade.
EXPORTA(ambPontoDeOrvalho) double ambPontoDeOrvalho(double graus, double humidade) {
  float orvalho = 0.0f;
  return orvalhoPontoDeOrvalho((float)graus, (float)humidade, orvalho) ? (double)orvalho : __builtin_nan("");
}

// ---------------------------------------------------------------------------
//  O dinheiro
// ---------------------------------------------------------------------------
//  Os preços chegam em euros e as taxas em %, tal como no ficheiro, e
//  convertem-se aqui, como na placa. Os valores voltam em 1e-11 € (exatos em
//  double até cerca de 90 000 €).

static ConsumoFixo        dinConsumo;
static CustoDoTarifario   dinPrecoDoExcedente;
static AcumuladorDaFatura dinFatura;
static TotalDaFatura      dinTotal;
static ContaDoExcedente   dinExcedente;

//  O tarifário tal como vem do ficheiro, numa potência, e o cliente: a página
//  enche-os, e o módulo monta-os (dinMontar) no dinConsumo, como a placa.
static PotenciaDoTarifario dinPotencia;
static EnergiaDoTarifario  dinEnergia;
static ClienteDoDinheiro   dinCliente;
static ReparticaoDoTarifario dinReparticao;

static const uint16_t   DIN_LINHAS = 256;
static LinhaDaFatura    dinLinhas[DIN_LINHAS];
static RegistoDasLinhas dinRegisto;

//  Os custos, pelo lugar: 0 a 2 a potência montada (a TAR, o comercializador,
//  o total); 3 + 3 × período + 0 a 2 a energia montada; 12 a DGEG; 13 a
//  contribuição audiovisual; 14 o IEC; 15 e 16 a repartição dos custos da
//  Tarifa Social, por kWh e por dia; 17 o preço do excedente. Do ficheiro:
//  20 a 22 a potência; 23 + 3 × período + 0 a 2 a energia; 40 e 41 a
//  repartição do tarifário, por kWh e por dia; 42 a DGEG; 43 a contribuição
//  audiovisual; 44 o IEC.
static CustoDoTarifario* dinCustoNoLugar(int lugar) {
  if (lugar >= 0 && lugar <= 2) {
    CustoDoTarifario* p[] = {&dinConsumo.potenciaTar, &dinConsumo.potenciaFornecedor, &dinConsumo.potenciaTotal};
    return p[lugar];
  }
  if (lugar >= 3 && lugar < 3 + 3 * CONTAS_PERIODOS_MAXIMOS) {
    PrecoDaEnergia& e = dinConsumo.energia[(lugar - 3) / 3];
    CustoDoTarifario* p[] = {&e.tar, &e.fornecedor, &e.total};
    return p[(lugar - 3) % 3];
  }
  if (lugar >= 20 && lugar <= 22) {
    CustoDoTarifario* p[] = {&dinPotencia.tar, &dinPotencia.fornecedor, &dinPotencia.total};
    return p[lugar - 20];
  }
  if (lugar >= 23 && lugar < 23 + 3 * CONTAS_PERIODOS_MAXIMOS) {
    PrecoDaEnergia& e = dinEnergia.periodo[(lugar - 23) / 3];
    CustoDoTarifario* p[] = {&e.tar, &e.fornecedor, &e.total};
    return p[(lugar - 23) % 3];
  }
  switch (lugar) {
    case 12: return &dinConsumo.dgeg;
    case 13: return &dinConsumo.cav;
    case 14: return &dinConsumo.iec;
    case 15: return &dinConsumo.tarifaSocialKwh;
    case 16: return &dinConsumo.tarifaSocialDia;
    case 17: return &dinPrecoDoExcedente;
    case 40: return &dinReparticao.kwh;
    case 41: return &dinReparticao.dia;
    case 42: dinCliente.pagaDgeg = true; return &dinCliente.dgeg;
    case 43: dinCliente.pagaCav = true; return &dinCliente.cav;
    case 44: dinCliente.pagaIec = true; return &dinCliente.iec;
    default: return nullptr;
  }
}

//  O cliente, sem nada pago: os valores da lei dele (42 a 44) entram pelo dinCusto,
//  e só os que entram se pagam. A tabela em AAAAMMDD, 0 sem data.
EXPORTA(dinCliente) void dinClienteNovo(int empresa, double ivaReduzidoKwh30Dias, int tarifaSocial,
                                        int assumirMaisRecentes, int tabela) {
  memset(&dinCliente, 0, sizeof(dinCliente));
  dinCliente.empresa              = empresa != 0;
  dinCliente.ivaReduzidoKwh30Dias = (uint32_t)contasArredondar(ivaReduzidoKwh30Dias);
  dinCliente.tarifaSocial         = tarifaSocial != 0;
  dinCliente.assumirMaisRecentes  = assumirMaisRecentes != 0;
  dinCliente.tabela               = tabela;
}

//  Uma potência e uma energia novas, do ficheiro, sem custos; a potência
//  começa o tarifário, e por isso também sem repartição.
EXPORTA(dinPotencia) void dinPotenciaNova(double kva, int separarTar) {
  memset(&dinPotencia, 0, sizeof(dinPotencia));
  memset(&dinReparticao, 0, sizeof(dinReparticao));
  dinPotencia.kvaMilesimos = (uint32_t)contasArredondar(kva * 1000.0);
  dinPotencia.separarTar   = separarTar != 0;
}
EXPORTA(dinEnergia) void dinEnergiaNova(int separarTar) {
  memset(&dinEnergia, 0, sizeof(dinEnergia));
  dinEnergia.separarTar = separarTar != 0;
}

//  Um custo: o valor em €, o IVA em %, a taxa reduzida (negativa quando não a
//  tem) e a cobrança (0 ao mês, 1 ao dia).
EXPORTA(dinCusto) void dinCusto(int lugar, double euros, double ivaPct, double ivaReduzidoPct, int ivaIncluido,
                                int cobranca) {
  CustoDoTarifario* k = dinCustoNoLugar(lugar);
  if (k == nullptr) return;
  memset(k, 0, sizeof(*k));
  k->valor       = contasParaOitoCasas(euros);
  k->ivaPct      = contasParaCentesimos(ivaPct);
  k->ivaIncluido = ivaIncluido != 0;
  k->temReduzido = ivaReduzidoPct >= 0;
  if (k->temReduzido) k->ivaReduzidoPct = contasParaCentesimos(ivaReduzidoPct);
  k->cobranca = cobranca ? COBRANCA_AO_DIA : COBRANCA_AO_MES;
}

//  Um preço de uma oferta: só o valor e se traz o IVA; as taxas são as da
//  região, em % (a reduzida negativa onde não a há).
EXPORTA(dinCustoDaOferta) void dinCustoDaOferta(int lugar, double euros, int ivaIncluido, double ivaPct,
                                                double ivaReduzidoPct) {
  CustoDoTarifario* k = dinCustoNoLugar(lugar);
  if (k == nullptr) return;
  *k = contasCustoDaOferta(contasParaOitoCasas(euros), ivaIncluido != 0, contasParaCentesimos(ivaPct),
                           ivaReduzidoPct >= 0 ? (int32_t)contasParaCentesimos(ivaReduzidoPct) : -1);
}

//  A taxa da TAR da potência, em %: a reduzida até 3,45 kVA, a normal acima.
EXPORTA(dinIvaDaTarDaPotencia) double dinIvaDaTarDaPotencia(double kva, double reduzidoPct, double normalPct) {
  return contasIvaDaTarDaPotencia((uint32_t)contasArredondar(kva * 1000.0), contasParaCentesimos(reduzidoPct),
                                  contasParaCentesimos(normalPct)) / 100.0;
}

static const TabelaDaLei* dinTabelaDe(int data) { return contasTabelaDaLei(data > 0 ? data : 99991231); }

//  Monta no tarifário das contas a potência e a energia do ficheiro, com o
//  cliente e a tabela da lei da data das contas (AAAAMMDD), como a placa.
EXPORTA(dinMontar) void dinMontar(int opcao, int oferta, int data) {
  contasMontarConsumo((OpcaoDoTarifario)opcao, dinPotencia, dinEnergia, dinReparticao, oferta != 0, dinCliente,
                      dinTabelaDe(data), dinConsumo);
}

//  Uma oferta que passa a tarifário do cliente: com a tarifa social, a TAR
//  social na potência e na energia do ficheiro (lê-se depois pelo dinLido).
EXPORTA(dinOfertaParaCliente) void dinOfertaParaCliente(int opcao, int data) {
  contasOfertaParaCliente((OpcaoDoTarifario)opcao, dinPotencia, dinEnergia, dinCliente, dinTabelaDe(data));
}

//  Um campo de um custo, pelo lugar: 0 o valor (1e-8 €), 1 o IVA (%), 2 o
//  IVA reduzido (%; −1 sem ele), 3 se o IVA vem incluído, 4 a cobrança.
EXPORTA(dinLido) double dinLido(int lugar, int campo) {
  const CustoDoTarifario* k = dinCustoNoLugar(lugar >= 42 ? -1 : lugar);
  if (k == nullptr) return 0;
  switch (campo) {
    case 0:  return (double)k->valor;
    case 1:  return k->ivaPct / 100.0;
    case 2:  return k->temReduzido ? k->ivaReduzidoPct / 100.0 : -1;
    case 3:  return k->ivaIncluido ? 1 : 0;
    default: return k->cobranca == COBRANCA_AO_DIA ? 1 : 0;
  }
}

//  Se a potência e a energia montadas trazem a TAR à parte.
EXPORTA(dinMontadoSepara) int dinMontadoSepara(int energia) {
  return (energia ? dinConsumo.separarTarDaEnergia : dinConsumo.separarTarDaPotencia) ? 1 : 0;
}

//  O preço do excedente (lugar 17) nas contas: numa oferta, com a taxa do
//  atual do excedente, em % (negativa sem atual).
EXPORTA(dinPrecoDoExcedenteNasContas) void dinPrecoDoExcedenteNasContas(int oferta, double ivaDoAtualPct) {
  CustoDoTarifario atual = {};
  atual.ivaPct           = ivaDoAtualPct >= 0 ? contasParaCentesimos(ivaDoAtualPct) : 0;
  dinPrecoDoExcedente    = contasPrecoDoExcedente(dinPrecoDoExcedente, oferta != 0, ivaDoAtualPct >= 0 ? &atual : nullptr);
}

//  O ganho mínimo de uma alternativa, em 1e-11 €.
EXPORTA(dinGanhoMinimo) double dinGanhoMinimo() { return (double)CONTAS_GANHO_MINIMO; }

//  A data (AAAAMMDD) de um instante UTC, como a placa a dá às contas.
EXPORTA(dinDataDeUtc) int dinDataDeUtc(double utc) { return contasDataDeUtc((int64_t)utc); }

//  A data (AAAAMMDD) da tabela da lei das contas nesta data.
EXPORTA(dinTabelaDaLei) int dinTabelaDaLei(int data) { return dinTabelaDe(data)->inicio; }

//  Uma fatura nova, com as linhas.
EXPORTA(dinComecar) void dinComecar() {
  contasComecar(dinFatura);
  dinRegisto.linhas      = dinLinhas;
  dinRegisto.maximo      = DIN_LINHAS;
  dinRegisto.quantas     = 0;
  dinRegisto.transbordou = false;
  dinFatura.registo      = &dinRegisto;
}

//  Soma à fatura o consumo do tarifário com esta energia (Wh, já no ciclo da
//  conta). Devolve quantas linhas a fatura tem.
EXPORTA(dinSomar) int dinSomar(int dias, int meses, double simplesWh, double vazioWh, double pontaWh, double cheiaWh) {
  EnergiaDaConta e = {(uint16_t)dias, (uint8_t)meses, (int64_t)simplesWh, (int64_t)vazioWh, (int64_t)pontaWh,
                      (int64_t)cheiaWh};
  contasSomarConsumo(dinFatura, dinConsumo, e);
  return dinRegisto.quantas;
}

//  Fecha a fatura e devolve o total; a base e o IVA ficam em dinTotalParte.
//  NaN quando a conta não vale (taxas ou linhas a mais).
EXPORTA(dinFechar) double dinFechar() {
  dinTotal = contasFechar(dinFatura);
  if (dinFatura.transbordou || dinRegisto.transbordou) return __builtin_nan("");
  return (double)dinTotal.total;
}

//  0 a base, 1 o IVA, 2 o total.
EXPORTA(dinTotalParte) double dinTotalParte(int parte) {
  return parte == 0 ? (double)dinTotal.base : parte == 1 ? (double)dinTotal.iva : (double)dinTotal.total;
}

//  As taxas de IVA da fatura: quantas, e de cada uma a taxa (em %) e a base.
EXPORTA(dinTaxas) int dinTaxas() { return dinFatura.quantas; }
EXPORTA(dinTaxa) double dinTaxa(int i) { return (i >= 0 && i < dinFatura.quantas) ? dinFatura.taxas[i] / 100.0 : 0; }
EXPORTA(dinBaseDaTaxa) double dinBaseDaTaxa(int i) {
  return (i >= 0 && i < dinFatura.quantas) ? (double)dinFatura.bases[i] : 0;
}

//  Um campo da linha i: 0 o tipo, 1 o período, 2 a unidade, 3 se é a parte
//  reduzida, 4 a taxa (em %), 5 a quantidade, 6 o preço (1e-8 €), 7 a base.
EXPORTA(dinLinha) double dinLinha(int i, int campo) {
  if (i < 0 || i >= dinRegisto.quantas) return 0;
  const LinhaDaFatura& l = dinLinhas[i];
  switch (campo) {
    case 0:  return l.tipo;
    case 1:  return l.periodo;
    case 2:  return l.unidade;
    case 3:  return l.reduzido ? 1 : 0;
    case 4:  return l.taxa / 100.0;
    case 5:  return (double)l.quantidade;
    case 6:  return (double)l.preco;
    default: return (double)l.base;
  }
}

//  O excedente destes Wh com o preço do lugar 17: devolve o valor; a base e
//  o IVA ficam em dinExcedenteParte.
EXPORTA(dinExcedente) double dinExcedenteDe(double wh) {
  dinExcedente = contasDoExcedente(dinPrecoDoExcedente, (int64_t)wh);
  return (double)dinExcedente.valor;
}

//  0 a base, 1 o IVA, 2 o valor; 3 o preço sem IVA (1e-8 €).
EXPORTA(dinExcedenteParte) double dinExcedenteParte(int parte) {
  switch (parte) {
    case 0:  return (double)dinExcedente.base;
    case 1:  return (double)dinExcedente.iva;
    case 2:  return (double)dinExcedente.valor;
    default: return (double)contasSemIva(dinPrecoDoExcedente);
  }
}

//  O preço sem IVA de um custo, em 1e-8 €, para os Tarifários o mostrarem.
EXPORTA(dinSemIva) double dinSemIva(double euros, double ivaPct, int ivaIncluido) {
  CustoDoTarifario k = {};
  k.valor            = contasParaOitoCasas(euros);
  k.ivaPct           = contasParaCentesimos(ivaPct);
  k.ivaIncluido      = ivaIncluido != 0;
  return (double)contasSemIva(k);
}

//  € → 1e-8 €, como a placa lê o ficheiro.
EXPORTA(dinParaOitoCasas) double dinParaOitoCasas(double euros) { return (double)contasParaOitoCasas(euros); }

//  Um valor em 1e-11 € arredondado ao cêntimo, como a placa.
EXPORTA(dinEmCentimos) double dinEmCentimos(double valor) { return (double)contasEmCentimos((int64_t)valor); }
