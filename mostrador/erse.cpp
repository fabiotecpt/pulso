// ============================================================================
//  erse.cpp — Os períodos horários da ERSE
//
//  PAPEL
//    Diz em que período horário cai um instante (erse_dados.h): no ciclo
//    diário, no ciclo semanal e o da opção tarifária do cliente.
//
//    O BI DERIVA-SE DO TRI: vazio fica vazio, cheia e ponta são fora de vazio.
//    Vale porque os vazios do bi e do tri coincidem em todas as regiões e
//    ciclos — e isso não se assume, confere-se no arranque contra a folha do
//    bi que a tabela ainda traz.
//
//  LÊ        a região (3006) e a hora, da relogio; o ciclo do contador (9006),
//            da sondagem_mundo; a opção do tarifário atual do consumo, do
//            dinheiro; o período do contador (11), do codec_mundo, só para a
//            comparação.
//  CHAMA     relogioAgora, relogioUtcDe e relogioParaHoraLegal: a conversão de
//            horas é da relogio.
//
//  ---------------------------------------------------------------------------
//  A TABELA
//  ---------------------------------------------------------------------------
//  Fonte única: o JSON da ERSE em texto. A do código está no tabela_erse.h; na
//  flash pode haver uma mais recente (FICHEIRO_DA_TABELA_ERSE). Decide-se uma
//  vez, no arranque: a da flash só se usa se for válida e mais recente do que
//  a do código. Cada desfecho vai para o log.
//
//  Hierarquia: região -> ciclo -> opção -> época -> dia -> folha. A folha tem
//  96 caracteres, um por quarto de hora, indexada pelo INÍCIO do quarto em
//  hora LEGAL: quarto = hora * 4 + minuto / 15.
//
//  As chaves da região e do ciclo no JSON são os textos das opções da Regiao e
//  do CicloHorario, pedidos ao registo pelo número da linha da dona: os
//  mesmos textos num sítio só. As folhas indexam-se pelos mesmos enums, e a
//  época pelo HorarioLegal da relogio.
//
//  Da região extraem-se as folhas do tri dos DOIS ciclos. O ArduinoJson
//  analisa com FILTRO: o documento em memória é só o que se pediu, e vive o
//  tempo da extração.
//
//  A ÉPOCA TIRA-SE DO NOME DA CHAVE, e é isto que segue as ilhas sem as
//  escrever à mão:
//    verao_legal / inverno_legal  -> pela hora legal de verão em vigor
//    verao_meses / inverno_meses  -> pelo mês legal, contra "epocas"
//  Cada ciclo segue a regra da sua própria chave.
//
//  Feriados ficam fora do formato: em BTN contam como o dia da semana.
//
//  A extração repete-se quando a região muda, e a região só muda com
//  reinício: na prática é uma vez, quando a relogio a publica. O ciclo do
//  contador não obriga a extrair: os dois ciclos estão sempre cá.
//
//  ---------------------------------------------------------------------------
//  A VALIDAÇÃO, UMA VEZ NO ARRANQUE
//  ---------------------------------------------------------------------------
//  Confere-se a tabela INTEIRA: o cabeçalho e a versão; para cada região e
//  cada ciclo, se o tri e o bi existem e têm folhas válidas; e se os vazios do
//  bi batem com os do tri, quarto a quarto. Uma discrepância é um log, e
//  segue-se com o que há: sem tabela o produto não funcionava. O
//  validacaoDaTabela diz a primeira.
//
//  ---------------------------------------------------------------------------
//  A COMPARAÇÃO COM O CONTADOR
//  ---------------------------------------------------------------------------
//  Compara-se o período que a ERSE dá no CICLO DO CONTADOR para o INSTANTE DA
//  LEITURA (o nascimento do 11) com o que o contador disse nela — nunca com o
//  agora, que pode já ser outro quarto. Só uma leitura a pelo menos 60 s das
//  duas fronteiras do quarto, e cada leitura uma vez. Só as transições vão ao
//  log.
//
//  ---------------------------------------------------------------------------
//  CADÊNCIA
//  ---------------------------------------------------------------------------
//  Pronta, dorme até à fronteira do quarto seguinte, mas nunca mais de 30 s:
//  um salto do relógio ou uma mudança de ciclo não podem esperar quinze
//  minutos para ser vistos. Por apurar, volta a olhar a cada segundo.
// ============================================================================

#include "erse.h"
#include "relogio.h"
#include "sondagem_mundo.h"
#include "codec_mundo.h"
#include "armazenamento.h"
#include "dinheiro.h"
#include "registo.h"
#include "logs.h"
#include "tabela_erse.h"
#include "rotas.h"

#define LISTA_DADOS     "erse_dados.h"
#define ESTADO          EstadoErse
#define NOME_DA_TAREFA  "erse"
#define BLOCO_DA_TAREFA BLOCO_DA_ERSE
#include "gerar_tabela.h"

static TaskHandle_t erseHandle = nullptr;

static const int64_t ERSE_SEGUNDOS_POR_QUARTO = 900LL;
static const uint8_t ERSE_QUARTOS_POR_DIA     = 96;

//  O teto do sono quando está pronta, e a espera quando ainda não está.
static const int64_t ERSE_TETO_DA_ESPERA_MS    = 30000LL;
static const int64_t ERSE_ESPERA_POR_APURAR_MS = 1000LL;

//  O maior ficheiro de tabela que se aceita da flash. A do código tem cerca de
//  8 KB; o teto dá folga para tabelas maiores sem deixar um ficheiro qualquer
//  encher a PSRAM.
static const int32_t ERSE_TETO_DA_TABELA_NA_FLASH = 32768;

//  A distância mínima de uma leitura do contador às fronteiras do quarto para
//  entrar na comparação. Em segundos, como o UTC.
static const int64_t ERSE_MARGEM_DA_COMPARACAO_S = 60LL;

//  O quarto que, no log do bi a divergir do tri, diz que as épocas dos dois
//  seguem regras diferentes. Não há quarto 96 numa folha.
static const int32_t ERSE_QUARTO_DAS_EPOCAS = 96;

//  Os fatores dos valores dos logs (vocabulario.h).
static const int32_t ERSE_FATOR_DO_PERIODO_DA_ERSE = 1000;
static const int32_t ERSE_FATOR_DO_RAMO            = 1000;
static const int64_t ERSE_DIVISOR_DA_DATA_DA_VERSAO = 10000LL;   // AAAAMMDDhhmm -> AAAAMMDD

// ---------------------------------------------------------------------------
//  As folhas
// ---------------------------------------------------------------------------
//  [ciclo][época][dia][quarto]. O ciclo é o CicloHorario e a época o
//  HorarioLegal: os mesmos números das donas. O dia é o do JSON: os úteis, o
//  sábado e o domingo; o ciclo diário só usa os úteis.
static const uint8_t ERSE_NUMERO_DE_CICLOS = 2;
static const uint8_t ERSE_NUMERO_DE_EPOCAS = 2;
static const uint8_t ERSE_NUMERO_DE_DIAS   = 3;

