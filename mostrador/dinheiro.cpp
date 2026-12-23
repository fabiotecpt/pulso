// ============================================================================
//  dinheiro.cpp — Os euros ao lado da energia
//
//  PAPEL
//    Lê os tarifários dos dois ficheiros do dinheiro e faz, de minuto a minuto,
//    as contas do mês até hoje e da estimativa do mês sobre os baldes da
//    agregacao_energia: o par atual (o atual do consumo e o atual do
//    excedente) e, só na estimativa, o que se ganharia com o melhor consumo,
//    com o melhor excedente e com a melhor combinação. De segundo a segundo,
//    o consumo e o excedente por hora da potência de agora.
//
//  OS TARIFÁRIOS
//    O local é do cliente: até DIN_MAXIMO_DE_LOCAIS, com os dois atuais, e
//    grava-se pela rota do dinheiro, que o valida inteiro antes de o gravar.
//    O remoto é do servidor: substitui-se inteiro, só com ofertas, cada uma
//    com as regiões e as potências numa lista, cada potência a apontar para a
//    sua energia; as de outra região deitam-se fora ao ler. O local tem o
//    cliente (os dois atuais, casa ou empresa, o IVA reduzido e a tarifa
//    social), os valores da lei dele e os tarifários, com uma potência cada
//    (versao_esquema 5). Um tarifário é de consumo ou de excedente, e nunca dos
//    dois. Um indexado lê-se, mas fica fora das contas. Um condicionado entra
//    nelas como os outros: o texto da condição, só das ofertas, e a ligação
//    são para a página. Uma oferta com o so_com_o_mesmo só combina com ofertas
//    da outra energia do mesmo comercializador; os tarifários do cliente
//    combinam com qualquer uma. As potências são só as da lei (a
//    tabela_da_lei.h).
//
//  AS CONTAS são as do contas_do_dinheiro.h, que também monta cada tarifário
//  com a tabela da lei da data das contas. O atual do consumo conta-se no
//  ciclo do contador (9006); os outros bi e tri-horários, nos dois ciclos,
//  porque o preço não muda com o ciclo e os baldes existem nos dois. Uma
//  oferta entra só na potenciaContratada (9004).
//
//  A OPÇÃO DO ATUAL DO CONSUMO é a opção tarifária da erse (10007): a erse
//  lê-a pela dinheiroOpcaoDoAtualDoConsumo, e o dinheiro acorda-a quando muda.
//
//  O porquê: documentação do dinheiro, 21.
// ============================================================================

#include "dinheiro.h"
#include "contas_do_dinheiro.h"
#include "registo.h"
#include "logs.h"
#include "configuracao.h"
#include "armazenamento.h"
#include "relogio.h"
#include "erse.h"
#include "sondagem_mundo.h"
#include "codec_mundo.h"
#include "agregacao_energia.h"
#include "ligacao_remota.h"
#include "rotas.h"

#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#include <math.h>

#define LISTA_DADOS     "dinheiro_dados.h"
#define ESTADO          EstadoDinheiro
#define NOME_DA_TAREFA  "dinheiro"
#define BLOCO_DA_TAREFA BLOCO_DO_DINHEIRO
#define ESTADO_NA_PSRAM true
#include "gerar_tabela.h"

static TaskHandle_t dinheiroHandle = nullptr;

// ---------------------------------------------------------------------------
//  Medidas
// ---------------------------------------------------------------------------

static const int64_t DIN_CADENCIA_MS        = 1000LL;
static const int64_t DIN_CONTAS_DE_MINUTO_MS = 60000LL;

static const uint8_t DIN_MAXIMO_DE_LOCAIS  = 10;
static const uint8_t DIN_MAXIMO_DE_REMOTOS = 30;
static const uint8_t DIN_VERSAO_DO_ESQUEMA = 5;
static const uint8_t DIN_MAXIMO_DE_ENERGIAS = 4;   // por oferta

//  O tamanho máximo de cada ficheiro: 10 tarifários tri-horários escritos com
//  espaços não chegam aos 24 KB; o remoto tem lugar para 30.
static const size_t DIN_TAMANHO_MAXIMO_DO_LOCAL  = 32 * 1024;
static const size_t DIN_TAMANHO_MAXIMO_DO_REMOTO = 64 * 1024;

static const size_t DIN_NOME_MAXIMO = 64;   // bytes, como o dado do nome
static const size_t DIN_NOTA_MAXIMA = 80;   // 40 letras, com acentos
static const size_t DIN_CONDICAO_MAXIMA = 200;   // 100 letras, com acentos
static const size_t DIN_LIGACAO_MAXIMA = 200;    // o endereço do tarifário na internet
static const size_t DIN_COMERCIALIZADOR_MAXIMO = 16;   // um identificador curto: edp, endesa
static const size_t DIN_DATA_MAXIMA = 10;   // AAAA-MM-DD, ou vazia

//  Os limites de um valor lido, para um ficheiro estragado não entrar nas
//  contas: nenhum preço passa dos 10 000 €, nenhum IVA dos 100 %.
static const double DIN_PRECO_MAXIMO  = 10000.0;
static const double DIN_IVA_MAXIMO    = 100.0;
static const double DIN_LIMITE_MAXIMO = 100000.0;   // kWh em 30 dias

static const uint8_t DIN_FICHEIRO_LOCAL  = 1;   // nos logs
static const uint8_t DIN_FICHEIRO_REMOTO = 2;

// ---------------------------------------------------------------------------
//  O modelo
// ---------------------------------------------------------------------------
//  Os valores de partida de um tarifário novo, uma tabela por região. Não se
//  edita na página: é só o ponto de partida, e o cliente escreve por cima o
//  que vem na fatura. Quando a lei mudar, muda com uma atualização do
//  firmware; os tarifários que já existem não mudam.

struct ModeloDaRegiao {
  Regiao      regiao;
  double      ivaReduzidoPct;
  double      ivaNormalPct;
};

//  O IVA por região: a taxa reduzida e a normal.
static const ModeloDaRegiao DIN_MODELOS[] = {
    {REGIAO_CONTINENTE, 6.0, 23.0},
    {REGIAO_MADEIRA,    5.0, 22.0},
    {REGIAO_ACORES,     4.0, 16.0},
};

//  O limite do IVA reduzido no consumo, em kWh por 30 dias, de partida.
static const double DIN_IVA_REDUZIDO_KWH_30_DIAS = 200.0;
//  A repartição dos custos da Tarifa Social, por kWh, de partida.
static const double DIN_TARIFA_SOCIAL_KWH = 0.0020666;
//  A TAR, a DGEG, a contribuição audiovisual e o IEC estão na tabela da lei
//  (contasTabelaDaLei), com as potências.

// ---------------------------------------------------------------------------
//  Os tarifários em memória
// ---------------------------------------------------------------------------

//  Um tarifário do cliente tem uma potência e uma energia; uma oferta (um
//  remoto) tem as potências da lei que quiser, cada uma com a sua energia.
struct TarifarioDoDinheiro {
  char                nome[DIN_NOME_MAXIMO + 1];
  bool                oferta;            // um remoto
  char                comercializador[DIN_COMERCIALIZADOR_MAXIMO + 1];   // só nas ofertas; vazio sem ele
  bool                soComOMesmo;       // só combina com a outra energia do mesmo comercializador
  bool                atualDoConsumo;
  bool                atualDoExcedente;
  bool                temConsumo;
  bool                consumoIndexado;   // ainda não se calcula
  OpcaoDoTarifario    opcao;             // também num consumo indexado
  uint8_t             energias;          // só num consumo fixo
  uint8_t             potencias;
  EnergiaDoTarifario  energia[DIN_MAXIMO_DE_ENERGIAS];
  PotenciaDoTarifario potencia[CONTAS_POTENCIAS_DA_TABELA];
  ReparticaoDoTarifario reparticao;     // dos custos da Tarifa Social
  bool                temExcedente;
  bool                excedenteIndexado;
  CustoDoTarifario    excedente;         // só num excedente fixo; numa oferta, a taxa vem do cliente
};

//  O cliente e os valores da lei dele, do ficheiro local.
static ClienteDoDinheiro dinCliente = {};

//  Na PSRAM: os locais e os remotos, um a seguir ao outro.
static const uint8_t DIN_MAXIMO_DE_TARIFARIOS = DIN_MAXIMO_DE_LOCAIS + DIN_MAXIMO_DE_REMOTOS;
static TarifarioDoDinheiro* dinTarifarios = nullptr;
static uint8_t              dinLocais     = 0;
static uint8_t              dinRemotos    = 0;

//  O que a leitura de um ficheiro apurou.
struct LeituraDosTarifarios {
  uint8_t motivo;          // 0 = aceite
  bool    doTarifario;     // a recusa é de um tarifário, e não do ficheiro inteiro
  uint8_t indice;          // o tarifário que falhou, com doTarifario
  uint8_t aceites;
  uint8_t deOutraRegiao;
  uint8_t indexadas;
  int32_t validoAte;       // AAAAMMDD, o último dia das ofertas; só no remoto
};

//  Os motivos de uma recusa: nos logs e na resposta da rota.
enum RecusaDosTarifarios : uint8_t {
  DIN_RECUSA_NENHUMA = 0,
  DIN_RECUSA_JSON,
  DIN_RECUSA_VERSAO,
  DIN_RECUSA_SEM_LISTA,
  DIN_RECUSA_DEMASIADOS,
  DIN_RECUSA_NOME,
  DIN_RECUSA_TEXTO,
  DIN_RECUSA_ENERGIA,
  DIN_RECUSA_TIPO,
  DIN_RECUSA_OPCAO,
  DIN_RECUSA_CUSTO,
  DIN_RECUSA_POTENCIA,
  DIN_RECUSA_ATUAL,
  DIN_RECUSA_REGIOES,
  DIN_RECUSA_GRANDE_DEMAIS,
  DIN_RECUSA_SEM_MEMORIA,
  DIN_RECUSA_CLIENTE,
  DIN_RECUSA_LEI,
  DIN_RECUSA_UMA_POTENCIA,
  DIN_RECUSA_ENERGIAS,
  DIN_RECUSA_VALIDADE,
  DIN_RECUSA_COMERCIALIZADOR,
  DIN_NUMERO_DE_MOTIVOS
};

static const char* const DIN_TEXTO_DO_MOTIVO[DIN_NUMERO_DE_MOTIVOS] = {
    "aceite",
    "não é JSON válido",
    "a versao_esquema não é a 5",
    "falta a lista tarifarios, ou a ofertas no remoto",
    "tarifários a mais",
    "nome vazio ou com mais de 64 bytes",
    "data, nota, condicionado ou ligacao compridos demais",
    "um tarifário tem o consumo ou o excedente, e só um deles",
    "tipo que não é fixo nem indexado",
    "opção que não é simples, bi_horario nem tri_horario",
    "um custo em falta ou fora dos limites",
    "potência em falta, repetida ou que não é da lei",
    "um atual que não existe, ou que não é dessa energia",
    "remoto sem a lista regioes",
    "ficheiro grande demais",
    "sem memória para o ler",
    "o cliente em falta ou inválido",
    "os valores da lei em falta ou inválidos",
    "um tarifário do cliente com mais de uma potência ou energia",
    "as energias em falta, a mais, ou uma potência que aponta para fora delas",
    "remoto sem o valido_ate, ou com ele mal escrito",
    "comercializador com mais de 16 bytes, ou so_com_o_mesmo sem ele",
};

