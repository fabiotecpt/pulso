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

// ---------------------------------------------------------------------------
//  As regras da lei e a tabela dos valores da lei
// ---------------------------------------------------------------------------

//  Sem valor: o que a tabela não tem.
static const int64_t CONTAS_SEM_VALOR = -9223372036854775807LL - 1;

//  As fronteiras da lei, em milésimos de kVA: até 3,45 kVA a TAR da potência
//  paga a taxa reduzida e o comercializador a normal; acima de 6,9 kVA não há
//  IVA reduzido no consumo.
static const uint32_t CONTAS_TAR_SEPARADA_ATE_KVA = 3450;
static const uint32_t CONTAS_IVA_REDUZIDO_ATE_KVA = 6900;

//  Só é melhor uma alternativa que ganhe mais de um cêntimo (1e-11 €).
static const int64_t CONTAS_GANHO_MINIMO = 1000000000LL;

//  A TAR de uma potência, €/dia: a normal e a social (sem valor se não há).
struct TarDaPotencia {
  uint32_t kvaMilesimos;
  int64_t  normal;
  int64_t  social;
};

//  A TAR da energia de uma faixa de potências, €/kWh, por opção e período
//  (pela ordem das contas); sem valor onde a opção não existe. A social só
//  até socialAteKvaMilesimos.
struct TarDaEnergia {
  uint32_t ateKvaMilesimos;
  uint32_t socialAteKvaMilesimos;
  int64_t  normal[3][CONTAS_PERIODOS_MAXIMOS];
  int64_t  social[3][CONTAS_PERIODOS_MAXIMOS];
};

//  Uma tabela da lei: a data do primeiro dia (AAAAMMDD), a TAR, e a DGEG de
//  casa e de empresa e a contribuição audiovisual, ao mês, e o IEC por kWh.
//  Os preços sem IVA, em 1e-8 €. As tabelas estão no tabela_da_lei.h.
static const uint8_t CONTAS_POTENCIAS_DA_TABELA = 16;
static const uint8_t CONTAS_FAIXAS_DA_TABELA    = 2;
struct TabelaDaLei {
  int32_t       inicio;
  uint8_t       potencias;
  TarDaPotencia potencia[CONTAS_POTENCIAS_DA_TABELA];
  uint8_t       faixas;
  TarDaEnergia  energia[CONTAS_FAIXAS_DA_TABELA];
  int64_t       dgegCasa;
  int64_t       dgegEmpresa;
  int64_t       cav;
  int64_t       iec;
};

//  A data (AAAAMMDD) de um instante UTC.
int32_t contasDataDeUtc(int64_t utc);

//  A tabela das contas nesta data: a que já vale, ou, se nenhuma vale ainda,
//  a mais recente.
const TabelaDaLei* contasTabelaDaLei(int32_t data);

//  As potências são só as da lei: as da tabela mais recente.
bool contasPotenciaDaLei(uint32_t kvaMilesimos);

//  A TAR da potência nesta tabela, ou nullptr se a tabela não a tem.
const TarDaPotencia* contasTarDaPotencia(const TabelaDaLei* tabela, uint32_t kvaMilesimos);

//  A TAR da energia nesta potência, opção e período, normal ou social; sem
//  valor se a tabela não a tem.
int64_t contasTarDaEnergia(const TabelaDaLei* tabela, uint32_t kvaMilesimos, OpcaoDoTarifario opcao, uint8_t periodo,
                           bool social);

// ---------------------------------------------------------------------------
//  Um tarifário, tal como vem do ficheiro, e o cliente
// ---------------------------------------------------------------------------

//  Uma energia do tarifário: a TAR e o comercializador à parte, ou o total,
//  em cada período.
struct EnergiaDoTarifario {
  bool           separarTar;
  PrecoDaEnergia periodo[CONTAS_PERIODOS_MAXIMOS];
};