static_assert(CICLO_SEMANAL < ERSE_NUMERO_DE_CICLOS && CICLO_DIARIO < ERSE_NUMERO_DE_CICLOS &&
                  CICLO_SEMANAL != CICLO_DIARIO,
              "as folhas indexam-se pelo CicloHorario");
static_assert(HORARIO_DE_INVERNO < ERSE_NUMERO_DE_EPOCAS && HORARIO_DE_VERAO < ERSE_NUMERO_DE_EPOCAS &&
                  HORARIO_DE_INVERNO != HORARIO_DE_VERAO,
              "as folhas indexam-se pelo HorarioLegal");

static const uint8_t ERSE_DIA_UTIL    = 0;
static const uint8_t ERSE_DIA_SABADO  = 1;
static const uint8_t ERSE_DIA_DOMINGO = 2;

typedef char FolhasDeUmCiclo[ERSE_NUMERO_DE_EPOCAS][ERSE_NUMERO_DE_DIAS][ERSE_QUARTOS_POR_DIA + 1];

static const CicloHorario ERSE_CICLOS[ERSE_NUMERO_DE_CICLOS] = {CICLO_DIARIO, CICLO_SEMANAL};

//  As chaves das opções no JSON, e as letras que cada uma pode ter numa folha.
//  Só o bi e o tri têm folhas.
static const char* ERSE_CHAVE_DO_TRI  = "tri";
static const char* ERSE_CHAVE_DO_BI   = "bi";
static const char* ERSE_LETRAS_DO_TRI = "VCP";
static const char* ERSE_LETRAS_DO_BI  = "VF";

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  Monta-se aqui e publica-se inteiro no fim de cada passagem. Só esta tarefa
//  lhe toca.
static EstadoErse erseTrabalho;

void erseLer(EstadoErse& destino) { estadoDaTarefa.ler(destino); }

void erseAvisarOpcao() {
  if (erseHandle != nullptr) xTaskNotifyGive(erseHandle);
}