// ---------------------------------------------------------------------------
//  O estado de trabalho e o que se partilha
// ---------------------------------------------------------------------------

static EstadoDinheiro& dinTrabalho = reservarNaPsram<EstadoDinheiro>();

//  A opção do atual do consumo, para a erse: escrita só por esta tarefa.
static portMUX_TYPE   dinMuxDaOpcao = portMUX_INITIALIZER_UNLOCKED;
static bool           dinTemOpcao   = false;
static OpcaoTarifaria dinOpcao      = OPCAO_SIMPLES;

//  A rota gravou um ficheiro: a tarefa relê-o na passagem seguinte.
static volatile bool dinRecarregarLocal  = false;
static volatile bool dinRecarregarRemoto = false;

static uint32_t dinDuracaoDasContas       = 0;
static uint32_t dinDuracaoMaximaDasContas = 0;
static bool     dinContasMedidas          = false;

// ---------------------------------------------------------------------------
//  A região, pelo registo
// ---------------------------------------------------------------------------
//  O texto da opção da região (3006), tal como a relogio o escreve: é o que os
//  remotos trazem nas regioes. Os textos são da dona, e pedem-se ao registo.

struct RegiaoPublicada {
  bool   tem;
  Regiao regiao;
};

static void dinCopiarRegiao(const EstadoRelogio& e, void* contexto) {
  RegiaoPublicada* r = static_cast<RegiaoPublicada*>(contexto);
  r->tem    = e.regiao.valorJaExisteFuncao();
  r->regiao = e.regiao.valor;
}

static bool dinRegiao(Regiao& regiao, const char*& texto) {
  RegiaoPublicada r = {false, REGIAO_CONTINENTE};
  relogioConsultar(dinCopiarRegiao, &r);
  if (!r.tem) return false;
  regiao = r.regiao;
  texto  = nullptr;
  const RegistoDeTarefa* relogio = registoPorNumero(NUMERO_DA_REGIAO);
  const LinhaDado* linha = (relogio != nullptr) ? registoLinhaPorNumero(*relogio, NUMERO_DA_REGIAO) : nullptr;
  const Opcao*     opcao = (linha != nullptr) ? opcaoDoValor(linha->opcoes, (int64_t)r.regiao) : nullptr;
  if (opcao == nullptr) return false;
  texto = opcao->texto;
  return true;
}

static const ModeloDaRegiao& dinModeloDe(Regiao regiao) {
  for (const ModeloDaRegiao& m : DIN_MODELOS) {
    if (m.regiao == regiao) return m;
  }
  return DIN_MODELOS[0];
}

// ---------------------------------------------------------------------------
//  A leitura de um ficheiro
// ---------------------------------------------------------------------------

//  Os preços e as taxas convertem-se no módulo das contas (contasParaOitoCasas,
//  contasParaCentesimos), para a página ler o ficheiro da mesma maneira.

static bool dinNumero(JsonVariantConst v, double minimo, double maximo, double& destino) {
  if (!v.is<double>() && !v.is<long long>()) return false;
  destino = v.as<double>();
  return isfinite(destino) && destino >= minimo && destino <= maximo;
}

//  Um preço: só a TAR pode ser negativa (hoje, a social da energia).
static bool dinPreco(JsonVariantConst v, bool podeSerNegativo, int64_t& destino) {
  double valor = 0;
  if (!dinNumero(v, podeSerNegativo ? -DIN_PRECO_MAXIMO : 0, DIN_PRECO_MAXIMO, valor)) return false;
  destino = contasParaOitoCasas(valor);
  return true;
}

//  Um custo do cliente: o valor, se o IVA está incluído, a taxa, e a reduzida
//  e a cobrança onde as há.
static bool dinLerCusto(JsonVariantConst o, CustoDoTarifario& k, bool comReduzido, bool comCobranca,
                        bool podeSerNegativo = false) {
  k = CustoDoTarifario{};
  if (!o.is<JsonObjectConst>()) return false;
  double iva = 0;
  if (!dinPreco(o["valor"], podeSerNegativo, k.valor)) return false;
  if (!dinNumero(o["iva_pct"], 0, DIN_IVA_MAXIMO, iva)) return false;
  if (!o["iva_incluido"].is<bool>()) return false;
  k.ivaPct      = contasParaCentesimos(iva);
  k.ivaIncluido = o["iva_incluido"].as<bool>();
  if (comReduzido) {
    double reduzido = 0;
    if (!dinNumero(o["iva_reduzido_pct"], 0, DIN_IVA_MAXIMO, reduzido)) return false;
    k.temReduzido    = true;
    k.ivaReduzidoPct = contasParaCentesimos(reduzido);
  }
  if (comCobranca) {
    const char* c = o["cobranca"] | "";
    if (strcmp(c, "mes") == 0) k.cobranca = COBRANCA_AO_MES;
    else if (strcmp(c, "dia") == 0) k.cobranca = COBRANCA_AO_DIA;
    else return false;
  }
  return true;
}

//  Um custo que pode não se pagar: null é "não paga".
static bool dinLerCustoQueSePaga(JsonVariantConst o, bool& paga, CustoDoTarifario& k, bool comReduzido,
                                 bool comCobranca) {
  paga = !o.isNull();
  if (!paga) {
    k = CustoDoTarifario{};
    return true;
  }
  return dinLerCusto(o, k, comReduzido, comCobranca);
}

//  Um preço de uma oferta: só o número; o IVA vem da região, e se vem
//  incluído diz-o a energia ou a potência (contasCustoDaOferta).
static void dinCustoDaOferta(CustoDoTarifario& k, int64_t valor, bool incluido, uint16_t iva, int32_t reduzido) {
  k = contasCustoDaOferta(valor, incluido, iva, reduzido);
}

static bool dinLerOpcao(const char* texto, OpcaoDoTarifario& opcao) {
  if (strcmp(texto, "simples") == 0) opcao = TARIFARIO_SIMPLES;
  else if (strcmp(texto, "bi_horario") == 0) opcao = TARIFARIO_BI_HORARIO;
  else if (strcmp(texto, "tri_horario") == 0) opcao = TARIFARIO_TRI_HORARIO;
  else return false;
  return true;
}

//  Os nomes dos períodos de cada opção no ficheiro, pela ordem das contas.
static const char* dinNomeDoPeriodo(OpcaoDoTarifario opcao, uint8_t p) {
  static const char* const SIMPLES[] = {"consumo"};
  static const char* const BI[]      = {"vazio", "fora_vazio"};
  static const char* const TRI[]     = {"vazio", "ponta", "cheia"};
  switch (opcao) {
    case TARIFARIO_BI_HORARIO:  return BI[p];
    case TARIFARIO_TRI_HORARIO: return TRI[p];
    default:                    return SIMPLES[p];
  }
}

//  As taxas de IVA da região, em centésimos.
struct IvaDaRegiao {
  uint16_t reduzido;
  uint16_t normal;
};

static IvaDaRegiao dinIvaDe(Regiao regiao) {
  const ModeloDaRegiao& m = dinModeloDe(regiao);
  return {contasParaCentesimos(m.ivaReduzidoPct), contasParaCentesimos(m.ivaNormalPct)};
}

//  Uma energia: em cada período, a TAR e o comercializador, ou o total. No
//  cliente, cada um é um custo com a sua taxa; numa oferta, só o número, com
//  as taxas da região.
static bool dinLerEnergia(JsonObjectConst o, OpcaoDoTarifario opcao, bool oferta, const IvaDaRegiao& iva,
                          EnergiaDoTarifario& e) {
  e = EnergiaDoTarifario{};
  if (o.isNull() || !o["separar_tar"].is<bool>()) return false;
  e.separarTar        = o["separar_tar"].as<bool>();
  const bool incluido = o["iva_incluido"] | false;
  if (oferta && !o["iva_incluido"].is<bool>()) return false;
  for (uint8_t q = 0; q < contasPeriodosDaOpcao(opcao); q++) {
    JsonObjectConst per = o[dinNomeDoPeriodo(opcao, q)];
    if (per.isNull()) return false;
    PrecoDaEnergia& pe = e.periodo[q];
    if (oferta) {
      int64_t a = 0, b = 0;
      if (e.separarTar) {
        if (!dinPreco(per["tar"], true, a) || !dinPreco(per["fornecedor"], false, b)) return false;
        dinCustoDaOferta(pe.tar, a, incluido, iva.normal, iva.reduzido);
        dinCustoDaOferta(pe.fornecedor, b, incluido, iva.normal, iva.reduzido);
      } else {
        if (!dinPreco(per["total"], false, a)) return false;
        dinCustoDaOferta(pe.total, a, incluido, iva.normal, iva.reduzido);
      }
    } else if (e.separarTar) {
      if (!dinLerCusto(per["tar"], pe.tar, true, false, true) ||
          !dinLerCusto(per["fornecedor"], pe.fornecedor, true, false)) {
        return false;
      }
    } else if (!dinLerCusto(per["total"], pe.total, true, false)) {
      return false;
    }
  }
  return true;
}

//  Uma potência: a da lei, a energia que usa, e a TAR e o comercializador, ou
//  o total, por dia. A taxa da TAR fica sempre na tar: a reduzida até
//  3,45 kVA, quando ela vem dentro do total ou numa oferta.
static bool dinLerPotencia(JsonObjectConst o, bool oferta, const IvaDaRegiao& iva, PotenciaDoTarifario& p) {
  p          = PotenciaDoTarifario{};
  double kva = 0;
  if (o.isNull() || !dinNumero(o["kva"], 0.001, 1000.0, kva) || !o["separar_tar"].is<bool>()) return false;
  p.kvaMilesimos = (uint32_t)contasArredondar(kva * 1000.0);
  if (!contasPotenciaDaLei(p.kvaMilesimos)) return false;
  double energia = 0;
  if (!dinNumero(o["energia"], 0, DIN_MAXIMO_DE_ENERGIAS - 1, energia)) return false;
  p.energia    = (uint8_t)energia;
  p.separarTar = o["separar_tar"].as<bool>();
  if (oferta) {
    if (!o["iva_incluido"].is<bool>()) return false;
    const bool     incluido = o["iva_incluido"].as<bool>();
    const uint16_t daTar    = contasIvaDaTarDaPotencia(p.kvaMilesimos, iva.reduzido, iva.normal);
    int64_t        a = 0, b = 0;
    if (p.separarTar) {
      if (!dinPreco(o["tar"], true, a) || !dinPreco(o["fornecedor"], false, b)) return false;
    } else if (!dinPreco(o["total"], false, a)) {
      return false;
    }
    dinCustoDaOferta(p.tar, p.separarTar ? a : 0, incluido, daTar, -1);
    dinCustoDaOferta(p.fornecedor, p.separarTar ? b : 0, incluido, iva.normal, -1);
    dinCustoDaOferta(p.total, p.separarTar ? 0 : a, incluido, iva.normal, -1);
    return true;
  }
  if (p.separarTar) {
    return dinLerCusto(o["tar"], p.tar, false, false, true) && dinLerCusto(o["fornecedor"], p.fornecedor, false, false);
  }
  //  Só com o total, a TAR que as contas separarem leva a taxa da região.
  p.tar.ivaPct = contasIvaDaTarDaPotencia(p.kvaMilesimos, iva.reduzido, iva.normal);
  return dinLerCusto(o["total"], p.total, false, false);
}

