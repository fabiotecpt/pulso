// ============================================================================
//  contas_do_dinheiro.h — As contas de um tarifário, puras
//
//  É PURO: não conhece o Arduino, o FreeRTOS, as tarefas nem as tabelas. Só
//  inteiros, para dar o mesmo na placa, no PC (o ensaio das faturas) e, mais
//  tarde, no browser (o motor em WebAssembly, para um intervalo qualquer).
//
//  É A CONTA DO PROTÓTIPO DA PÁGINA (pasta pagina), portada
//  tal como está: as linhas não se arredondam, e o total arredonda-se só no
//  fim, ao cêntimo. O IVA soma-se por taxa: a base de cada taxa vezes a taxa.
//
//  AS UNIDADES, todas inteiras:
//    preço       1e-8 € (por kWh, por dia ou por mês): 8 casas, porque a
//                repartição da Tarifa Social tem 7
//    energia     Wh
//    valor       1e-11 €: Wh × 1e-8 €/kWh, ou dias × 1000 × 1e-8 €/dia
//    IVA         centésimos de ponto percentual (23 % = 2300)
//    potência    milésimos de kVA
//
//  O porquê: documentação do dinheiro, 21.
// ============================================================================

#pragma once

#include <stdint.h>
#include <stddef.h>

// ---------------------------------------------------------------------------
//  O tarifário
// ---------------------------------------------------------------------------

enum OpcaoDoTarifario : uint8_t {
  TARIFARIO_SIMPLES     = 0,
  TARIFARIO_BI_HORARIO  = 1,
  TARIFARIO_TRI_HORARIO = 2
};

enum CobrancaDoCusto : uint8_t {
  COBRANCA_AO_MES = 0,   // um mês inteiro por fatura
  COBRANCA_AO_DIA = 1    // por cada dia da fatura
};

//  Os períodos de cada opção, pela ordem do ficheiro: o simples tem um (a
//  energia toda); o bi, o vazio e o fora de vazio; o tri, o vazio, a ponta e a
//  cheia.
static const uint8_t CONTAS_PERIODOS_MAXIMOS = 3;
uint8_t contasPeriodosDaOpcao(OpcaoDoTarifario opcao);

//  Um custo, com o seu IVA. A taxa reduzida só nos custos por kWh sujeitos ao
//  limite do IVA reduzido (a energia, a TAR da energia e a repartição dos
//  custos da Tarifa Social por kWh).
struct CustoDoTarifario {
  int64_t         valor;            // 1e-8 €
  uint16_t        ivaPct;           // centésimos de %
  uint16_t        ivaReduzidoPct;   // centésimos de %; só com temReduzido
  bool            ivaIncluido;      // o valor já traz o IVA
  bool            temReduzido;
  CobrancaDoCusto cobranca;         // só na DGEG e na contribuição audiovisual
};

//  O preço de um período: a TAR e o comercializador à parte, ou o total.
struct PrecoDaEnergia {
  CustoDoTarifario tar;
  CustoDoTarifario fornecedor;
  CustoDoTarifario total;
};

//  A parte do consumo de um tarifário fixo: a opção, a potência, a energia e
//  as taxas.
struct ConsumoFixo {
  OpcaoDoTarifario opcao;
  uint32_t         kvaMilesimos;
  bool             separarTarDaPotencia;
  CustoDoTarifario potenciaTar, potenciaFornecedor, potenciaTotal;   // por dia
  bool             separarTarDaEnergia;
  PrecoDaEnergia   energia[CONTAS_PERIODOS_MAXIMOS];                 // por kWh
  uint32_t         ivaReduzidoKwh30Dias;                             // 0 = sem IVA diferenciado
  CustoDoTarifario dgeg;              // ao mês ou ao dia
  CustoDoTarifario cav;               // ao mês ou ao dia
  CustoDoTarifario iec;               // por kWh
  CustoDoTarifario tarifaSocialKwh;   // por kWh
  CustoDoTarifario tarifaSocialDia;   // por dia
};

// ---------------------------------------------------------------------------
//  A energia de uma conta
// ---------------------------------------------------------------------------
//  Os baldes de um âmbito (o mês até hoje, a estimativa), já no ciclo em que se
//  faz a conta: o vazio, a ponta e a cheia desse ciclo, e o simples à parte.
struct EnergiaDaConta {
  uint16_t dias;        // da fatura: os decorridos, ou os do mês de faturação
  uint8_t  meses;       // os custos mensais: um mês inteiro por fatura
  int64_t  simplesWh;
  int64_t  vazioWh;
  int64_t  pontaWh;
  int64_t  cheiaWh;
};

// ---------------------------------------------------------------------------
//  As contas
// ---------------------------------------------------------------------------