void erseConsultar(void (*funcao)(const EstadoErse& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoErse& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  O que a classificação lê, debaixo da tranca
// ---------------------------------------------------------------------------
//  Escrito SÓ pela tarefa, e lido pela erseClassificarPeriodo em qualquer
//  tarefa. Tudo o que a classificação lê está sob esta tranca e muda de uma
//  vez: ninguém classifica com folhas novas e época velha. A própria tarefa lê
//  estas variáveis sem tranca, porque é a única que as escreve.

static SemaphoreHandle_t erseTranca = nullptr;

//  O que a extração apurou: pronta, ou porque não. Só diz respeito à região e
//  à tabela; o ciclo e a hora juntam-se na classificação.
static SituacaoDaErse  erseSituacaoDoRamo = ERSE_SEM_REGIAO;
static bool            erseTriPorMeses[ERSE_NUMERO_DE_CICLOS] = {false, false};
static uint16_t        erseMesesDeVerao   = 0;   // bit m = o mês m é verão
static FolhasDeUmCiclo erseFolhas[ERSE_NUMERO_DE_CICLOS];

//  O ciclo do contador (9006), e a opção tarifária: a do tarifário atual do
//  consumo, que o dinheiro dá a cada passagem. Sem ele, não há opção.
static bool            erseTemCiclo = false;
static CicloHorario    erseCiclo    = CICLO_DESCONHECIDO;
static bool            erseTemOpcao = false;
static OpcaoTarifaria  erseOpcao    = OPCAO_SIMPLES;

//  A tabela em uso: a do código até a tarefa decidir.
static const char*     erseTextoEmUso   = TABELA_ERSE_DO_CODIGO;
static size_t          erseTamanhoEmUso = sizeof(TABELA_ERSE_DO_CODIGO) - 1;

//  Onde a extração e a validação montam as folhas antes de as trocar. São da
//  tarefa e só dela, e estáticas para não pesarem na pilha. Na extração, uma
//  por ciclo; na validação, a primeira leva o tri e a segunda o bi do ramo que
//  se confere.
static FolhasDeUmCiclo erseNovas[2];
static const uint8_t   ERSE_NOVAS_DO_TRI = 0;
static const uint8_t   ERSE_NOVAS_DO_BI  = 1;

//  A região da última extração, para extrair só quando muda.
static bool    erseJaExtraiu          = false;
static bool    erseRegiaoExtraidaTem  = false;
static Regiao  erseRegiaoExtraida     = REGIAO_CONTINENTE;

//  A última leitura do contador comparada, e o que deu.
static bool    erseJaComparou         = false;
static int64_t erseLeituraComparadaEm = 0;

static bool erseTrancar() {
  return erseTranca != nullptr && xSemaphoreTake(erseTranca, portMAX_DELAY) == pdTRUE;
}

static void erseDestrancar() { xSemaphoreGive(erseTranca); }

// ---------------------------------------------------------------------------
//  Contas
// ---------------------------------------------------------------------------

//  O resto que arredonda para baixo também nos negativos: um UTC é positivo,
//  mas não custa nada.
static int64_t erseRestoPorDefeito(int64_t a, int64_t b) {
  const int64_t r = a % b;
  return (r < 0) ? r + b : r;
}

static int64_t erseInicioDoQuarto(int64_t utc) {
  return utc - erseRestoPorDefeito(utc, ERSE_SEGUNDOS_POR_QUARTO);
}

// ---------------------------------------------------------------------------
//  As opções das outras tarefas, pelo número da linha
// ---------------------------------------------------------------------------
//  As listas da Regiao e do CicloHorario são privadas das donas. Os textos
//  (as chaves do JSON) e os rótulos (os logs) pedem-se ao registo, pela linha
//  do dado que as usa. São tabelas em flash: lê-las não tranca nada.

static const ListaDeOpcoes* erseListaDoDado(uint16_t numero) {
  const RegistoDeTarefa* tarefa = registoPorNumero(numero);
  if (tarefa == nullptr) return nullptr;
  const LinhaDado* linha = registoLinhaPorNumero(*tarefa, numero);
  return (linha != nullptr) ? linha->opcoes : nullptr;
}

static const char* erseTextoDaOpcao(uint16_t numero, int32_t valor) {
  const Opcao* opcao = opcaoDoValor(erseListaDoDado(numero), valor);
  return (opcao != nullptr) ? opcao->texto : nullptr;
}

static const char* erseRotuloDaOpcao(const ListaDeOpcoes* lista, int32_t valor) {
  const Opcao* opcao = opcaoDoValor(lista, valor);
  return (opcao != nullptr) ? opcao->rotulo : "?";
}

// ---------------------------------------------------------------------------
//  Leitura das folhas
// ---------------------------------------------------------------------------

//  Uma folha só serve se tiver os 96 quartos e só as letras desta opção. Um
//  'P' numa folha bi-horária é tão errado como uma folha curta: classificava
//  ponta a quem não a tem no contrato.
static bool erseCopiarFolha(JsonVariantConst valor, const char* permitidas, char* destino) {
  if (!valor.is<const char*>()) return false;
  const char* folha = valor.as<const char*>();
  if (folha == nullptr || strlen(folha) != ERSE_QUARTOS_POR_DIA) return false;

  for (uint8_t i = 0; i < ERSE_QUARTOS_POR_DIA; i++) {
    if (strchr(permitidas, folha[i]) == nullptr) return false;
  }
  memcpy(destino, folha, ERSE_QUARTOS_POR_DIA);
  destino[ERSE_QUARTOS_POR_DIA] = '\0';
  return true;
}

//  Uma época: no diário é a própria folha, a dos úteis; no semanal é um
//  objeto com os três dias.
static bool erseCopiarEpoca(JsonVariantConst epoca, bool semanal, const char* permitidas,
                            HorarioLegal indice, FolhasDeUmCiclo& folhas) {
  if (!semanal) return erseCopiarFolha(epoca, permitidas, folhas[indice][ERSE_DIA_UTIL]);

  return erseCopiarFolha(epoca["uteis"],   permitidas, folhas[indice][ERSE_DIA_UTIL]) &&
         erseCopiarFolha(epoca["sabado"],  permitidas, folhas[indice][ERSE_DIA_SABADO]) &&
         erseCopiarFolha(epoca["domingo"], permitidas, folhas[indice][ERSE_DIA_DOMINGO]);
}

//  Os meses de verão, para as épocas por meses. Cada mês tem de estar numa e
//  só numa das duas listas: um mês em falta ficava sem época, e um repetido
//  era a tabela a contradizer-se.
static bool erseLerMeses(JsonVariantConst epocas, uint16_t& mascaraDeVerao) {
  JsonArrayConst verao   = epocas["verao_meses"].as<JsonArrayConst>();
  JsonArrayConst inverno = epocas["inverno_meses"].as<JsonArrayConst>();
  if (verao.isNull() || inverno.isNull()) return false;

  uint16_t vistos  = 0;
  uint16_t doVerao = 0;

  for (JsonVariantConst mes : verao) {
    const int m = mes | 0;
    if (m < 1 || m > 12 || (vistos & (1u << m))) return false;
    vistos  |= (uint16_t)(1u << m);
    doVerao |= (uint16_t)(1u << m);
  }
  for (JsonVariantConst mes : inverno) {
    const int m = mes | 0;
    if (m < 1 || m > 12 || (vistos & (1u << m))) return false;
    vistos |= (uint16_t)(1u << m);
  }

  //  Bits 1..12 todos acesos.
  if (vistos != 0x1FFE) return false;
  mascaraDeVerao = doVerao;
  return true;
}

//  Uma opção de um ramo — o objeto "tri" ou "bi" de uma região e de um ciclo.
//  Escreve as folhas, diz se a época vai pelos meses e, nesse caso, lê a
//  máscara dos meses de verão. Serve a extração e a validação, que assim
//  aceitam e recusam exatamente o mesmo.
static ValidacaoDaTabela erseLerOpcao(JsonVariantConst ramo, JsonVariantConst epocas, bool semanal,
                                      const char* permitidas, FolhasDeUmCiclo& folhas,
                                      bool& porMeses, uint16_t& mesesDeVerao) {
  if (ramo.isNull()) return TABELA_RAMO_EM_FALTA;

  if (!ramo["verao_legal"].isNull() && !ramo["inverno_legal"].isNull()) {
    porMeses = false;
    if (!erseCopiarEpoca(ramo["inverno_legal"], semanal, permitidas, HORARIO_DE_INVERNO, folhas) ||
        !erseCopiarEpoca(ramo["verao_legal"], semanal, permitidas, HORARIO_DE_VERAO, folhas)) {
      return TABELA_FOLHA_INVALIDA;
    }
    return TABELA_VALIDA;
  }

  if (!ramo["verao_meses"].isNull() && !ramo["inverno_meses"].isNull()) {
    porMeses = true;
    if (!erseLerMeses(epocas, mesesDeVerao) ||
        !erseCopiarEpoca(ramo["inverno_meses"], semanal, permitidas, HORARIO_DE_INVERNO, folhas) ||
        !erseCopiarEpoca(ramo["verao_meses"], semanal, permitidas, HORARIO_DE_VERAO, folhas)) {
      return TABELA_FOLHA_INVALIDA;
    }
    return TABELA_VALIDA;
  }

  //  O ramo existe mas não tem as duas épocas de nenhuma das regras.
  return TABELA_FOLHA_INVALIDA;
}

//  As folhas só se leem como 96 quartos de hora legal. Outra coisa aqui é
//  outra tabela, e não se adivinha como se lê.
static bool erseCabecalhoValido(JsonVariantConst documento) {
  return strcmp(documento["hora"] | "", "legal") == 0 && (documento["resolucao_min"] | 0) == 15;
}

//  A versão de uma tabela. Zero quando não se lê: é o sinal de tabela
//  inválida, e não uma versão.
static uint64_t erseLerVersao(const char* texto, size_t tamanho) {
  JsonDocument filtro;
  filtro["v"] = true;

  JsonDocument documento;
  if (deserializeJson(documento, texto, tamanho, DeserializationOption::Filter(filtro))) return 0;
  if (!documento["v"].is<uint64_t>()) return 0;
  return documento["v"].as<uint64_t>();
}

// ---------------------------------------------------------------------------
//  A validação de uma tabela inteira — no arranque
// ---------------------------------------------------------------------------

//  Os valores dos logs de um ramo (vocabulario.h).
static int32_t erseRamoDoLog(Regiao regiao, CicloHorario ciclo) {
  return (int32_t)regiao * 10 + (int32_t)ciclo;
}

static int32_t erseRamoComOpcaoDoLog(Regiao regiao, CicloHorario ciclo, OpcaoTarifaria opcao) {
  return erseRamoDoLog(regiao, ciclo) * 10 + (int32_t)opcao;
}

//  O que se encontrou até agora: fica a primeira discrepância.
static void erseAnotar(ValidacaoDaTabela& primeira, ValidacaoDaTabela nova) {
  if (primeira == TABELA_VALIDA) primeira = nova;
}

//  Os vazios do bi contra os do tri, quarto a quarto, nas folhas que o ciclo
//  usa. Diz só a primeira diferença: chega para saber que divergem e onde ir
//  ver.
static bool erseBiBateComTri(const FolhasDeUmCiclo& tri, const FolhasDeUmCiclo& bi, bool semanal,
                             bool triPorMeses, bool biPorMeses, int32_t ramo) {
  if (triPorMeses != biPorMeses) {
    registarLog(LOG_AVISO, LOG_TABELA_ERSE_BI_DIVERGE_DO_TRI,
                ramo * ERSE_FATOR_DO_RAMO + ERSE_QUARTO_DAS_EPOCAS);
    return false;
  }

  const uint8_t dias = semanal ? ERSE_NUMERO_DE_DIAS : 1;
  for (uint8_t epoca = 0; epoca < ERSE_NUMERO_DE_EPOCAS; epoca++) {
    for (uint8_t dia = 0; dia < dias; dia++) {
      for (uint8_t quarto = 0; quarto < ERSE_QUARTOS_POR_DIA; quarto++) {
        const bool vazioNoTri = (tri[epoca][dia][quarto] == 'V');
        const bool vazioNoBi  = (bi[epoca][dia][quarto] == 'V');
        if (vazioNoTri == vazioNoBi) continue;
        registarLog(LOG_AVISO, LOG_TABELA_ERSE_BI_DIVERGE_DO_TRI,
                    ramo * ERSE_FATOR_DO_RAMO + (int32_t)quarto);
        return false;
      }
    }
  }
  return true;
}

//  Uma opção de um ramo que não se leu: um log, e a discrepância anotada.
static void erseDiscrepanciaDoRamo(ValidacaoDaTabela resultado, int32_t ramoComOpcao,
                                   ValidacaoDaTabela& primeira) {
  registarLog(LOG_FALHA,
              resultado == TABELA_RAMO_EM_FALTA ? LOG_TABELA_ERSE_RAMO_EM_FALTA
                                                : LOG_TABELA_ERSE_FOLHA_INVALIDA,
              ramoComOpcao);
  erseAnotar(primeira, resultado);
}

//  Todas as regiões da Regiao, os dois ciclos, o tri e o bi de cada. Analisa
//  uma região e um ciclo de cada vez, com filtro, para nunca ter a tabela
//  inteira em memória. Não toca nas folhas em uso: escreve só nas novas.
static ValidacaoDaTabela erseValidarTabela(const char* texto, size_t tamanho,
                                           OrigemDaTabela origem) {
  //  O cabeçalho primeiro: sem versão, ou sem hora legal em quartos de 15
  //  min, não há folha que se leia, e não vale a pena descer.
  bool cabecalhoBom = (erseLerVersao(texto, tamanho) != 0);
  if (cabecalhoBom) {
    JsonDocument filtro;
    filtro["hora"]          = true;
    filtro["resolucao_min"] = true;

    JsonDocument documento;
    cabecalhoBom = !deserializeJson(documento, texto, tamanho, DeserializationOption::Filter(filtro)) &&
                   erseCabecalhoValido(documento.as<JsonVariantConst>());
  }
  if (!cabecalhoBom) {
    registarLog(LOG_FALHA, LOG_TABELA_ERSE_CABECALHO_INVALIDO, (int32_t)origem);
    return TABELA_CABECALHO_INVALIDO;
  }

  ValidacaoDaTabela primeira = TABELA_VALIDA;

  const ListaDeOpcoes* regioes = erseListaDoDado(NUMERO_DA_REGIAO);
  if (regioes == nullptr) {
    registarLog(LOG_FALHA, LOG_TABELA_ERSE_RAMO_EM_FALTA, 0);
    return TABELA_RAMO_EM_FALTA;
  }

  for (uint8_t r = 0; r < regioes->numero; r++) {
    const Regiao regiao        = (Regiao)regioes->opcoes[r].valor;
    const char*  chaveDaRegiao = regioes->opcoes[r].texto;

    for (uint8_t c = 0; c < ERSE_NUMERO_DE_CICLOS; c++) {
      const CicloHorario ciclo        = ERSE_CICLOS[c];
      const char*        chaveDoCiclo = erseTextoDaOpcao(NUMERO_DO_CICLO_HORARIO, ciclo);
      const bool         semanal      = (ciclo == CICLO_SEMANAL);
      if (chaveDoCiclo == nullptr) {
        erseDiscrepanciaDoRamo(TABELA_RAMO_EM_FALTA,
                               erseRamoComOpcaoDoLog(regiao, ciclo, OPCAO_TRI_HORARIA), primeira);
        continue;
      }

      JsonDocument filtro;
      filtro["epocas"]                    = true;
      filtro[chaveDaRegiao][chaveDoCiclo] = true;

      JsonDocument documento;
      if (deserializeJson(documento, texto, tamanho, DeserializationOption::Filter(filtro))) {
        registarLog(LOG_FALHA, LOG_TABELA_ERSE_CABECALHO_INVALIDO, (int32_t)origem);
        erseAnotar(primeira, TABELA_CABECALHO_INVALIDO);
        continue;
      }
      JsonVariantConst raiz    = documento.as<JsonVariantConst>();
      JsonVariantConst doCiclo = raiz[chaveDaRegiao][chaveDoCiclo];
      JsonVariantConst epocas  = raiz["epocas"];

      memset(erseNovas, 0, sizeof(erseNovas));

      bool     triPorMeses = false, biPorMeses = false;
      uint16_t meses       = 0;

      const ValidacaoDaTabela doTri =
          erseLerOpcao(doCiclo[ERSE_CHAVE_DO_TRI], epocas, semanal, ERSE_LETRAS_DO_TRI,
                       erseNovas[ERSE_NOVAS_DO_TRI], triPorMeses, meses);
      const ValidacaoDaTabela doBi =
          erseLerOpcao(doCiclo[ERSE_CHAVE_DO_BI], epocas, semanal, ERSE_LETRAS_DO_BI,
                       erseNovas[ERSE_NOVAS_DO_BI], biPorMeses, meses);

      if (doTri != TABELA_VALIDA) {
        erseDiscrepanciaDoRamo(doTri, erseRamoComOpcaoDoLog(regiao, ciclo, OPCAO_TRI_HORARIA),
                               primeira);
      }
      if (doBi != TABELA_VALIDA) {
        erseDiscrepanciaDoRamo(doBi, erseRamoComOpcaoDoLog(regiao, ciclo, OPCAO_BI_HORARIA),
                               primeira);
      }
      if (doTri == TABELA_VALIDA && doBi == TABELA_VALIDA &&
          !erseBiBateComTri(erseNovas[ERSE_NOVAS_DO_TRI], erseNovas[ERSE_NOVAS_DO_BI], semanal,
                            triPorMeses, biPorMeses, erseRamoDoLog(regiao, ciclo))) {
        erseAnotar(primeira, TABELA_BI_DIVERGE_DO_TRI);
      }
    }
  }

  if (primeira == TABELA_VALIDA) {
    registarLog(LOG_NOTA, LOG_TABELA_ERSE_VALIDADA, (int32_t)origem);
  }
  return primeira;
}

// ---------------------------------------------------------------------------
//  A escolha da tabela — uma vez, no arranque
// ---------------------------------------------------------------------------

static int32_t erseDataDaVersao(uint64_t versao) {
  return (int32_t)(versao / (uint64_t)ERSE_DIVISOR_DA_DATA_DA_VERSAO);
}

//  A tabela da flash, se houver uma que sirva. Verdadeiro se fica em uso:
//  então o texto, o tamanho, a versão e a validação são os dela, e o texto
//  fica na PSRAM para sempre.
static bool erseTabelaDaFlash(uint64_t versaoDoCodigo, const char*& texto, size_t& tamanho,
                              uint64_t& versao, ValidacaoDaTabela& validacao) {
  const MontagemDaFlash montagem = armazenamentoEsperarMontagem();
  if (montagem != MONTAGEM_FEITA && montagem != MONTAGEM_FEITA_DEPOIS_DE_FORMATAR) {
    registarLog(LOG_AVISO, LOG_TABELA_ERSE_SEM_FLASH, (int32_t)montagem);
    return false;
  }

  //  Sem ficheiro é o caso normal, e não se diz nada.
  const int32_t noFicheiro = armazenamentoTamanhoDoFicheiro(FICHEIRO_DA_TABELA_ERSE);
  if (noFicheiro < 0) return false;

  ValidacaoDaTabela resultado = TABELA_VALIDA;
  char*             lido      = nullptr;
  size_t            lidos     = 0;

  if (noFicheiro > ERSE_TETO_DA_TABELA_NA_FLASH) {
    resultado = TABELA_GRANDE_DEMAIS;
  } else if (noFicheiro == 0 || (lido = (char*)ps_malloc((size_t)noFicheiro)) == nullptr ||
             !armazenamentoLerFicheiro(FICHEIRO_DA_TABELA_ERSE, (uint8_t*)lido,
                                       (size_t)noFicheiro, lidos) ||
             lidos != (size_t)noFicheiro) {
    resultado = TABELA_ILEGIVEL;
  } else {
    resultado = erseValidarTabela(lido, lidos, TABELA_DA_FLASH);
  }

  if (resultado != TABELA_VALIDA) {
    registarLog(LOG_AVISO, LOG_TABELA_ERSE_DA_FLASH_RECUSADA, (int32_t)resultado);
    free(lido);
    return false;
  }

  const uint64_t daFlash = erseLerVersao(lido, lidos);
  if (daFlash <= versaoDoCodigo) {
    registarLog(LOG_NOTA, LOG_TABELA_ERSE_DA_FLASH_IGNORADA, erseDataDaVersao(daFlash));
    free(lido);
    return false;
  }

  registarLog(LOG_NOTA, LOG_TABELA_ERSE_DA_FLASH_EM_USO, erseDataDaVersao(daFlash));
  texto     = lido;
  tamanho   = lidos;
  versao    = daFlash;
  validacao = TABELA_VALIDA;
  return true;
}

//  Decide a tabela em uso, valida-a, e deixa no estado de trabalho a origem,
//  a versão e a validação.
static void erseEscolherTabela() {
  const char* texto   = TABELA_ERSE_DO_CODIGO;
  size_t      tamanho = sizeof(TABELA_ERSE_DO_CODIGO) - 1;
  uint64_t    versao  = erseLerVersao(texto, tamanho);

  ValidacaoDaTabela validacao = TABELA_VALIDA;
  OrigemDaTabela    origem    = TABELA_DO_CODIGO;

  if (erseTabelaDaFlash(versao, texto, tamanho, versao, validacao)) {
    origem = TABELA_DA_FLASH;
  } else {
    validacao = erseValidarTabela(texto, tamanho, TABELA_DO_CODIGO);
  }

  EstadoErse& d = erseTrabalho;
  d.origemDaTabela.definir(origem);
  if (versao != 0) d.versaoDaTabela.definir(versao);
  else             d.versaoDaTabela.semValor();
  d.validacaoDaTabela.definir(validacao);

  if (!erseTrancar()) return;
  erseTextoEmUso   = texto;
  erseTamanhoEmUso = tamanho;
  erseDestrancar();
}

// ---------------------------------------------------------------------------
//  A extração do ramo da região
// ---------------------------------------------------------------------------
//  Extrai as folhas do tri dos dois ciclos da região, e troca tudo de uma vez
//  debaixo da tranca. Corre só na tarefa, depois da escolha da tabela.
static void erseExtrairRamo(bool temRegiao, Regiao regiao) {
  SituacaoDaErse situacao = ERSE_PRONTA;
  bool           porMeses[ERSE_NUMERO_DE_CICLOS] = {false, false};
  uint16_t       mesesDeVerao = 0;
  memset(erseNovas, 0, sizeof(erseNovas));

  const char* chaveDaRegiao = temRegiao ? erseTextoDaOpcao(NUMERO_DA_REGIAO, regiao) : nullptr;

  if (!temRegiao) {
    situacao = ERSE_SEM_REGIAO;
  } else if (chaveDaRegiao == nullptr) {
    situacao = ERSE_REGIAO_SEM_RAMO;
  } else if (!erseTrabalho.versaoDaTabela.valorJaExisteFuncao()) {
    situacao = ERSE_TABELA_INVALIDA;
  } else {
    //  Só o tri dos dois ciclos da região e as regras gerais entram no
    //  documento.
    JsonDocument filtro;
    filtro["hora"]          = true;
    filtro["resolucao_min"] = true;
    filtro["epocas"]        = true;
    for (uint8_t c = 0; c < ERSE_NUMERO_DE_CICLOS; c++) {
      const char* chaveDoCiclo = erseTextoDaOpcao(NUMERO_DO_CICLO_HORARIO, ERSE_CICLOS[c]);
      if (chaveDoCiclo != nullptr) filtro[chaveDaRegiao][chaveDoCiclo][ERSE_CHAVE_DO_TRI] = true;
    }

    JsonDocument documento;
    if (deserializeJson(documento, erseTextoEmUso, erseTamanhoEmUso,
                        DeserializationOption::Filter(filtro)) ||
        !erseCabecalhoValido(documento.as<JsonVariantConst>())) {
      situacao = ERSE_TABELA_INVALIDA;
    } else {
      JsonVariantConst raiz   = documento.as<JsonVariantConst>();
      JsonVariantConst epocas = raiz["epocas"];

      for (uint8_t c = 0; c < ERSE_NUMERO_DE_CICLOS && situacao == ERSE_PRONTA; c++) {
        const CicloHorario ciclo        = ERSE_CICLOS[c];
        const char*        chaveDoCiclo = erseTextoDaOpcao(NUMERO_DO_CICLO_HORARIO, ciclo);
        const ValidacaoDaTabela lida =
            (chaveDoCiclo == nullptr)
                ? TABELA_RAMO_EM_FALTA
                : erseLerOpcao(raiz[chaveDaRegiao][chaveDoCiclo][ERSE_CHAVE_DO_TRI], epocas,
                               ciclo == CICLO_SEMANAL, ERSE_LETRAS_DO_TRI, erseNovas[ciclo],
                               porMeses[ciclo], mesesDeVerao);
        if (lida == TABELA_RAMO_EM_FALTA)     situacao = ERSE_REGIAO_SEM_RAMO;
        else if (lida != TABELA_VALIDA)       situacao = ERSE_TABELA_INVALIDA;
      }
    }
  }

  if (!erseTrancar()) return;
  erseSituacaoDoRamo = situacao;
  for (uint8_t c = 0; c < ERSE_NUMERO_DE_CICLOS; c++) erseTriPorMeses[c] = porMeses[c];
  erseMesesDeVerao = mesesDeVerao;
  memcpy(erseFolhas, erseNovas, sizeof(erseFolhas));
  erseDestrancar();
}

// ---------------------------------------------------------------------------
//  A classificação — para qualquer tarefa
// ---------------------------------------------------------------------------

//  O período do tri de uma hora legal, nas folhas de um ciclo. Lê a máscara
//  dos meses, portanto só se chama com a tranca na mão. Falso quando a hora
//  legal é impossível.
static bool ersePeriodoDoQuarto(const FolhasDeUmCiclo& folhas, bool semanal, bool porMeses,
                                const HoraLegal& hora, PeriodoHorario& periodo) {
  const bool         verao = porMeses ? ((erseMesesDeVerao >> hora.mes) & 1u) != 0 : hora.eVerao;
  const HorarioLegal epoca = verao ? HORARIO_DE_VERAO : HORARIO_DE_INVERNO;

  uint8_t dia = ERSE_DIA_UTIL;
  if (semanal) {
    if (hora.diaDaSemana == (uint8_t)DIA_SABADO)       dia = ERSE_DIA_SABADO;
    else if (hora.diaDaSemana == (uint8_t)DIA_DOMINGO) dia = ERSE_DIA_DOMINGO;
  }

  const uint8_t quarto = (uint8_t)(hora.hora * 4 + hora.minuto / 15);
  if (quarto >= ERSE_QUARTOS_POR_DIA) return false;

  switch (folhas[epoca][dia][quarto]) {
    case 'V': periodo = PERIODO_VAZIO; return true;
    case 'C': periodo = PERIODO_CHEIA; return true;
    case 'P': periodo = PERIODO_PONTA; return true;
    default:  return false;
  }
}

//  O que se aplica ao cliente, a partir do período do tri no ciclo do
//  contador. O bi deriva-se do tri: os vazios são os mesmos — conferido no
//  arranque —, e tudo o resto é fora de vazio.
static PeriodoHorario ersePeriodoDaOpcao(OpcaoTarifaria opcao, PeriodoHorario doTri) {
  switch (opcao) {
    case OPCAO_TRI_HORARIA: return doTri;
    case OPCAO_BI_HORARIA:  return (doTri == PERIODO_VAZIO) ? PERIODO_VAZIO : PERIODO_FORA_DE_VAZIO;
    default:                return PERIODO_SIMPLES;
  }
}

//  A classificação, com ou sem hora: sem hora diz-se o que falta na ordem da
//  SituacaoDaErse, e a hora é a última. A hora legal vem já feita, de FORA da
//  tranca; dentro dela só se leem dois caracteres.
static bool erseClassificarPelaHora(bool temUtc, int64_t utc, bool temHoraLegal, const HoraLegal& hora,
                                    ClassificacaoDoPeriodo& r) {
  r                     = ClassificacaoDoPeriodo{};
  r.situacao            = ERSE_SEM_REGIAO;
  r.inicioDoQuartoEmUtc = temUtc ? erseInicioDoQuarto(utc) : 0;

  if (!erseTrancar()) return false;

  const bool cicloConhecido = erseTemCiclo && (erseCiclo == CICLO_DIARIO || erseCiclo == CICLO_SEMANAL);

  if (erseSituacaoDoRamo == ERSE_SEM_REGIAO) {
    r.situacao = ERSE_SEM_REGIAO;
  } else if (!erseTemCiclo) {
    r.situacao = ERSE_MUNDO_POR_APURAR;
  } else if (!cicloConhecido) {
    r.situacao = ERSE_CALENDARIO_DESCONHECIDO;
  } else if (erseSituacaoDoRamo != ERSE_PRONTA) {
    r.situacao = erseSituacaoDoRamo;
  } else if (!temUtc) {
    r.situacao = ERSE_SEM_HORA;
  } else if (!temHoraLegal) {
    //  A relogio deixou de ter região depois de a extração a ter visto. Não
    //  acontece, mas diz-se o que falta em vez de classificar mal.
    r.situacao = ERSE_SEM_REGIAO;
  } else {
    PeriodoHorario diario = PERIODO_VAZIO, semanal = PERIODO_VAZIO;
    if (ersePeriodoDoQuarto(erseFolhas[CICLO_DIARIO], false, erseTriPorMeses[CICLO_DIARIO], hora,
                            diario) &&
        ersePeriodoDoQuarto(erseFolhas[CICLO_SEMANAL], true, erseTriPorMeses[CICLO_SEMANAL], hora,
                            semanal)) {
      const PeriodoHorario emVigor = (erseCiclo == CICLO_SEMANAL) ? semanal : diario;
      r.periodoNoCicloDiario    = diario;
      r.periodoNoCicloSemanal   = semanal;
      r.periodoNoCicloEmVigor   = emVigor;
      r.temOpcaoTarifaria       = erseTemOpcao;
      r.periodoNaOpcaoTarifaria = erseTemOpcao ? ersePeriodoDaOpcao(erseOpcao, emVigor) : PERIODO_SIMPLES;
      r.situacao                = ERSE_PRONTA;
    } else {
      //  As folhas foram validadas: uma letra fora daqui só sai de uma hora
      //  legal impossível, ou de uma tabela estragada.
      r.situacao = ERSE_TABELA_INVALIDA;
    }
  }

  erseDestrancar();
  return r.situacao == ERSE_PRONTA;
}

//  A hora legal pede-se à relogio aqui, fora da tranca.
static bool erseClassificar(bool temUtc, int64_t utc, ClassificacaoDoPeriodo& r) {
  HoraLegal  hora         = {};
  const bool temHoraLegal = temUtc && relogioParaHoraLegal(utc, hora);
  return erseClassificarPelaHora(temUtc, utc, temHoraLegal, hora, r);
}

bool erseClassificarPeriodo(int64_t utc, ClassificacaoDoPeriodo& destino) {
  return erseClassificar(true, utc, destino);
}

bool erseClassificarPeriodoDaHoraLegal(int64_t utc, const HoraLegal& horaLegal, ClassificacaoDoPeriodo& destino) {
  return erseClassificarPelaHora(true, utc, true, horaLegal, destino);
}

void erseTabelaEmUso(const char*& texto, size_t& tamanho) {
  texto   = TABELA_ERSE_DO_CODIGO;
  tamanho = sizeof(TABELA_ERSE_DO_CODIGO) - 1;
  if (!erseTrancar()) return;
  texto   = erseTextoEmUso;
  tamanho = erseTamanhoEmUso;
  erseDestrancar();
}

void erseTabelaDoCodigo(const char*& texto, size_t& tamanho) {
  texto   = TABELA_ERSE_DO_CODIGO;
  tamanho = sizeof(TABELA_ERSE_DO_CODIGO) - 1;
}

// ---------------------------------------------------------------------------
//  O que se lê das outras tarefas
// ---------------------------------------------------------------------------

struct RegiaoPublicada {
  bool   tem;
  Regiao regiao;
};

static void erseCopiarRegiao(const EstadoRelogio& estado, void* contexto) {
  RegiaoPublicada* c = static_cast<RegiaoPublicada*>(contexto);
  c->tem    = estado.regiao.valorJaExisteFuncao();
  c->regiao = estado.regiao.valor;
}

struct CicloPublicado {
  bool         tem;
  CicloHorario ciclo;
};

static void erseCopiarCiclo(const EstadoSondagemMundo& estado, void* contexto) {
  CicloPublicado* c = static_cast<CicloPublicado*>(contexto);
  c->tem   = estado.cicloHorario.valorJaExisteFuncao();
  c->ciclo = estado.cicloHorario.valor;
}

struct PeriodoDoContadorPublicado {
  bool           tem;
  PeriodoHorario periodo;
  int64_t        nascimento;
};

static void erseCopiarPeriodoDoContador(const EstadoCodecMundo& estado, void* contexto) {
  PeriodoDoContadorPublicado* c = static_cast<PeriodoDoContadorPublicado*>(contexto);
  c->tem        = estado.periodoDoContador.valorJaExisteFuncao();
  c->periodo    = estado.periodoDoContador.valor;
  c->nascimento = estado.periodoDoContador.nascimento;
}

// ---------------------------------------------------------------------------
//  A comparação com o contador
// ---------------------------------------------------------------------------
//  Uma leitura compara-se uma vez; uma que caia perto de uma fronteira não se
//  compara, e espera-se pela seguinte.
static void erseCompararComContador() {
  PeriodoDoContadorPublicado leitura = {};
  codecMundoConsultar(erseCopiarPeriodoDoContador, &leitura);
  if (!leitura.tem) return;
  if (erseJaComparou && leitura.nascimento == erseLeituraComparadaEm) return;

  int64_t utc = 0;
  if (!relogioUtcDe(leitura.nascimento, utc)) return;

  const int64_t noQuarto = erseRestoPorDefeito(utc, ERSE_SEGUNDOS_POR_QUARTO);
  if (noQuarto < ERSE_MARGEM_DA_COMPARACAO_S ||
      noQuarto > ERSE_SEGUNDOS_POR_QUARTO - ERSE_MARGEM_DA_COMPARACAO_S) {
    return;
  }

  ClassificacaoDoPeriodo classificacao;
  if (!erseClassificarPeriodo(utc, classificacao)) return;

  const PeriodoHorario daErse = classificacao.periodoNoCicloEmVigor;
  const bool    diverge = (leitura.periodo != daErse);
  const int32_t paraLog = (int32_t)daErse * ERSE_FATOR_DO_PERIODO_DA_ERSE + (int32_t)leitura.periodo;

  EstadoErse& d          = erseTrabalho;
  const bool  divergia   = d.contadorDivergeDaErse.valorJaExisteFuncao() && d.contadorDivergeDaErse.valor;
  if (diverge && !divergia) {
    registarLog(LOG_AVISO, LOG_CONTADOR_DIVERGE_DA_ERSE, paraLog);
  } else if (!diverge && divergia) {
    registarLog(LOG_NOTA, LOG_CONTADOR_VOLTA_A_BATER, paraLog);
  }

  erseJaComparou         = true;
  erseLeituraComparadaEm = leitura.nascimento;
  d.ultimaLeituraComparadaEmMs.definir(leitura.nascimento);
  d.periodoDoContador.definir(leitura.periodo);
  d.periodoDaErse.definir(daErse);
  d.contadorDivergeDaErse.definir(diverge);
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

//  Esperas de arranque não são avisos: é normal o mundo e a hora chegarem
//  depois desta tarefa. Perder uma situação pronta que já se tinha é aviso, e
//  um defeito da tabela ou do calendário é falha — não se resolve sozinho.
static NivelDeLog erseNivelDaMudanca(bool tinhaAnterior, SituacaoDaErse anterior,
                                     SituacaoDaErse nova) {
  if (nova == ERSE_PRONTA) return LOG_NOTA;
  if (nova == ERSE_TABELA_INVALIDA || nova == ERSE_REGIAO_SEM_RAMO ||
      nova == ERSE_CALENDARIO_DESCONHECIDO) {
    return LOG_FALHA;
  }
  return (tinhaAnterior && anterior == ERSE_PRONTA) ? LOG_AVISO : LOG_DETALHE;
}

//  Uma passagem: acompanha a região e o ciclo, classifica o agora, compara
//  com o contador e publica. Devolve a espera até à seguinte.
static int64_t ersePassagem() {
  EstadoErse& d = erseTrabalho;

  RegiaoPublicada regiao = {};
  relogioConsultar(erseCopiarRegiao, &regiao);
  if (!erseJaExtraiu || regiao.tem != erseRegiaoExtraidaTem ||
      (regiao.tem && regiao.regiao != erseRegiaoExtraida)) {
    erseExtrairRamo(regiao.tem, regiao.regiao);
    erseJaExtraiu         = true;
    erseRegiaoExtraidaTem = regiao.tem;
    erseRegiaoExtraida    = regiao.regiao;
  }

  CicloPublicado ciclo = {};
  sondagemMundoConsultar(erseCopiarCiclo, &ciclo);
  OpcaoTarifaria opcao    = OPCAO_SIMPLES;
  const bool     temOpcao = dinheiroOpcaoDoAtualDoConsumo(opcao);
  if (erseTrancar()) {
    erseTemCiclo = ciclo.tem;
    erseCiclo    = ciclo.tem ? ciclo.ciclo : CICLO_DESCONHECIDO;
    erseTemOpcao = temOpcao;
    erseOpcao    = opcao;
    erseDestrancar();
  }
  if (temOpcao) d.opcaoTarifaria.definir(opcao);
  else          d.opcaoTarifaria.semValor();

  int64_t                utc    = 0;
  const bool             temUtc = relogioAgora(utc);
  ClassificacaoDoPeriodo agora;
  const bool             pronta = erseClassificar(temUtc, utc, agora);

  erseCompararComContador();

  const SituacaoDaErse anterior      = d.situacao.valor;
  const bool           tinhaAnterior = d.situacao.valorJaExisteFuncao();

  d.situacao.definir(agora.situacao);
  if (pronta) {
    d.periodoNoCicloDiario.definir(agora.periodoNoCicloDiario);
    d.periodoNoCicloSemanal.definir(agora.periodoNoCicloSemanal);
    d.periodoNoCicloEmVigor.definir(agora.periodoNoCicloEmVigor);
    if (agora.temOpcaoTarifaria) d.periodoNaOpcaoTarifaria.definir(agora.periodoNaOpcaoTarifaria);
    else                         d.periodoNaOpcaoTarifaria.semValor();
    d.inicioDoQuartoEmUtc.definir(agora.inicioDoQuartoEmUtc);
  } else {
    d.periodoNoCicloDiario.semValor();
    d.periodoNoCicloSemanal.semValor();
    d.periodoNoCicloEmVigor.semValor();
    d.periodoNaOpcaoTarifaria.semValor();
    d.inicioDoQuartoEmUtc.semValor();
  }

  int64_t esperaMs = ERSE_ESPERA_POR_APURAR_MS;
  if (pronta) {
    const int64_t faltam = ERSE_SEGUNDOS_POR_QUARTO - erseRestoPorDefeito(utc, ERSE_SEGUNDOS_POR_QUARTO);
    esperaMs = faltam * 1000LL;
    if (esperaMs > ERSE_TETO_DA_ESPERA_MS) esperaMs = ERSE_TETO_DA_ESPERA_MS;
  }

  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DA_ERSE);
  d.cadenciaMs.definir(esperaMs);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());

  estadoDaTarefa.publicar(d);

  //  Só a transição vai ao registo, e a primeira passagem conta como uma.
  if (!tinhaAnterior || agora.situacao != anterior) {
    registarLog(erseNivelDaMudanca(tinhaAnterior, anterior, agora.situacao),
                LOG_SITUACAO_DA_ERSE_MUDOU, (int32_t)agora.situacao);
  }
  return esperaMs;
}

static void erseTarefa(void* /*parametro*/) {
  //  A tabela em uso, decidida e validada antes de haver região ou mundo.
  erseEscolherTabela();

  for (;;) {
    //  O dinheiro acorda-a quando o tarifário atual muda, para a opção não
    //  esperar pelo quarto de hora seguinte.
    const int64_t esperaMs = ersePassagem();
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(esperaMs));
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor e as tabelas em flash, sem estados nem trancas,
//  porque correm na tarefa de quem pede a lista.

//  ERSE × 1000 + contador: "3001" é a ERSE a dizer cheia e o contador vazio.
static void erseTraduzirComparacao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "ERSE %s, contador %s",
           erseRotuloDaOpcao(&LISTA_DE_PeriodoHorario, valor / ERSE_FATOR_DO_PERIODO_DA_ERSE),
           erseRotuloDaOpcao(&LISTA_DE_PeriodoHorario, valor % ERSE_FATOR_DO_PERIODO_DA_ERSE));
}