//  O bloco fixo do consumo: as energias e as potências. Um tarifário do
//  cliente tem uma de cada.
static RecusaDosTarifarios dinLerConsumoFixo(JsonObjectConst f, bool oferta, const IvaDaRegiao& iva,
                                             TarifarioDoDinheiro& t) {
  JsonArrayConst energias  = f["energias"];
  JsonArrayConst potencias = f["potencias"];
  if (energias.isNull() || energias.size() == 0 || energias.size() > DIN_MAXIMO_DE_ENERGIAS) {
    return DIN_RECUSA_ENERGIAS;
  }
  if (potencias.isNull() || potencias.size() == 0 || potencias.size() > CONTAS_POTENCIAS_DA_TABELA) {
    return DIN_RECUSA_POTENCIA;
  }
  if (!oferta && (energias.size() != 1 || potencias.size() != 1)) return DIN_RECUSA_UMA_POTENCIA;

  t.energias = 0;
  for (JsonVariantConst v : energias) {
    if (!dinLerEnergia(v, t.opcao, oferta, iva, t.energia[t.energias])) return DIN_RECUSA_CUSTO;
    t.energias++;
  }
  t.potencias = 0;
  for (JsonVariantConst v : potencias) {
    PotenciaDoTarifario& p = t.potencia[t.potencias];
    if (!dinLerPotencia(v, oferta, iva, p)) return DIN_RECUSA_POTENCIA;
    if (p.energia >= t.energias) return DIN_RECUSA_ENERGIAS;
    for (uint8_t i = 0; i < t.potencias; i++) {
      if (t.potencia[i].kvaMilesimos == p.kvaMilesimos) return DIN_RECUSA_POTENCIA;
    }
    t.potencias++;
  }
  return DIN_RECUSA_NENHUMA;
}

//  A repartição dos custos da Tarifa Social de um tarifário, por kWh e por
//  dia. Sem ela, ou a null, o comercializador não a cobra. Numa oferta, só os
//  números, com as taxas da região.
static bool dinLerReparticao(JsonVariantConst v, bool oferta, const IvaDaRegiao& iva, ReparticaoDoTarifario& r) {
  r = ReparticaoDoTarifario{};
  if (v.isNull()) return true;
  JsonObjectConst o = v;
  if (o.isNull()) return false;
  if (!oferta) {
    bool paga = false;
    return dinLerCustoQueSePaga(o["eur_kwh"], paga, r.kwh, true, false) &&
           dinLerCustoQueSePaga(o["eur_dia"], paga, r.dia, false, false);
  }
  if (!o["iva_incluido"].is<bool>()) return false;
  const bool incluido = o["iva_incluido"].as<bool>();
  int64_t    valor    = 0;
  if (!o["eur_kwh"].isNull()) {
    if (!dinPreco(o["eur_kwh"], false, valor)) return false;
    dinCustoDaOferta(r.kwh, valor, incluido, iva.normal, iva.reduzido);
  }
  if (!o["eur_dia"].isNull()) {
    if (!dinPreco(o["eur_dia"], false, valor)) return false;
    dinCustoDaOferta(r.dia, valor, incluido, iva.normal, -1);
  }
  return true;
}

//  Um texto curto: cabe, e copia-se.
static bool dinCopiarTexto(JsonVariantConst v, char* destino, size_t maximo, bool vazioServe) {
  if (!v.isNull() && !v.is<const char*>()) return false;
  const char*  texto = v | "";
  const size_t n     = strlen(texto);
  if (n > maximo || (!vazioServe && n == 0)) return false;
  if (destino != nullptr) {
    memcpy(destino, texto, n);
    destino[n] = '\0';
  }
  return true;
}

//  Um tarifário, ou uma oferta. Numa oferta, a região diz se fica: o "fica"
//  sai a falso, sem recusa, quando é de outra região.
static RecusaDosTarifarios dinLerTarifario(JsonObjectConst o, bool oferta, const char* regiao,
                                           const IvaDaRegiao& iva, TarifarioDoDinheiro& t, bool& fica,
                                           uint8_t& indexadas) {
  t        = TarifarioDoDinheiro{};
  t.oferta = oferta;
  fica     = true;
  if (!dinCopiarTexto(o["nome"], t.nome, DIN_NOME_MAXIMO, false)) return DIN_RECUSA_NOME;
  if (!dinCopiarTexto(o["data"], nullptr, DIN_DATA_MAXIMA, true) ||
      !dinCopiarTexto(o["nota"], nullptr, DIN_NOTA_MAXIMA, true) ||
      !dinCopiarTexto(o["condicionado"], nullptr, DIN_CONDICAO_MAXIMA, true) ||
      !dinCopiarTexto(o["ligacao"], nullptr, DIN_LIGACAO_MAXIMA, true)) {
    return DIN_RECUSA_TEXTO;
  }
  //  Só as ofertas dizem o comercializador; num tarifário do cliente, não se lê.
  if (oferta) {
    JsonVariantConst so = o["so_com_o_mesmo"];
    if (!dinCopiarTexto(o["comercializador"], t.comercializador, DIN_COMERCIALIZADOR_MAXIMO, true) ||
        (!so.isNull() && !so.is<bool>())) {
      return DIN_RECUSA_COMERCIALIZADOR;
    }
    t.soComOMesmo = so | false;
    if (t.soComOMesmo && t.comercializador[0] == '\0') return DIN_RECUSA_COMERCIALIZADOR;
  }

  JsonObjectConst consumo   = o["consumo"];
  JsonObjectConst excedente = o["excedente"];
  t.temConsumo   = !consumo.isNull();
  t.temExcedente = !excedente.isNull();
  if (t.temConsumo == t.temExcedente) return DIN_RECUSA_ENERGIA;

  if (t.temConsumo) {
    const char* tipo  = consumo["tipo"] | "";
    const char* opcao = consumo["opcao"] | "";
    if (!dinLerOpcao(opcao, t.opcao)) return DIN_RECUSA_OPCAO;
    if (strcmp(tipo, "indexado") == 0) {
      t.consumoIndexado = true;
      indexadas++;
    } else if (strcmp(tipo, "fixo") == 0) {
      JsonObjectConst fixo = consumo["fixo"];
      if (fixo.isNull()) return DIN_RECUSA_CUSTO;
      const RecusaDosTarifarios m = dinLerConsumoFixo(fixo, oferta, iva, t);
      if (m != DIN_RECUSA_NENHUMA) return m;
      if (!dinLerReparticao(consumo["reparticao_tarifa_social"], oferta, iva, t.reparticao)) return DIN_RECUSA_CUSTO;
    } else {
      return DIN_RECUSA_TIPO;
    }
  }

  if (t.temExcedente) {
    const char* tipo = excedente["tipo"] | "";
    if (strcmp(tipo, "indexado") == 0) {
      t.excedenteIndexado = true;
      indexadas++;
    } else if (strcmp(tipo, "fixo") == 0) {
      JsonObjectConst fixo = excedente["fixo"];
      if (oferta) {
        //  A taxa do excedente de uma oferta é a do cliente: entra nas contas.
        int64_t valor = 0;
        if (fixo.isNull() || !dinPreco(fixo["valor"], false, valor) || !fixo["iva_incluido"].is<bool>()) {
          return DIN_RECUSA_CUSTO;
        }
        dinCustoDaOferta(t.excedente, valor, fixo["iva_incluido"].as<bool>(), 0, -1);
      } else if (!dinLerCusto(fixo, t.excedente, false, false)) {
        return DIN_RECUSA_CUSTO;
      }
    } else {
      return DIN_RECUSA_TIPO;
    }
  }

  if (oferta) {
    JsonArrayConst regioes = o["regioes"];
    if (regioes.isNull() || regioes.size() == 0) return DIN_RECUSA_REGIOES;
    fica = false;
    for (JsonVariantConst r : regioes) {
      if (r.is<const char*>() && regiao != nullptr && strcmp(r.as<const char*>(), regiao) == 0) fica = true;
    }
  }
  return DIN_RECUSA_NENHUMA;
}

//  Uma data AAAA-MM-DD para AAAAMMDD; vazia é 0.
static bool dinLerData(JsonVariantConst v, int32_t& destino) {
  destino = 0;
  if (v.isNull()) return true;
  if (!v.is<const char*>()) return false;
  const char* t = v.as<const char*>();
  if (t[0] == '\0') return true;
  int a = 0, m = 0, d = 0;
  if (strlen(t) != 10 || sscanf(t, "%4d-%2d-%2d", &a, &m, &d) != 3 || m < 1 || m > 12 || d < 1 || d > 31) {
    return false;
  }
  destino = a * 10000 + m * 100 + d;
  return true;
}

//  O cliente e os valores da lei dele, do ficheiro local.
static RecusaDosTarifarios dinLerCliente(JsonObjectConst cli, JsonObjectConst lei, ClienteDoDinheiro& c) {
  c = ClienteDoDinheiro{};
  if (cli.isNull() || !cli["empresa"].is<bool>() || !cli["assumir_valores_mais_recentes"].is<bool>()) {
    return DIN_RECUSA_CLIENTE;
  }
  c.empresa             = cli["empresa"].as<bool>();
  c.assumirMaisRecentes = cli["assumir_valores_mais_recentes"].as<bool>();
  double limite         = 0;
  if (!dinNumero(cli["iva_reduzido_kwh_30dias"], 0, DIN_LIMITE_MAXIMO, limite)) return DIN_RECUSA_CLIENTE;
  c.ivaReduzidoKwh30Dias = (uint32_t)contasArredondar(limite);
  //  Enquanto não respondeu (null), conta como sem tarifa social.
  JsonVariantConst ts = cli["tarifa_social"];
  if (!ts.isNull() && !ts.is<bool>()) return DIN_RECUSA_CLIENTE;
  c.tarifaSocial = ts | false;

  //  A DGEG cobra-se sempre ao mês; a contribuição audiovisual diz como.
  if (lei.isNull() || !dinLerData(lei["tabela"], c.tabela) ||
      !dinLerCustoQueSePaga(lei["dgeg"], c.pagaDgeg, c.dgeg, false, false) ||
      !dinLerCustoQueSePaga(lei["cav"], c.pagaCav, c.cav, false, true) ||
      !dinLerCustoQueSePaga(lei["iec_eur_kwh"], c.pagaIec, c.iec, false, false)) {
    return DIN_RECUSA_LEI;
  }
  return DIN_RECUSA_NENHUMA;
}