//  As linhas de uma fatura, para quem as mostra (a página, no detalhe de cada
//  conta). A placa não as guarda: o registo é opcional, e sem ele a conta é a
//  mesma.
enum TipoDaLinha : uint8_t {
  LINHA_POTENCIA_TAR        = 0,
  LINHA_POTENCIA_FORNECEDOR = 1,
  LINHA_POTENCIA_TOTAL      = 2,
  LINHA_ENERGIA_TAR         = 3,   // com o período
  LINHA_ENERGIA_FORNECEDOR  = 4,
  LINHA_ENERGIA_TOTAL       = 5,
  LINHA_DGEG                = 6,
  LINHA_IEC                 = 7,
  LINHA_TARIFA_SOCIAL_KWH   = 8,
  LINHA_TARIFA_SOCIAL_DIA   = 9,
  LINHA_CAV                 = 10
};

enum UnidadeDaLinha : uint8_t {
  UNIDADE_DIAS  = 0,
  UNIDADE_MESES = 1,
  UNIDADE_WH    = 2
};

struct LinhaDaFatura {
  TipoDaLinha    tipo;
  uint8_t        periodo;      // o índice na opção, só nas da energia
  UnidadeDaLinha unidade;
  bool           reduzido;     // a parte dos kWh à taxa reduzida
  uint16_t       taxa;         // centésimos de %
  int64_t        quantidade;   // dias, meses ou Wh
  int64_t        preco;        // 1e-8 €, sem IVA
  int64_t        base;         // 1e-11 €
};

struct RegistoDasLinhas {
  LinhaDaFatura* linhas;
  uint16_t       maximo;
  uint16_t       quantas;
  bool           transbordou;  // mais linhas do que cabem: as que faltam não se mostram
};

//  As bases de cada taxa de IVA de uma fatura. Uma fatura pode juntar várias
//  contas (o ensaio de janeiro junta dois troços, com a TAR a mudar a meio).
static const uint8_t CONTAS_TAXAS_MAXIMAS = 8;
struct AcumuladorDaFatura {
  uint16_t          taxas[CONTAS_TAXAS_MAXIMAS];
  int64_t           bases[CONTAS_TAXAS_MAXIMAS];   // 1e-11 €
  uint8_t           quantas;
  bool              transbordou;                   // mais taxas do que cabem: a conta não vale
  RegistoDasLinhas* registo;                       // nullptr na placa; contasComecar põe-no a nullptr
};

//  O total de uma fatura: a base, o IVA e os dois juntos, em 1e-11 €.
struct TotalDaFatura {
  int64_t base;
  int64_t iva;
  int64_t total;
};

void contasComecar(AcumuladorDaFatura& fatura);

//  Soma à fatura a parte do consumo de um tarifário, com esta energia.
void contasSomarConsumo(AcumuladorDaFatura& fatura, const ConsumoFixo& consumo, const EnergiaDaConta& energia);

//  O IVA de cada taxa, sobre a soma das bases dela, e o total.
TotalDaFatura contasFechar(const AcumuladorDaFatura& fatura);

//  O excedente: a base sem IVA, o IVA e o valor, em 1e-11 €. O IVA do
//  excedente entrega-o o comercializador ao Estado por conta do cliente, e por
//  isso é uma despesa dele: o valor é a base menos o IVA.
struct ContaDoExcedente {
  int64_t base;
  int64_t iva;
  int64_t valor;
};
ContaDoExcedente contasDoExcedente(const CustoDoTarifario& preco, int64_t wh);

//  Um valor em 1e-11 €, arredondado ao cêntimo (metade para longe do zero).
int64_t contasEmCentimos(int64_t valor);

//  O preço sem IVA de um custo, em 1e-8 €: o próprio, ou tirado o IVA.
int64_t contasSemIva(const CustoDoTarifario& custo);

//  Os números do ficheiro dos tarifários para as unidades das contas, iguais
//  na placa e na página: um real arredondado ao inteiro mais próximo, metade
//  para longe do zero (como o llround, mas sem a biblioteca C).
int64_t  contasArredondar(double v);
int64_t  contasParaOitoCasas(double euros);         // € → 1e-8 €
uint16_t contasParaCentesimos(double percentagem);  // % → centésimos de %

//  O limite do IVA reduzido para estes dias, em Wh: o do tarifário × dias / 30,
//  em kWh inteiros, por defeito. Zero sem IVA diferenciado.
int64_t contasLimiteDoIvaReduzidoWh(const ConsumoFixo& consumo, uint16_t dias);

//  O consumo por hora da energia num período (o índice na opção), com esta
//  potência, em milésimos de €/h, com IVA: a taxa reduzida ou a normal. Só a
//  energia: a potência e as taxas não dependem do que se gasta agora.
int64_t contasConsumoPorHora(const ConsumoFixo& consumo, uint8_t periodo, bool ivaReduzido, int64_t watts);

//  O excedente por hora com esta potência injetada, em milésimos de €/h, já
//  sem o IVA (a base menos o IVA).
int64_t contasExcedentePorHora(const CustoDoTarifario& preco, int64_t watts);