static void erseTraduzirSituacao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", erseRotuloDaOpcao(&LISTA_DE_SituacaoDaErse, valor));
}

static void erseTraduzirOrigem(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", erseRotuloDaOpcao(&LISTA_DE_OrigemDaTabela, valor));
}

//  região × 10 + ciclo, pelos rótulos das donas.
static void erseEscreverRamo(int32_t ramo, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s, %s",
           erseRotuloDaOpcao(erseListaDoDado(NUMERO_DA_REGIAO), ramo / 10),
           erseRotuloDaOpcao(erseListaDoDado(NUMERO_DO_CICLO_HORARIO), ramo % 10));
}

//  região × 100 + ciclo × 10 + opção.
static void erseTraduzirRamoComOpcao(int32_t valor, char* destino, size_t tamanho) {
  char ramo[64];
  erseEscreverRamo(valor / 10, ramo, sizeof(ramo));
  snprintf(destino, tamanho, "%s, %s", ramo,
           erseRotuloDaOpcao(&LISTA_DE_OpcaoTarifaria, valor % 10));
}

//  (região × 10 + ciclo) × 1000 + quarto. O quarto diz-se em hora legal, do
//  início ao fim, como se lê numa folha da ERSE.
static void erseTraduzirBiDiverge(int32_t valor, char* destino, size_t tamanho) {
  char ramo[64];
  erseEscreverRamo(valor / ERSE_FATOR_DO_RAMO, ramo, sizeof(ramo));

  const int32_t quarto = valor % ERSE_FATOR_DO_RAMO;
  if (quarto == ERSE_QUARTO_DAS_EPOCAS) {
    snprintf(destino, tamanho, "%s, épocas com regras diferentes", ramo);
    return;
  }
  const int32_t inicio = quarto * 15;
  const int32_t fim    = inicio + 15;
  snprintf(destino, tamanho, "%s, quarto %02ld:%02ld–%02ld:%02ld", ramo, (long)(inicio / 60),
           (long)(inicio % 60), (long)(fim / 60), (long)(fim % 60));
}