//  Um atual: a posição na lista, ou null.
static bool dinLerAtual(JsonVariantConst v, int16_t& destino) {
  destino = -1;
  if (v.isNull()) return true;
  double i = 0;
  if (!dinNumero(v, 0, DIN_MAXIMO_DE_LOCAIS - 1, i) || i != (double)(int)i) return false;
  destino = (int16_t)i;
  return true;
}

//  O ficheiro inteiro, para o destino; tudo ou nada. Corre na tarefa do
//  dinheiro e na da rota, por isso não toca em nada partilhado. O cliente só
//  existe no local.
static LeituraDosTarifarios dinLerTarifarios(const char* texto, size_t tamanho, bool remoto, const char* regiao,
                                             const IvaDaRegiao& iva, TarifarioDoDinheiro* destino,
                                             uint8_t capacidade, ClienteDoDinheiro* cliente) {
  LeituraDosTarifarios r = {DIN_RECUSA_NENHUMA, false, 0, 0, 0, 0, 0};
  JsonDocument         doc;
  if (deserializeJson(doc, texto, tamanho) != DeserializationError::Ok) {
    r.motivo = DIN_RECUSA_JSON;
    return r;
  }
  if ((doc["versao_esquema"] | 0) != DIN_VERSAO_DO_ESQUEMA) {
    r.motivo = DIN_RECUSA_VERSAO;
    return r;
  }
  JsonArrayConst lista = doc[remoto ? "ofertas" : "tarifarios"];
  if (lista.isNull()) {
    r.motivo = DIN_RECUSA_SEM_LISTA;
    return r;
  }
  if (!remoto && lista.size() > DIN_MAXIMO_DE_LOCAIS) {
    r.motivo = DIN_RECUSA_DEMASIADOS;
    return r;
  }
  //  O remoto diz até que dia as ofertas valem; sem esse dia, recusa-se.
  if (remoto && (!dinLerData(doc["valido_ate"], r.validoAte) || r.validoAte == 0)) {
    r.motivo = DIN_RECUSA_VALIDADE;
    return r;
  }

  int16_t atualDoConsumo = -1, atualDoExcedente = -1;
  if (!remoto) {
    ClienteDoDinheiro c = {};
    r.motivo = dinLerCliente(doc["cliente"], doc["lei"], c);
    if (r.motivo == DIN_RECUSA_NENHUMA &&
        (!dinLerAtual(doc["cliente"]["atual_consumo"], atualDoConsumo) ||
         !dinLerAtual(doc["cliente"]["atual_excedente"], atualDoExcedente))) {
      r.motivo = DIN_RECUSA_CLIENTE;
    }
    if (r.motivo != DIN_RECUSA_NENHUMA) return r;
    if (cliente != nullptr) *cliente = c;
  }

  uint8_t indice = 0;
  for (JsonVariantConst v : lista) {
    r.indice = indice++;
    if (r.aceites >= capacidade) {
      r.motivo = DIN_RECUSA_DEMASIADOS;
      return r;
    }
    bool                      fica = true;
    TarifarioDoDinheiro&      t    = destino[r.aceites];
    const RecusaDosTarifarios m    = v.is<JsonObjectConst>()
                                         ? dinLerTarifario(v, remoto, regiao, iva, t, fica, r.indexadas)
                                         : DIN_RECUSA_NOME;
    if (m != DIN_RECUSA_NENHUMA) {
      r.motivo      = m;
      r.doTarifario = true;
      return r;
    }
    if (!fica) {
      r.deOutraRegiao++;
      continue;
    }
    r.aceites++;
  }

  //  Cada atual aponta para um tarifário da sua energia.
  if (!remoto) {
    if (atualDoConsumo >= r.aceites || atualDoExcedente >= r.aceites ||
        (atualDoConsumo >= 0 && !destino[atualDoConsumo].temConsumo) ||
        (atualDoExcedente >= 0 && !destino[atualDoExcedente].temExcedente)) {
      r.motivo = DIN_RECUSA_ATUAL;
      return r;
    }
    if (atualDoConsumo >= 0) destino[atualDoConsumo].atualDoConsumo = true;
    if (atualDoExcedente >= 0) destino[atualDoExcedente].atualDoExcedente = true;
  }
  return r;
}