//  Uma potência do tarifário, €/dia, e a energia que usa (a posição na lista
//  das energias). A tar traz sempre a taxa de IVA da TAR desta potência,
//  também quando a TAR vem incluída no total.
struct PotenciaDoTarifario {
  uint32_t         kvaMilesimos;
  uint8_t          energia;
  bool             separarTar;
  CustoDoTarifario tar, fornecedor, total;
};

//  A repartição dos custos da Tarifa Social que o comercializador cobra, por
//  kWh e por dia: é de cada tarifário. O que ele não cobra fica a zero.
struct ReparticaoDoTarifario {
  CustoDoTarifario kwh, dia;
};

//  O cliente e os valores da lei dele. O que ele não paga fica com o "paga" a
//  falso. Os valores da lei vêm da tabela com a data "tabela" (AAAAMMDD, 0 sem
//  data).
struct ClienteDoDinheiro {
  bool             empresa;
  uint32_t         ivaReduzidoKwh30Dias;   // 0 = sem IVA diferenciado
  bool             tarifaSocial;
  bool             assumirMaisRecentes;
  int32_t          tabela;
  bool             pagaDgeg, pagaCav, pagaIec;
  CustoDoTarifario dgeg, cav, iec;
};

//  A taxa de IVA da TAR da potência: a reduzida até 3,45 kVA, a normal acima
//  (em centésimos de %).
uint16_t contasIvaDaTarDaPotencia(uint32_t kvaMilesimos, uint16_t reduzido, uint16_t normal);

//  Um preço de uma oferta: o valor, se o IVA vem incluído, e as taxas da
//  região, que a oferta não traz (a reduzida negativa onde não a há).
CustoDoTarifario contasCustoDaOferta(int64_t valor, bool ivaIncluido, uint16_t ivaPct, int32_t ivaReduzidoPct);

//  A parte do consumo de um tarifário numa potência, pronta para as contas.
//  Até 3,45 kVA, só com o total, a TAR sai da tabela, para cada parte ter o
//  seu IVA (a social, num tarifário do cliente com tarifa social, que já a
//  traz no total). Uma oferta ganha a TAR social com a tarifa social do
//  cliente; um tarifário do cliente fica como ele o escreveu, a não ser que
//  ele assuma os valores mais recentes e a tabela seja mais nova do que os
//  dele. Os valores da lei vêm do cliente, ou da tabela mais nova; a
//  repartição, do próprio tarifário.
void contasMontarConsumo(OpcaoDoTarifario opcao, const PotenciaDoTarifario& potencia, const EnergiaDoTarifario& energia,
                         const ReparticaoDoTarifario& reparticao, bool oferta, const ClienteDoDinheiro& cliente,
                         const TabelaDaLei* tabela, ConsumoFixo& destino);

//  Uma oferta que passa a tarifário do cliente, na sua potência: com a tarifa
//  social, a TAR normal dá lugar à social, como nas contas da oferta, porque
//  as do cliente não a trocam (a fatura dele já traz o desconto).
void contasOfertaParaCliente(OpcaoDoTarifario opcao, PotenciaDoTarifario& potencia, EnergiaDoTarifario& energia,
                             const ClienteDoDinheiro& cliente, const TabelaDaLei* tabela);

//  O preço do excedente nas contas: o IVA dele é do cliente, e por isso uma
//  oferta usa a taxa do atual do excedente (0 % sem atual).
CustoDoTarifario contasPrecoDoExcedente(const CustoDoTarifario& preco, bool oferta, const CustoDoTarifario* atual);

//  O consumo por hora da energia num período (o índice na opção), com esta
//  potência, em milésimos de €/h, com IVA: a taxa reduzida ou a normal. Só a
//  energia: a potência e as taxas não dependem do que se gasta agora.
int64_t contasConsumoPorHora(const ConsumoFixo& consumo, uint8_t periodo, bool ivaReduzido, int64_t watts);

//  O excedente por hora com esta potência injetada, em milésimos de €/h, já
//  sem o IVA (a base menos o IVA).
int64_t contasExcedentePorHora(const CustoDoTarifario& preco, int64_t watts);