//  AAAAMMDD.
static void erseTraduzirDataDaVersao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "versão de %04ld-%02ld-%02ld", (long)(valor / 10000),
           (long)((valor / 100) % 100), (long)(valor % 100));
}

static void erseTraduzirValidacao(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", erseRotuloDaOpcao(&LISTA_DE_ValidacaoDaTabela, valor));
}

static void erseTraduzirMontagem(int32_t, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "a flash não montou");
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
//  A rota
// ---------------------------------------------------------------------------
//  A tabela em JSON, tal como está, para ver: a que está em uso (a da flash,
//  se for válida e mais recente, ou a do código), ou a do código com
//  origem=codigo. Para a guardar, é o /api/descarregar.
//
//  Só GET: a tabela nova por POST está pendente (erse, 10).
static const ArgumentoDaRota ERSE_ARGUMENTOS_DA_ROTA[] = {
    {"origem", "uso|codigo", "a tabela em uso (por omissão) ou a do código"}};

static void erseRota(const PedidoDaRota& pedido, RespostaDaRota& resposta) {
  const char* origem = pedido.parametro("origem");
  const bool  doCodigo = (origem != nullptr && strcmp(origem, "codigo") == 0);
  if (origem != nullptr && !doCodigo && strcmp(origem, "uso") != 0) {
    resposta.erroDoArgumento("origem", origem, "uso|codigo");
    return;
  }

  const char* texto   = nullptr;
  size_t      tamanho = 0;
  if (doCodigo) erseTabelaDoCodigo(texto, tamanho);
  else          erseTabelaEmUso(texto, tamanho);
  if (texto == nullptr) {
    resposta.erro(503, "sem tabela");
    return;
  }
  resposta.comecar(200, "application/json; charset=utf-8", (int64_t)tamanho, nullptr);
  resposta.escrever(texto, tamanho);
}