//  Lê um ficheiro da flash para a memória dos tarifários. Sem ficheiro, ou
//  recusado, fica sem nenhum, e diz-se porquê.
static ValidacaoDosTarifarios dinCarregarFicheiro(bool remoto, Regiao regiaoDoMostrador, const char* regiao,
                                                  uint8_t& quantos, uint8_t& deOutraRegiao, uint8_t& indexadas,
                                                  int32_t& validoAte) {
  quantos = deOutraRegiao = indexadas = 0;
  validoAte = 0;
  const char*   nome     = remoto ? FICHEIRO_DOS_TARIFARIOS_REMOTOS : FICHEIRO_DOS_TARIFARIOS_LOCAIS;
  const uint8_t ficheiro = remoto ? DIN_FICHEIRO_REMOTO : DIN_FICHEIRO_LOCAL;
  const size_t  maximo   = remoto ? DIN_TAMANHO_MAXIMO_DO_REMOTO : DIN_TAMANHO_MAXIMO_DO_LOCAL;

  const int32_t tamanho = armazenamentoTamanhoDoFicheiro(nome);
  if (tamanho < 0) return TARIFARIOS_SEM_FICHEIRO;
  if ((size_t)tamanho > maximo) {
    registarLog(LOG_AVISO, LOG_TARIFARIOS_RECUSADOS, (int32_t)(ficheiro * 10000 + DIN_RECUSA_GRANDE_DEMAIS));
    return TARIFARIOS_INVALIDOS;
  }
  char* texto = static_cast<char*>(heap_caps_malloc((size_t)tamanho + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (texto == nullptr) texto = static_cast<char*>(malloc((size_t)tamanho + 1));
  if (texto == nullptr) {
    registarLog(LOG_AVISO, LOG_TARIFARIOS_RECUSADOS, (int32_t)(ficheiro * 10000 + DIN_RECUSA_SEM_MEMORIA));
    return TARIFARIOS_INVALIDOS;
  }
  size_t lidos = 0;
  if (!armazenamentoLerFicheiro(nome, reinterpret_cast<uint8_t*>(texto), (size_t)tamanho + 1, lidos)) {
    free(texto);
    return TARIFARIOS_SEM_FICHEIRO;
  }

  TarifarioDoDinheiro* destino    = dinTarifarios + (remoto ? DIN_MAXIMO_DE_LOCAIS : 0);
  const uint8_t        capacidade = remoto ? DIN_MAXIMO_DE_REMOTOS : DIN_MAXIMO_DE_LOCAIS;
  ClienteDoDinheiro          cliente = {};
  const LeituraDosTarifarios r       = dinLerTarifarios(texto, lidos, remoto, regiao, dinIvaDe(regiaoDoMostrador),
                                                        destino, capacidade, &cliente);
  free(texto);

  if (r.motivo != DIN_RECUSA_NENHUMA) {
    registarLog(LOG_AVISO, LOG_TARIFARIOS_RECUSADOS,
                (int32_t)(ficheiro * 10000 + (r.doTarifario ? (r.indice + 1) * 100 : 0) + r.motivo));
    return TARIFARIOS_INVALIDOS;
  }
  if (!remoto) dinCliente = cliente;
  quantos       = r.aceites;
  deOutraRegiao = r.deOutraRegiao;
  indexadas     = r.indexadas;
  validoAte     = r.validoAte;
  registarLog(LOG_NOTA, LOG_TARIFARIOS_LIDOS, (int32_t)(ficheiro * 100 + r.aceites));
  return TARIFARIOS_VALIDOS;
}

// ---------------------------------------------------------------------------
//  Os atuais
// ---------------------------------------------------------------------------

static const TarifarioDoDinheiro* dinAtualDoConsumo() {
  for (uint8_t i = 0; i < dinLocais; i++) {
    if (dinTarifarios[i].atualDoConsumo) return &dinTarifarios[i];
  }
  return nullptr;
}

static const TarifarioDoDinheiro* dinAtualDoExcedente() {
  for (uint8_t i = 0; i < dinLocais; i++) {
    if (dinTarifarios[i].atualDoExcedente) return &dinTarifarios[i];
  }
  return nullptr;
}

static OpcaoTarifaria dinOpcaoDaErse(OpcaoDoTarifario opcao) {
  switch (opcao) {
    case TARIFARIO_BI_HORARIO:  return OPCAO_BI_HORARIA;
    case TARIFARIO_TRI_HORARIO: return OPCAO_TRI_HORARIA;
    default:                    return OPCAO_SIMPLES;
  }
}

//  A opção do atual do consumo, para a erse; acorda-a quando muda.
static void dinPublicarOpcao() {
  const TarifarioDoDinheiro* atual = dinAtualDoConsumo();
  const bool                 tem   = (atual != nullptr);
  const OpcaoTarifaria       nova  = tem ? dinOpcaoDaErse(atual->opcao) : OPCAO_SIMPLES;
  portENTER_CRITICAL(&dinMuxDaOpcao);
  const bool mudou = (tem != dinTemOpcao) || (tem && nova != dinOpcao);
  dinTemOpcao      = tem;
  dinOpcao         = nova;
  portEXIT_CRITICAL(&dinMuxDaOpcao);
  if (mudou) erseAvisarOpcao();
}

bool dinheiroOpcaoDoAtualDoConsumo(OpcaoTarifaria& destino) {
  portENTER_CRITICAL(&dinMuxDaOpcao);
  const bool tem = dinTemOpcao;
  destino        = dinOpcao;
  portEXIT_CRITICAL(&dinMuxDaOpcao);
  return tem;
}

// ---------------------------------------------------------------------------
//  O que se lê das outras tarefas
// ---------------------------------------------------------------------------

struct MundoDoDinheiro {
  bool         apurado;
  bool         temExportacao;
  bool         trifasico;
  bool         temPotencia;
  uint32_t     potenciaVa;
  CicloHorario ciclo;
  uint8_t      mundo;
};

static void dinCopiarMundo(const EstadoSondagemMundo& e, void* contexto) {
  MundoDoDinheiro* m = static_cast<MundoDoDinheiro*>(contexto);
  m->apurado         = e.mundoApurado.valorJaExisteFuncao() && e.mundoApurado.valor;
  if (!m->apurado) return;
  m->temExportacao = e.temExportacao.valor;
  m->trifasico     = (e.numeroDeFases.valor == FASES_TRIFASICO);
  m->temPotencia   = e.potenciaContratada.valorJaExisteFuncao();
  m->potenciaVa    = e.potenciaContratada.valor;
  m->ciclo         = e.cicloHorario.valorJaExisteFuncao() ? e.cicloHorario.valor : CICLO_DESCONHECIDO;
  m->mundo         = sondagemMundoDoRetrato(e);
}

//  Os baldes de um âmbito: o simples, os três períodos dos dois ciclos e o
//  excedente.
struct BaldesDoAmbito {
  bool    tem;
  int64_t simples;
  int64_t diario[3];    // vazio, ponta, cheia
  int64_t semanal[3];
  int64_t excedente;    // 0 sem exportação
};

struct EnergiaDoDinheiro {
  BaldesDoAmbito fatura;
  BaldesDoAmbito estimativa;
  bool           temPeriodo;
  int64_t        inicioUtc;
  int64_t        fimUtc;    // o último segundo
};

#define DIN_COPIAR_AMBITO(DESTINO, A)                                                         \
  do {                                                                                        \
    DESTINO.tem = e.A##SimplesConsumo.valorJaExisteFuncao() &&                                \
                  e.A##CicloDiarioConsumoVazio.valorJaExisteFuncao() &&                       \
                  e.A##CicloSemanalConsumoVazio.valorJaExisteFuncao();                        \
    DESTINO.simples    = e.A##SimplesConsumo.valor;                                           \
    DESTINO.diario[0]  = e.A##CicloDiarioConsumoVazio.valor;                                  \
    DESTINO.diario[1]  = e.A##CicloDiarioConsumoPonta.valor;                                  \
    DESTINO.diario[2]  = e.A##CicloDiarioConsumoCheia.valor;                                  \
    DESTINO.semanal[0] = e.A##CicloSemanalConsumoVazio.valor;                                 \
    DESTINO.semanal[1] = e.A##CicloSemanalConsumoPonta.valor;                                 \
    DESTINO.semanal[2] = e.A##CicloSemanalConsumoCheia.valor;                                 \
    DESTINO.excedente  = (e.A##SimplesExcedente.valorJaExisteFuncao() &&                      \
                          e.A##SimplesExcedente.existeNoContadorFuncao())                     \
                             ? e.A##SimplesExcedente.valor                                    \
                             : 0;                                                             \
  } while (0)

static void dinCopiarEnergia(const EstadoAgregacaoEnergia& e, void* contexto) {
  EnergiaDoDinheiro* d = static_cast<EnergiaDoDinheiro*>(contexto);
  DIN_COPIAR_AMBITO(d->fatura, fatura);
  DIN_COPIAR_AMBITO(d->estimativa, estimativa);
  d->temPeriodo = e.faturaInicioEmUtc.valorJaExisteFuncao() && e.faturaFimEmUtc.valorJaExisteFuncao();
  d->inicioUtc  = e.faturaInicioEmUtc.valor;
  d->fimUtc     = e.faturaFimEmUtc.valor;
}

struct PotenciaDeAgora {
  bool    tem[4];
  int32_t watts[4];   // o total e as três fases; positiva a consumir
};

static void dinCopiarPotencia(const EstadoCodecMundo& e, void* contexto) {
  PotenciaDeAgora* p = static_cast<PotenciaDeAgora*>(contexto);
  p->tem[0]   = e.potenciaAtiva.valorJaExisteFuncao();
  p->watts[0] = e.potenciaAtiva.valor;
  p->tem[1]   = e.potenciaAtivaL1.valorJaExisteFuncao() && e.potenciaAtivaL1.existeNoContadorFuncao();
  p->watts[1] = e.potenciaAtivaL1.valor;
  p->tem[2]   = e.potenciaAtivaL2.valorJaExisteFuncao() && e.potenciaAtivaL2.existeNoContadorFuncao();
  p->watts[2] = e.potenciaAtivaL2.valor;
  p->tem[3]   = e.potenciaAtivaL3.valorJaExisteFuncao() && e.potenciaAtivaL3.existeNoContadorFuncao();
  p->watts[3] = e.potenciaAtivaL3.valor;
}

struct PeriodoEmVigor {
  bool           tem;
  PeriodoHorario periodo;
};

static void dinCopiarPeriodo(const EstadoErse& e, void* contexto) {
  PeriodoEmVigor* p = static_cast<PeriodoEmVigor*>(contexto);
  p->tem            = e.periodoNoCicloEmVigor.valorJaExisteFuncao();
  p->periodo        = e.periodoNoCicloEmVigor.valor;
}

// ---------------------------------------------------------------------------
//  As contas de um âmbito
// ---------------------------------------------------------------------------

//  Os dias da fatura: os decorridos até agora (o de hoje conta), ou os do mês
//  de faturação inteiro. Arredonda-se ao dia: um dia de mudança de hora tem
//  23 ou 25 h.
static uint16_t dinDiasDecorridos(int64_t inicioUtc, int64_t agoraUtc) {
  const int64_t s = agoraUtc - inicioUtc + 1;
  const int64_t d = (s + 86399) / 86400;
  return (uint16_t)((d < 1) ? 1 : d);
}

static uint16_t dinDiasDoMes(int64_t inicioUtc, int64_t fimUtc) {
  const int64_t d = (fimUtc + 1 - inicioUtc + 43200) / 86400;
  return (uint16_t)((d < 1) ? 1 : d);
}

static EnergiaDaConta dinEnergiaNoCiclo(const BaldesDoAmbito& b, CicloHorario ciclo, uint16_t dias) {
  const int64_t* p = (ciclo == CICLO_SEMANAL) ? b.semanal : b.diario;
  EnergiaDaConta e = {dias, 1, b.simples, p[0], p[1], p[2]};
  return e;
}

//  A tabela da lei das contas: a da data delas.
static const TabelaDaLei* dinTabela = nullptr;

//  O tarifário montado de cada conta: na memória da tarefa, e não na pilha.
static ConsumoFixo dinConsumoMontado;

//  A potência com que um tarifário entra nas contas: a única de um tarifário
//  do cliente, e numa oferta a potenciaContratada (9004); −1 se não entra.
static int8_t dinPotenciaNasContas(const TarifarioDoDinheiro& t, const MundoDoDinheiro& mundo) {
  if (!t.oferta) return (t.potencias > 0) ? 0 : -1;
  if (!mundo.temPotencia) return -1;
  for (uint8_t i = 0; i < t.potencias; i++) {
    if (t.potencia[i].kvaMilesimos == mundo.potenciaVa) return (int8_t)i;
  }
  return -1;
}

static void dinMontar(const TarifarioDoDinheiro& t, uint8_t potencia, ConsumoFixo& c) {
  const PotenciaDoTarifario& p = t.potencia[potencia];
  contasMontarConsumo(t.opcao, p, t.energia[p.energia], t.reparticao, t.oferta, dinCliente, dinTabela, c);
}

//  O preço do excedente de um tarifário nas contas: numa oferta, com a taxa
//  do atual do excedente.
static CustoDoTarifario dinPrecoDoExcedente(const TarifarioDoDinheiro& t);

static int64_t dinTotalDoConsumo(const ConsumoFixo& c, const BaldesDoAmbito& b, CicloHorario ciclo, uint16_t dias) {
  AcumuladorDaFatura f;
  contasComecar(f);
  contasSomarConsumo(f, c, dinEnergiaNoCiclo(b, ciclo, dias));
  return contasFechar(f).total;
}

//  O resultado de um âmbito, antes de ir para o estado, em 1e-11 €. As
//  diferenças são o que o cliente ganha com a melhor alternativa: positivas,
//  ou não há alternativa melhor.
struct ResultadoDoAmbito {
  bool    temAtualConsumo, temAtualExcedente, temAtualTotal;
  int64_t atualConsumo, atualExcedente, atualTotal;
  bool    temDiferencaSoConsumo, temDiferencaSoExcedente, temDiferencaCombinado;
  int64_t diferencaSoConsumo, diferencaSoExcedente, diferencaCombinado;
};

//  Os locais ocupam os primeiros lugares, e os remotos começam depois deles
//  todos.
static bool dinExiste(uint8_t i) {
  return (i < dinLocais) || (i >= DIN_MAXIMO_DE_LOCAIS && i < DIN_MAXIMO_DE_LOCAIS + dinRemotos);
}

//  Os remotos (as ofertas do mercado) só entram nas contas com a subscrição
//  ativa, que a ligacao_remota guarda (subscricaoAtiva, 18022). Sem valor (a
//  hora ainda por estabelecer) conta como inativa. Lê-a a tarefa, a cada
//  passagem; os locais entram sempre.
static bool dinComSubscricao = false;

//  Os remotos valem até ao fim do dia valido_ate, na hora legal; depois,
//  contam como se não tivessem chegado, até o servidor mandar outra lista.
//  Sem hora, não valem (e sem hora também não há contas).
static int32_t dinRemotosValidosAte = 0;   // AAAAMMDD; 0 sem remoto válido
static bool    dinRemotosEmVigor    = false;

static bool dinEntraNasContas(uint8_t i) {
  return dinExiste(i) && (i < DIN_MAXIMO_DE_LOCAIS || (dinComSubscricao && dinRemotosEmVigor));
}

static bool dinRemotosEmVigorAgora(bool temHora, int64_t agoraUtc) {
  HoraLegal h = {};
  if (dinRemotosValidosAte == 0 || !temHora || !relogioParaHoraLegal(agoraUtc, h)) return false;
  return (int32_t)h.ano * 10000 + h.mes * 100 + h.dia <= dinRemotosValidosAte;
}

static void dinCopiarSubscricao(const EstadoLigacaoRemota& estado, void* contexto) {
  *static_cast<bool*>(contexto) = estado.subscricaoAtiva.valorJaExisteFuncao() && estado.subscricaoAtiva.valor;
}

CustoDoTarifario dinPrecoDoExcedente(const TarifarioDoDinheiro& t) {
  const TarifarioDoDinheiro* ax = dinAtualDoExcedente();
  return contasPrecoDoExcedente(t.excedente, t.oferta, (ax != nullptr) ? &ax->excedente : nullptr);
}

//  Um consumo e um excedente combinam, a não ser que uma oferta só se contrate
//  com a outra energia do mesmo comercializador e a outra seja uma oferta de
//  outro. Os tarifários do cliente combinam com qualquer um.
static bool dinCombinam(const TarifarioDoDinheiro& c, const TarifarioDoDinheiro& x) {
  if (!c.oferta || !x.oferta || (!c.soComOMesmo && !x.soComOMesmo)) return true;
  return strcmp(c.comercializador, x.comercializador) == 0;
}

//  O total de cada tarifário, para as combinações: fora da pilha da tarefa.
struct TotalParaCombinar {
  uint8_t indice;
  int64_t valor;
};
static TotalParaCombinar dinCombConsumo[DIN_MAXIMO_DE_TARIFARIOS];
static TotalParaCombinar dinCombExcedente[DIN_MAXIMO_DE_TARIFARIOS];

static void dinContasDoAmbito(const BaldesDoAmbito& b, uint16_t dias, const MundoDoDinheiro& mundo,
                              bool comAlternativas, ResultadoDoAmbito& r) {
  r = ResultadoDoAmbito{};
  if (!b.tem) return;

  const CicloHorario cicloDoContador = (mundo.ciclo == CICLO_SEMANAL) ? CICLO_SEMANAL : CICLO_DIARIO;
  const bool         comExcedente    = mundo.temExportacao;

  //  O par atual: o atual do consumo no ciclo do contador, e o atual do
  //  excedente.
  const TarifarioDoDinheiro* ac = dinAtualDoConsumo();
  const TarifarioDoDinheiro* ax = dinAtualDoExcedente();
  if (ac != nullptr && !ac->consumoIndexado && ac->potencias > 0) {
    dinMontar(*ac, 0, dinConsumoMontado);
    r.temAtualConsumo = true;
    r.atualConsumo    = dinTotalDoConsumo(dinConsumoMontado, b, cicloDoContador, dias);
  }
  if (comExcedente && ax != nullptr && !ax->excedenteIndexado) {
    r.temAtualExcedente = true;
    r.atualExcedente    = contasDoExcedente(dinPrecoDoExcedente(*ax), b.excedente).valor;
  }
  if (r.temAtualConsumo) {
    r.temAtualTotal = true;
    r.atualTotal    = r.atualConsumo - (r.temAtualExcedente ? r.atualExcedente : 0);
  }
  if (!comAlternativas) return;

  //  O consumo mais barato e o excedente que mais rende, de todos os tarifários;
  //  e o total de cada um, para as combinações.
  bool    temConsumo = false, temExcedente = false;
  int64_t menorConsumo = 0, maiorExcedente = 0;
  uint8_t consumos = 0, excedentes = 0;
  for (uint8_t i = 0; i < DIN_MAXIMO_DE_TARIFARIOS; i++) {
    if (!dinEntraNasContas(i)) continue;
    const TarifarioDoDinheiro& t = dinTarifarios[i];
    //  Uma oferta só entra na potenciaContratada; sem ela, o consumo dela
    //  fica de fora, como o de outra região.
    const int8_t potencia = dinPotenciaNasContas(t, mundo);
    if (t.temConsumo && !t.consumoIndexado && potencia >= 0) {
      dinMontar(t, (uint8_t)potencia, dinConsumoMontado);
      //  O atual conta-se só no ciclo do contador: o ciclo não é do contrato.
      int64_t total = dinTotalDoConsumo(dinConsumoMontado, b, cicloDoContador, dias);
      if (t.opcao != TARIFARIO_SIMPLES && !t.atualDoConsumo) {
        const CicloHorario outro   = (cicloDoContador == CICLO_SEMANAL) ? CICLO_DIARIO : CICLO_SEMANAL;
        const int64_t      noOutro = dinTotalDoConsumo(dinConsumoMontado, b, outro, dias);
        if (noOutro < total) total = noOutro;
      }
      if (!temConsumo || total < menorConsumo) menorConsumo = total;
      temConsumo = true;
      dinCombConsumo[consumos++] = {i, total};
    }
    if (comExcedente && t.temExcedente && !t.excedenteIndexado) {
      const int64_t valor = contasDoExcedente(dinPrecoDoExcedente(t), b.excedente).valor;
      if (!temExcedente || valor > maiorExcedente) maiorExcedente = valor;
      temExcedente = true;
      dinCombExcedente[excedentes++] = {i, valor};
    }
  }

  //  Só o consumo, e só o excedente: o melhor contra o atual.
  if (r.temAtualConsumo && temConsumo && r.atualConsumo - menorConsumo > CONTAS_GANHO_MINIMO) {
    r.temDiferencaSoConsumo = true;
    r.diferencaSoConsumo    = r.atualConsumo - menorConsumo;
  }
  if (r.temAtualExcedente && temExcedente && maiorExcedente - r.atualExcedente > CONTAS_GANHO_MINIMO) {
    r.temDiferencaSoExcedente = true;
    r.diferencaSoExcedente    = maiorExcedente - r.atualExcedente;
  }

  //  Combinado: cada consumo com cada excedente que combina com ele, ou com
  //  nenhum (não vender combina sempre). Só com exportação: sem ela, é o mesmo
  //  que só o consumo.
  if (r.temAtualTotal && comExcedente && temConsumo) {
    int64_t menor = 0;
    bool    tem   = false;
    for (uint8_t c = 0; c < consumos; c++) {
      int64_t melhor = dinCombConsumo[c].valor;
      for (uint8_t x = 0; x < excedentes; x++) {
        if (!dinCombinam(dinTarifarios[dinCombConsumo[c].indice], dinTarifarios[dinCombExcedente[x].indice])) continue;
        const int64_t total = dinCombConsumo[c].valor - dinCombExcedente[x].valor;
        if (total < melhor) melhor = total;
      }
      if (!tem || melhor < menor) menor = melhor;
      tem = true;
    }
    if (r.atualTotal - menor > CONTAS_GANHO_MINIMO) {
      r.temDiferencaCombinado = true;
      r.diferencaCombinado    = r.atualTotal - menor;
    }
  }
}

//  Um valor em 1e-11 € para um dado em cêntimos, ou sem valor.
static void dinPublicarEuros(Dado<int32_t, false>& dado, bool tem, int64_t valor) {
  if (tem) dado.definir((int32_t)contasEmCentimos(valor));
  else dado.semValor();
}

static uint32_t dinTempoDeProcessador() {
  TaskStatus_t estado;
  vTaskGetInfo(nullptr, &estado, pdFALSE, eRunning);
  return (uint32_t)estado.ulRunTimeCounter;   // µs, pelo esp_timer
}

//  As contas dos dois âmbitos e o aviso da potência.
//  O atual do consumo montado, para o por hora: refaz-se a cada conta.
static ConsumoFixo dinConsumoDoAtual;
static bool        dinTemConsumoDoAtual = false;

static void dinFazerContas(const MundoDoDinheiro& mundo, const EnergiaDoDinheiro& energia, int64_t agoraUtc) {
  vTaskDelay(1);
  const uint32_t inicio = dinTempoDeProcessador();

  dinTabela                     = contasTabelaDaLei(contasDataDeUtc(agoraUtc));
  const TarifarioDoDinheiro* ac = dinAtualDoConsumo();
  dinTemConsumoDoAtual          = (ac != nullptr && !ac->consumoIndexado && ac->potencias > 0);
  if (dinTemConsumoDoAtual) dinMontar(*ac, 0, dinConsumoDoAtual);

  ResultadoDoAmbito fatura, estimativa;
  const bool        temDias = energia.temPeriodo;
  dinContasDoAmbito(energia.fatura, temDias ? dinDiasDecorridos(energia.inicioUtc, agoraUtc) : 1, mundo, false,
                    fatura);
  dinContasDoAmbito(energia.estimativa, temDias ? dinDiasDoMes(energia.inicioUtc, energia.fimUtc) : 1, mundo, true,
                    estimativa);
  if (!temDias) {
    fatura     = ResultadoDoAmbito{};
    estimativa = ResultadoDoAmbito{};
  }
  EstadoDinheiro& d = dinTrabalho;
  dinPublicarEuros(d.faturaAtualConsumo, fatura.temAtualConsumo, fatura.atualConsumo);
  dinPublicarEuros(d.faturaAtualExcedente, fatura.temAtualExcedente, fatura.atualExcedente);
  dinPublicarEuros(d.faturaAtualTotal, fatura.temAtualTotal, fatura.atualTotal);
  dinPublicarEuros(d.estimativaAtualConsumo, estimativa.temAtualConsumo, estimativa.atualConsumo);
  dinPublicarEuros(d.estimativaAtualExcedente, estimativa.temAtualExcedente, estimativa.atualExcedente);
  dinPublicarEuros(d.estimativaAtualTotal, estimativa.temAtualTotal, estimativa.atualTotal);
  dinPublicarEuros(d.estimativaDiferencaSoConsumo, estimativa.temDiferencaSoConsumo, estimativa.diferencaSoConsumo);
  dinPublicarEuros(d.estimativaDiferencaSoExcedente, estimativa.temDiferencaSoExcedente,
                   estimativa.diferencaSoExcedente);
  dinPublicarEuros(d.estimativaDiferencaCombinado, estimativa.temDiferencaCombinado, estimativa.diferencaCombinado);

  vTaskDelay(1);
  dinDuracaoDasContas = dinTempoDeProcessador() - inicio;
  if (dinDuracaoDasContas > dinDuracaoMaximaDasContas) dinDuracaoMaximaDasContas = dinDuracaoDasContas;
  dinContasMedidas = true;
}

// ---------------------------------------------------------------------------
//  Por hora
// ---------------------------------------------------------------------------

//  O índice do período em vigor na opção do tarifário.
static uint8_t dinIndiceDoPeriodo(OpcaoDoTarifario opcao, PeriodoHorario periodo) {
  switch (opcao) {
    case TARIFARIO_BI_HORARIO:  return (periodo == PERIODO_VAZIO) ? 0 : 1;
    case TARIFARIO_TRI_HORARIO: return (periodo == PERIODO_VAZIO) ? 0 : (periodo == PERIODO_PONTA) ? 1 : 2;
    default:                    return 0;
  }
}

//  O IVA reduzido aplica-se agora se o tarifário o tem e a fatura fica dentro
//  do limite: pela estimativa, e sem ela pelo mês até hoje.
static bool dinIvaReduzidoAgora(const ConsumoFixo& c, const EnergiaDoDinheiro& e) {
  if (c.ivaReduzidoKwh30Dias == 0 || !e.temPeriodo) return false;
  const int64_t limite = contasLimiteDoIvaReduzidoWh(c, dinDiasDoMes(e.inicioUtc, e.fimUtc));
  if (e.estimativa.tem) return e.estimativa.simples < limite;
  if (e.fatura.tem) return e.fatura.simples < limite;
  return false;
}

static void dinPorHora(const MundoDoDinheiro& mundo, const EnergiaDoDinheiro& energia) {
  EstadoDinheiro& d = dinTrabalho;
  PotenciaDeAgora p = {};
  codecMundoConsultar(dinCopiarPotencia, &p);
  PeriodoEmVigor periodo = {false, PERIODO_VAZIO};
  erseConsultar(dinCopiarPeriodo, &periodo);

  Dado<int32_t, false>* consumos[4] = {&d.consumoPorHora, &d.consumoPorHoraL1, &d.consumoPorHoraL2,
                                       &d.consumoPorHoraL3};
  const bool    podeConsumo = dinTemConsumoDoAtual && periodo.tem;
  const uint8_t indice      = podeConsumo ? dinIndiceDoPeriodo(dinConsumoDoAtual.opcao, periodo.periodo) : 0;
  const bool    reduzido    = podeConsumo && dinIvaReduzidoAgora(dinConsumoDoAtual, energia);
  for (uint8_t s = 0; s < 4; s++) {
    const bool fase = (s > 0);
    if (podeConsumo && p.tem[s] && p.watts[s] >= 0 && (!fase || mundo.trifasico)) {
      consumos[s]->definir((int32_t)contasConsumoPorHora(dinConsumoDoAtual, indice, reduzido, p.watts[s]));
    } else {
      consumos[s]->semValor();
    }
  }

  const TarifarioDoDinheiro* ax = dinAtualDoExcedente();
  if (mundo.temExportacao && ax != nullptr && !ax->excedenteIndexado && p.tem[0] && p.watts[0] < 0) {
    d.excedentePorHora.definir((int32_t)contasExcedentePorHora(dinPrecoDoExcedente(*ax), -(int64_t)p.watts[0]));
  } else {
    d.excedentePorHora.semValor();
  }
}

// ---------------------------------------------------------------------------
//  Os tarifários e o estado deles
// ---------------------------------------------------------------------------

static void dinCarregar(bool local, bool remoto) {
  Regiao      regiao = REGIAO_CONTINENTE;
  const char* texto  = nullptr;
  dinRegiao(regiao, texto);
  EstadoDinheiro& d = dinTrabalho;

  if (local) {
    uint8_t q = 0, fora = 0, ix = 0;
    int32_t semPrazo = 0;
    d.validacaoDoFicheiroLocal.definir(dinCarregarFicheiro(false, regiao, texto, q, fora, ix, semPrazo));
    dinLocais = q;
  }
  if (remoto) {
    uint8_t q = 0, fora = 0, ix = 0;
    d.validacaoDoFicheiroRemoto.definir(dinCarregarFicheiro(true, regiao, texto, q, fora, ix, dinRemotosValidosAte));
    dinRemotos = q;
    d.tarifariosRemotosDeOutraRegiao.definir(fora);
  }

  uint8_t indexadas = 0;
  for (uint8_t i = 0; i < DIN_MAXIMO_DE_TARIFARIOS; i++) {
    if (!dinExiste(i)) continue;
    if (dinTarifarios[i].temConsumo && dinTarifarios[i].consumoIndexado) indexadas++;
    if (dinTarifarios[i].temExcedente && dinTarifarios[i].excedenteIndexado) indexadas++;
  }
  d.tarifariosLocais.definir(dinLocais);
  d.tarifariosRemotosAceites.definir(dinRemotos);
  d.partesIndexadas.definir(indexadas);

  const TarifarioDoDinheiro* ac = dinAtualDoConsumo();
  const TarifarioDoDinheiro* ax = dinAtualDoExcedente();
  if (ac != nullptr) d.nomeDoAtualDoConsumo.definir(ac->nome);
  else d.nomeDoAtualDoConsumo.semValor();
  if (ax != nullptr) d.nomeDoAtualDoExcedente.definir(ax->nome);
  else d.nomeDoAtualDoExcedente.semValor();

  //  O por hora espera pelas contas, que montam o atual de novo.
  dinTemConsumoDoAtual = false;
  dinPublicarOpcao();
}

static void dinAvisoDaPotencia(const MundoDoDinheiro& mundo) {
  const TarifarioDoDinheiro* ac = dinAtualDoConsumo();
  if (ac == nullptr || ac->consumoIndexado || ac->potencias == 0 || !mundo.temPotencia) {
    dinTrabalho.potenciaDoAtualDifereDaContratada.semValor();
    return;
  }
  //  O tarifário guarda a potência em milésimos de kVA, e o contador em VA:
  //  são a mesma escala.
  dinTrabalho.potenciaDoAtualDifereDaContratada.definir(ac->potencia[0].kvaMilesimos != mundo.potenciaVa);
}

static SituacaoDoDinheiro dinSituacao(const MundoDoDinheiro& mundo, const EnergiaDoDinheiro& energia) {
  if (!mundo.apurado || !energia.temPeriodo || !energia.fatura.tem) return DINHEIRO_A_ESPERA_DA_ENERGIA;
  return (dinAtualDoConsumo() != nullptr) ? DINHEIRO_EM_REGIME : DINHEIRO_SEM_TARIFARIO_ATUAL;
}

static void dinPublicar(SituacaoDoDinheiro situacao) {
  EstadoDinheiro& d = dinTrabalho;
  d.situacao.definir(situacao);
  if (dinContasMedidas) {
    d.duracaoDasContas.definir(dinDuracaoDasContas);
    d.duracaoMaximaDasContas.definir(dinDuracaoMaximaDasContas);
  }
  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DO_DINHEIRO);
  d.cadenciaMs.definir(DIN_CADENCIA_MS);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());
  estadoDaTarefa.publicar(d);
}

static void dinheiroTarefa(void* /*parametro*/) {
  configuracaoCarregar(REGISTO_DA_TAREFA, &dinTrabalho);

  //  Os ficheiros precisam da flash, e os remotos da região, para deitar fora
  //  os de outra.
  for (;;) {
    Regiao      regiao = REGIAO_CONTINENTE;
    const char* texto  = nullptr;
    if (armazenamentoMontagemDecidida() && dinRegiao(regiao, texto)) break;
    dinPublicar(DINHEIRO_A_ESPERA_DA_FLASH);
    vTaskDelay(pdMS_TO_TICKS(DIN_CADENCIA_MS));
  }
  dinCarregar(true, true);

  bool    mundoMarcado   = false;
  int64_t ultimasContas  = 0;
  bool    contasFeitas   = false;
  bool    faturaNasContas     = false;   // se as últimas contas já tinham a energia de cada âmbito
  bool    estimativaNasContas = false;
  for (;;) {
    //  A avaliacaoCustos gravada sem reiniciar: a gravação acorda a tarefa, e
    //  publica-se nesta passagem.
    configuracaoAplicarNovos(REGISTO_DA_TAREFA, &dinTrabalho, true);

    const bool recarregarLocal  = dinRecarregarLocal;
    const bool recarregarRemoto = dinRecarregarRemoto;
    if (recarregarLocal || recarregarRemoto) {
      dinRecarregarLocal  = false;
      dinRecarregarRemoto = false;
      dinCarregar(recarregarLocal, recarregarRemoto);
      contasFeitas = false;
    }

    MundoDoDinheiro mundo = {};
    sondagemMundoConsultar(dinCopiarMundo, &mundo);
    if (mundo.apurado && !mundoMarcado) {
      marcarExistenciaNoMundo(TABELA_DE_DADOS, NUMERO_DE_DADOS, &dinTrabalho, mundo.mundo);
      mundoMarcado = true;
    }

    //  A subscrição mudou: as contas refazem-se já, sem esperar pelo minuto.
    bool comSubscricao = false;
    ligacaoRemotaConsultar(dinCopiarSubscricao, &comSubscricao);
    if (comSubscricao != dinComSubscricao) {
      dinComSubscricao = comSubscricao;
      contasFeitas     = false;
    }

    EnergiaDoDinheiro energia = {};
    agregacaoEnergiaConsultar(dinCopiarEnergia, &energia);
    int64_t agoraUtc = 0;
    const bool temHora = relogioAgora(agoraUtc);

    //  Os remotos passaram o valido_ate, ou voltaram a valer com outra lista:
    //  as contas refazem-se já.
    const bool emVigor = dinRemotosEmVigorAgora(temHora, agoraUtc);
    if (emVigor != dinRemotosEmVigor) {
      dinRemotosEmVigor = emVigor;
      contasFeitas      = false;
    }

    //  A energia de um âmbito passou a existir: as contas refazem-se já. No
    //  arranque, as primeiras saem vazias, porque a hora chega antes de a
    //  reconstrução da energia acabar.
    const bool temFatura     = energia.temPeriodo && energia.fatura.tem;
    const bool temEstimativa = energia.temPeriodo && energia.estimativa.tem;
    if ((temFatura && !faturaNasContas) || (temEstimativa && !estimativaNasContas)) contasFeitas = false;

    if (mundo.apurado && temHora &&
        (!contasFeitas || agoraEmMs() - ultimasContas >= DIN_CONTAS_DE_MINUTO_MS)) {
      dinFazerContas(mundo, energia, agoraUtc);
      dinAvisoDaPotencia(mundo);
      ultimasContas       = agoraEmMs();
      contasFeitas        = true;
      faturaNasContas     = temFatura;
      estimativaNasContas = temEstimativa;
    }
    if (mundo.apurado) dinPorHora(mundo, energia);

    dinPublicar(dinSituacao(mundo, energia));
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(DIN_CADENCIA_MS));
  }
}