void erseIniciar() {
  estadoDaTarefa.iniciar();
  erseTranca = xSemaphoreCreateMutex();
  REGISTO_DA_TAREFA.aplicarIniciais(&erseTrabalho);

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_ERSE);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_CONTADOR_DIVERGE_DA_ERSE,       erseTraduzirComparacao);
  LOGS_REGISTAR_TRADUTOR(LOG_CONTADOR_VOLTA_A_BATER,         erseTraduzirComparacao);
  LOGS_REGISTAR_TRADUTOR(LOG_SITUACAO_DA_ERSE_MUDOU,         erseTraduzirSituacao);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_VALIDADA,           erseTraduzirOrigem);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_CABECALHO_INVALIDO, erseTraduzirOrigem);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_RAMO_EM_FALTA,      erseTraduzirRamoComOpcao);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_FOLHA_INVALIDA,     erseTraduzirRamoComOpcao);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_BI_DIVERGE_DO_TRI,  erseTraduzirBiDiverge);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_DA_FLASH_EM_USO,    erseTraduzirDataDaVersao);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_DA_FLASH_IGNORADA,  erseTraduzirDataDaVersao);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_DA_FLASH_RECUSADA,  erseTraduzirValidacao);
  LOGS_REGISTAR_TRADUTOR(LOG_TABELA_ERSE_SEM_FLASH,          erseTraduzirMontagem);

  rotasRegistar(ROTA_ERSE, METODO_DA_ROTA_GET, ORIGEM_LOCAL, false, erseRota, "a tabela da ERSE, em JSON",
                ERSE_ARGUMENTOS_DA_ROTA);

  if (xTaskCreatePinnedToCore(erseTarefa, "erse", PILHA_DA_ERSE, nullptr, PRIORIDADE_DA_ERSE,
                              &erseHandle, NUCLEO_DA_ERSE) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_ERSE);
  }
}