// ---------------------------------------------------------------------------
//  As rotas
// ---------------------------------------------------------------------------

//  Um preço em 1e-8 € para euros, ou null sem valor.
static void dinEuros(JsonObject o, const char* chave, int64_t preco) {
  if (preco == CONTAS_SEM_VALOR) o[chave] = nullptr;
  else o[chave] = (double)preco / 100000000.0;
}

//  A data AAAAMMDD em AAAA-MM-DD.
static void dinDataIso(int32_t data, char (&destino)[11]) {
  snprintf(destino, sizeof(destino), "%04ld-%02ld-%02ld", (long)(data / 10000), (long)(data / 100 % 100),
           (long)(data % 100));
}

//  O modelo da região, para a página começar um cliente ou um tarifário: as
//  taxas de IVA, as fronteiras da lei, os valores de partida e a tabela da lei
//  de hoje, inteira (a TAR normal e a social de cada potência e de cada
//  energia, a DGEG de casa e de empresa, a contribuição audiovisual e o IEC).
static void dinRotaModelo(const PedidoDaRota& /*pedido*/, RespostaDaRota& resposta) {
  Regiao      regiao = REGIAO_CONTINENTE;
  const char* texto  = nullptr;
  if (!dinRegiao(regiao, texto)) {
    resposta.erro(503, "a região ainda não está carregada");
    return;
  }
  const ModeloDaRegiao& m       = dinModeloDe(regiao);
  int64_t               agora   = 0;
  const TabelaDaLei*    tabela  = contasTabelaDaLei(relogioAgora(agora) ? contasDataDeUtc(agora) : 99991231);
  char                  data[11];
  dinDataIso(tabela->inicio, data);

  JsonDocument doc;
  doc["versao_esquema"]       = DIN_VERSAO_DO_ESQUEMA;
  doc["regiao"]               = texto;
  doc["maximo_de_tarifarios"] = DIN_MAXIMO_DE_LOCAIS;
  JsonObject iva              = doc["iva"].to<JsonObject>();
  iva["reduzido_pct"]         = m.ivaReduzidoPct;
  iva["normal_pct"]           = m.ivaNormalPct;
  doc["tar_separada_ate_kva"]    = CONTAS_TAR_SEPARADA_ATE_KVA / 1000.0;
  doc["iva_reduzido_ate_kva"]    = CONTAS_IVA_REDUZIDO_ATE_KVA / 1000.0;
  doc["iva_reduzido_kwh_30dias"] = DIN_IVA_REDUZIDO_KWH_30_DIAS;
  doc["reparticao_tarifa_social_eur_kwh"] = DIN_TARIFA_SOCIAL_KWH;

  JsonObject lei = doc["tabela"].to<JsonObject>();
  lei["inicio"]  = data;
  JsonArray pot  = lei["potencias"].to<JsonArray>();
  for (uint8_t i = 0; i < tabela->potencias; i++) {
    const TarDaPotencia& tp = tabela->potencia[i];
    JsonObject           o  = pot.add<JsonObject>();
    o["kva"]                = tp.kvaMilesimos / 1000.0;
    dinEuros(o, "tar", tp.normal);
    dinEuros(o, "tar_social", tp.social);
  }
  static const char* const OPCOES[] = {"simples", "bi_horario", "tri_horario"};
  JsonArray                en       = lei["energia"].to<JsonArray>();
  for (uint8_t f = 0; f < tabela->faixas; f++) {
    const TarDaEnergia& e = tabela->energia[f];
    JsonObject          o = en.add<JsonObject>();
    o["ate_kva"]          = e.ateKvaMilesimos / 1000.0;
    o["social_ate_kva"]   = e.socialAteKvaMilesimos / 1000.0;
    for (uint8_t social = 0; social < 2; social++) {
      JsonObject lado = o[social ? "tar_social" : "tar"].to<JsonObject>();
      for (uint8_t op = 0; op < 3; op++) {
        const int64_t* v = social ? e.social[op] : e.normal[op];
        if (v[0] == CONTAS_SEM_VALOR) continue;
        JsonObject per = lado[OPCOES[op]].to<JsonObject>();
        for (uint8_t q = 0; q < contasPeriodosDaOpcao((OpcaoDoTarifario)op); q++) {
          dinEuros(per, dinNomeDoPeriodo((OpcaoDoTarifario)op, q), v[q]);
        }
      }
    }
  }
  //  Ao mês: a DGEG à taxa normal, a contribuição audiovisual à reduzida; o
  //  IEC por kWh, à normal.
  dinEuros(lei, "dgeg_casa_ao_mes", tabela->dgegCasa);
  dinEuros(lei, "dgeg_empresa_ao_mes", tabela->dgegEmpresa);
  dinEuros(lei, "cav_ao_mes", tabela->cav);
  dinEuros(lei, "iec_eur_kwh", tabela->iec);

  resposta.comecar(200, "application/json; charset=utf-8", -1, nullptr);
  TextoDaRota saida(resposta);
  serializeJson(doc, saida);
}

//  O corpo de um POST, para a PSRAM: o ficheiro inteiro.
static char* dinLerCorpo(const PedidoDaRota& pedido, size_t maximo, size_t& lidos, RespostaDaRota& resposta) {
  if (pedido.tamanhoDoCorpo == 0) {
    resposta.erro(400, "falta o corpo: o ficheiro dos tarifários, em JSON");
    return nullptr;
  }
  if (pedido.tamanhoDoCorpo > maximo) {
    resposta.erro(413, DIN_TEXTO_DO_MOTIVO[DIN_RECUSA_GRANDE_DEMAIS]);
    return nullptr;
  }
  char* texto = static_cast<char*>(heap_caps_malloc(pedido.tamanhoDoCorpo + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (texto == nullptr) texto = static_cast<char*>(malloc(pedido.tamanhoDoCorpo + 1));
  if (texto == nullptr) {
    resposta.erro(503, DIN_TEXTO_DO_MOTIVO[DIN_RECUSA_SEM_MEMORIA]);
    return nullptr;
  }
  if (!rotasLerCorpo(pedido, texto, pedido.tamanhoDoCorpo + 1, lidos)) {
    free(texto);
    resposta.erro(400, "o corpo não se leu inteiro");
    return nullptr;
  }
  return texto;
}

//  Valida e grava um dos ficheiros; a tarefa relê-o logo a seguir.
static void dinRotaGravar(const PedidoDaRota& pedido, RespostaDaRota& resposta, bool remoto) {
  const size_t maximo = remoto ? DIN_TAMANHO_MAXIMO_DO_REMOTO : DIN_TAMANHO_MAXIMO_DO_LOCAL;
  size_t       lidos  = 0;
  char*        texto  = dinLerCorpo(pedido, maximo, lidos, resposta);
  if (texto == nullptr) return;

  Regiao      regiao     = REGIAO_CONTINENTE;
  const char* textoDaReg = nullptr;
  dinRegiao(regiao, textoDaReg);

  const uint8_t        capacidade = remoto ? DIN_MAXIMO_DE_REMOTOS : DIN_MAXIMO_DE_LOCAIS;
  TarifarioDoDinheiro* rascunho   = static_cast<TarifarioDoDinheiro*>(
      heap_caps_calloc(capacidade, sizeof(TarifarioDoDinheiro), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (rascunho == nullptr) {
    free(texto);
    resposta.erro(503, DIN_TEXTO_DO_MOTIVO[DIN_RECUSA_SEM_MEMORIA]);
    return;
  }
  ClienteDoDinheiro          cliente = {};
  const LeituraDosTarifarios r       = dinLerTarifarios(texto, lidos, remoto, textoDaReg, dinIvaDe(regiao), rascunho,
                                                        capacidade, &cliente);
  free(rascunho);
  const uint8_t ficheiro = remoto ? DIN_FICHEIRO_REMOTO : DIN_FICHEIRO_LOCAL;
  if (r.motivo != DIN_RECUSA_NENHUMA) {
    free(texto);
    char descricao[128];
    if (r.doTarifario) {
      snprintf(descricao, sizeof(descricao), "tarifário %u (a contar do 0): %s", (unsigned)r.indice,
               DIN_TEXTO_DO_MOTIVO[r.motivo]);
    } else {
      snprintf(descricao, sizeof(descricao), "o ficheiro: %s", DIN_TEXTO_DO_MOTIVO[r.motivo]);
    }
    resposta.erro(422, descricao);
    return;
  }

  const char* nome   = remoto ? FICHEIRO_DOS_TARIFARIOS_REMOTOS : FICHEIRO_DOS_TARIFARIOS_LOCAIS;
  const bool  gravou = armazenamentoGravarFicheiro(nome, reinterpret_cast<const uint8_t*>(texto), lidos);
  free(texto);
  if (!gravou) {
    registarLog(LOG_FALHA, LOG_GRAVACAO_DOS_TARIFARIOS_FALHOU, (int32_t)ficheiro);
    resposta.erro(503, "a gravação na flash falhou");
    return;
  }
  registarLog(LOG_NOTA, LOG_TARIFARIOS_GRAVADOS, (int32_t)(ficheiro * 100 + r.aceites));
  if (remoto) dinRecarregarRemoto = true;
  else dinRecarregarLocal = true;
  if (dinheiroHandle != nullptr) xTaskNotifyGive(dinheiroHandle);

  EscritorJson json(resposta);
  json.abrirObjeto();
  json.booleano("gravado", true);
  json.inteiro("aceites", r.aceites);
  json.inteiro("de_outra_regiao", r.deOutraRegiao);
  json.inteiro("partes_indexadas", r.indexadas);
  json.fecharObjeto();
}

static void dinRotaTarifarios(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  dinRotaGravar(pedido, resposta, false);
}

static void dinRotaRemotos(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  dinRotaGravar(pedido, resposta, true);
}

// ---------------------------------------------------------------------------
//  O contrato
// ---------------------------------------------------------------------------

void dinheiroLer(EstadoDinheiro& destino) { estadoDaTarefa.ler(destino); }

void dinheiroConsultar(void (*funcao)(const EstadoDinheiro& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoDinheiro& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor e os textos em flash.

static const char* dinNomeDoFicheiro(int32_t ficheiro) {
  return (ficheiro == DIN_FICHEIRO_REMOTO) ? "remoto" : "local";
}

static void dinTraduzirQuantos(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s, %ld tarifários", dinNomeDoFicheiro(valor / 100), (long)(valor % 100));
}

//  ficheiro × 10000 + tarifário × 100 + motivo; o tarifário a contar do 1, e
//  0 numa recusa do ficheiro inteiro.
static void dinTraduzirRecusa(int32_t valor, char* destino, size_t tamanho) {
  const int32_t motivo    = valor % 100;
  const int32_t tarifario = (valor / 100) % 100;
  const char*   texto     = (motivo >= 0 && motivo < DIN_NUMERO_DE_MOTIVOS) ? DIN_TEXTO_DO_MOTIVO[motivo]
                                                                          : "motivo desconhecido";
  if (tarifario > 0) {
    snprintf(destino, tamanho, "%s, tarifário %ld: %s", dinNomeDoFicheiro(valor / 10000), (long)tarifario, texto);
  } else {
    snprintf(destino, tamanho, "%s: %s", dinNomeDoFicheiro(valor / 10000), texto);
  }
}

static void dinTraduzirFicheiro(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", dinNomeDoFicheiro(valor));
}

void dinheiroIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&dinTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DO_DINHEIRO);
  }

  dinTarifarios = static_cast<TarifarioDoDinheiro*>(
      heap_caps_calloc(DIN_MAXIMO_DE_TARIFARIOS, sizeof(TarifarioDoDinheiro), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (dinTarifarios == nullptr) {
    dinTarifarios = static_cast<TarifarioDoDinheiro*>(calloc(DIN_MAXIMO_DE_TARIFARIOS, sizeof(TarifarioDoDinheiro)));
  }

  LOGS_REGISTAR_TRADUTOR(LOG_TARIFARIOS_LIDOS,               dinTraduzirQuantos);
  LOGS_REGISTAR_TRADUTOR(LOG_TARIFARIOS_RECUSADOS,           dinTraduzirRecusa);
  LOGS_REGISTAR_TRADUTOR(LOG_TARIFARIOS_GRAVADOS,            dinTraduzirQuantos);
  LOGS_REGISTAR_TRADUTOR(LOG_GRAVACAO_DOS_TARIFARIOS_FALHOU, dinTraduzirFicheiro);

  rotasRegistar(ROTA_DINHEIRO_MODELO, METODO_DA_ROTA_GET, ORIGEM_LOCAL, false, dinRotaModelo,
                "os valores de partida de um tarifário novo, na região do Mostrador");
  rotasRegistar(ROTA_DINHEIRO_TARIFARIOS, METODO_DA_ROTA_POST, ORIGEM_LOCAL, false, dinRotaTarifarios,
                "grava os tarifários do cliente: o ficheiro inteiro, validado antes de se gravar");
  rotasRegistar(ROTA_DINHEIRO_REMOTOS, METODO_DA_ROTA_POST, ORIGEM_LOCAL, true, dinRotaRemotos,
                "grava os tarifários do servidor, para ensaio sem o túnel");

  estadoDaTarefa.publicar(dinTrabalho);

  if (dinTarifarios == nullptr ||
      xTaskCreatePinnedToCore(dinheiroTarefa, "dinheiro", PILHA_DO_DINHEIRO, nullptr, PRIORIDADE_DO_DINHEIRO,
                              &dinheiroHandle, NUCLEO_DO_DINHEIRO) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DO_DINHEIRO);
  }
}
