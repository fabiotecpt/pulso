// ============================================================================
//  agregacao_energia.cpp — Os totalizadores transformados em energia no tempo
//
//  PAPEL
//    Dá a cada série (o total e, no trifásico, as três fases) um motor de
//    energia (motor_de_energia.h): entrega-lhe as leituras do codec_mundo, a
//    hora legal da relogio e os períodos da erse, e recebe dele a energia,
//    quarto a quarto, nas três contas. Com ela enche os baldes de hoje e da
//    fatura em curso, nos dois ciclos, e publica-os como grandezas, com a
//    média diária e a estimativa da fatura, tiradas do dia típico do motor
//    (as últimas 168 h do anel), que se refaz a cada quarto que fecha.
//
//  OS FICHEIROS SÃO DO ARMAZENAMENTO: entrega os registos de 5 min e pede os
//  do arranque pelo armazenamento.h. Espera que a montagem da flash esteja
//  decidida, e sem flash a reconstrução diz "sem ficheiros" e o regime começa
//  vazio.
//
//  O ANEL tem tranca própria: a tarefa trá-la durante cada passagem, e quem
//  copia o anel (o comando anel da consola) espera por ela.
//
//  CADÊNCIA
//    500 ms em regime, mais depressa do que a Base lê, para não deixar escapar
//    nenhuma leitura; 1 s à espera.
// ============================================================================

#include "agregacao_energia.h"
#include "registo.h"
#include "logs.h"
#include "valores.h"
#include "configuracao.h"
#include "armazenamento.h"
#include "consola.h"
#include "codec_mundo.h"
#include "sondagem_mundo.h"
#include "relogio.h"
#include "erse.h"

#include <esp_heap_caps.h>

#define LISTA_DADOS      "agregacao_energia_dados.h"
#define ESTADO           EstadoAgregacaoEnergia
#define NOME_DA_TAREFA   "agregacao_energia"
#define BLOCO_DA_TAREFA  BLOCO_DA_AGREGACAO_ENERGIA
#define BLOCOS_DA_TAREFA BLOCOS_DA_AGREGACAO_ENERGIA
#define ESTADO_NA_PSRAM  true
#include "gerar_tabela.h"

static TaskHandle_t agregacaoEnergiaHandle = nullptr;

// ---------------------------------------------------------------------------
//  Medidas
// ---------------------------------------------------------------------------

static const int64_t AE_CADENCIA_EM_REGIME_MS = 500LL;
static const int64_t AE_CADENCIA_A_ESPERA_MS  = 1000LL;

//  Uma leitura mais velha do que isto não entra em nada, e não serve de
//  leitura viva: os limites a que pertencia já fecharam pelo relógio.
static const int64_t AE_IDADE_MAXIMA_DA_LEITURA_S = 2LL * MOTOR_INTERVALO_S;

//  A reconstrução lê aos blocos de 128 registos.
static const uint16_t AE_REGISTOS_POR_BLOCO = 128;

//  O comando anel mostra, no máximo, um dia de quartos de cada vez.
static const uint16_t AE_MAXIMO_DE_CASAS_NO_COMANDO = 96;

//  Quanto o comando anel espera pela tranca.
static const int64_t AE_ESPERA_PELA_TRANCA_DO_ANEL_MS = 2000LL;

// ---------------------------------------------------------------------------
//  O estado de trabalho e as séries
// ---------------------------------------------------------------------------

static EstadoAgregacaoEnergia& aeTrabalho = reservarNaPsram<EstadoAgregacaoEnergia>();

static MotorDeEnergia    aeMotores[NUMERO_DE_SERIES_DA_ENERGIA];
static CasaDoAnel*       aeAneis[NUMERO_DE_SERIES_DA_ENERGIA];
static DiaTipico*        aeDiasTipicos[NUMERO_DE_SERIES_DA_ENERGIA];
static SemaphoreHandle_t aeTrancaDoAnel = nullptr;

//  Do mundo, fixados ao entrar em regime: o mundo não muda em execução.
static uint8_t aeSeries          = 1;      // 1 no monofásico, 4 no trifásico
static bool    aeComExportacao   = false;
static bool    aeCicloSemanal    = false;

//  O instante da última leitura vista de cada totalizador de cada série.
static int64_t aeUltimoInstante[NUMERO_DE_SERIES_DA_ENERGIA][2];

static uint32_t aeDescontinuidadesNasFases = 0;
static uint32_t aeRegistosEntregues        = 0;
static uint32_t aeRegistosRecusados        = 0;
static int64_t  aeUltimoRegistoUtc         = 0;

// ---------------------------------------------------------------------------
//  Os baldes
// ---------------------------------------------------------------------------
//  Um âmbito de uma série, em hora LEGAL: as três contas nos dois ciclos, por
//  período (o índice é o número da PeriodoHorario menos um), e o que entrou
//  sem período. O início é a meia-noite legal em que o âmbito começa: é contra
//  ele que se mede a energia conhecida.
static const uint8_t AE_CICLO_DIARIO  = MOTOR_CICLO_DIARIO;
static const uint8_t AE_CICLO_SEMANAL = MOTOR_CICLO_SEMANAL;

struct BaldeDeEnergia {
  int64_t inicioUtc;          // 0 = nenhum
  int64_t atualizadoEmMs;     // a última energia que entrou; 0 = nenhuma
  int64_t porCiclo[2][NUMERO_DE_CONTAS_DA_ENERGIA][PERIODOS_POR_CICLO];
  int64_t porClassificar[NUMERO_DE_CONTAS_DA_ENERGIA];
  int64_t segundosConhecidos;
  int64_t energiaPeriodoIncerto;
};

static BaldeDeEnergia aeHoje[NUMERO_DE_SERIES_DA_ENERGIA];
static BaldeDeEnergia aeFatura[NUMERO_DE_SERIES_DA_ENERGIA];
static int32_t        aeDataDeHoje     = 0;   // AAAAMMDD legal; 0 = sem hora legal
static int32_t        aeInicioDaFatura = 0;   // AAAAMMDD legal do dia em que começou

//  O dia típico de cada série: até onde já foi visto, e quando mudou, que é
//  o nascimento da média. As durações são das passagens em regime.
static int64_t  aeDiaTipicoVistoAte[NUMERO_DE_SERIES_DA_ENERGIA];
static int64_t  aeDiaTipicoRefeitoEmMs[NUMERO_DE_SERIES_DA_ENERGIA];
static bool     aeDiaTipicoMedido        = false;
static uint32_t aeDuracaoCalculoDoDiaTipico        = 0;   // µs
static uint32_t aeDuracaoMaximaCalculoDoDiaTipico = 0;   // µs

// ---------------------------------------------------------------------------
//  Os campos das grandezas, pelo índice
// ---------------------------------------------------------------------------
//  Os nomes das grandezas são gerados; aqui chega-se a elas pelo âmbito, pela
//  série, pela conta e pela casa, a partir da tabela: o número diz o lugar, e
//  a posição diz onde está o campo. Preenche-se uma vez, no Iniciar().
typedef Dado<int64_t, true>   CampoDeGrandeza;
typedef Dado<uint16_t, false> CampoDePercentagem;
typedef Dado<int64_t, false>  CampoDeDuracao;

static const uint8_t AE_CASAS_POR_CONTA = NUMEROS_POR_CONTA_DA_ENERGIA;

static CampoDeGrandeza*    aeGrandeza[NUMERO_DE_AMBITOS_DA_ENERGIA][NUMERO_DE_SERIES_DA_ENERGIA]
                                     [NUMERO_DE_CONTAS_DA_ENERGIA][AE_CASAS_POR_CONTA];
static CampoDePercentagem* aeTempoConhecido[NUMERO_DE_AMBITOS_DA_ENERGIA][NUMERO_DE_SERIES_DA_ENERGIA];
static CampoDePercentagem* aePeriodoCerto[NUMERO_DE_AMBITOS_DA_ENERGIA][NUMERO_DE_SERIES_DA_ENERGIA];
static CampoDeDuracao*     aeTempoConhecidoMs[NUMERO_DE_AMBITOS_DA_ENERGIA][NUMERO_DE_SERIES_DA_ENERGIA];

//  Os do perfil, um por série.
static Dado<uint32_t[MOTOR_HORAS_DO_DIA], false>* aePerfilDoConsumo[NUMERO_DE_SERIES_DA_ENERGIA];
static Dado<uint32_t[MOTOR_HORAS_DO_DIA], false>* aePerfilDoExcedente[NUMERO_DE_SERIES_DA_ENERGIA];
static Dado<uint32_t[MOTOR_HORAS_DO_DIA], false>* aePerfilDoCancelado[NUMERO_DE_SERIES_DA_ENERGIA];
static Dado<bool[MOTOR_HORAS_DO_DIA], false>*     aePerfilHorasValidas[NUMERO_DE_SERIES_DA_ENERGIA];
static Dado<int64_t, false>*                      aeUltimaLacunaPeloPerfil[NUMERO_DE_SERIES_DA_ENERGIA];

//  Os do quarto em vigor, por série: as três contas do saldo e os dois brutos.
static const uint8_t AE_BRUTO_IMPORTADO      = NUMERO_DE_CONTAS_DA_ENERGIA;
static const uint8_t AE_BRUTO_EXPORTADO      = NUMERO_DE_CONTAS_DA_ENERGIA + 1;
static const uint8_t AE_CAMPOS_DO_QUARTO     = NUMERO_DE_CONTAS_DA_ENERGIA + 2;
static Dado<int64_t, true>* aeQuartoEmVigor[NUMERO_DE_SERIES_DA_ENERGIA][AE_CAMPOS_DO_QUARTO];

static void aeLigarCampos() {
  memset(aeGrandeza, 0, sizeof(aeGrandeza));
  memset(aeTempoConhecido, 0, sizeof(aeTempoConhecido));
  memset(aePeriodoCerto, 0, sizeof(aePeriodoCerto));
  memset(aeTempoConhecidoMs, 0, sizeof(aeTempoConhecidoMs));

  uint8_t* base = reinterpret_cast<uint8_t*>(&aeTrabalho);
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    const LinhaDado& l = TABELA_DE_DADOS[i];
    if (l.numero < INICIO_DAS_GRANDEZAS_DA_ENERGIA) continue;

    uint16_t      resto  = (uint16_t)(l.numero - INICIO_DAS_GRANDEZAS_DA_ENERGIA);
    const uint8_t ambito = (uint8_t)(resto / NUMEROS_POR_AMBITO_DA_ENERGIA);
    resto               %= NUMEROS_POR_AMBITO_DA_ENERGIA;
    const uint8_t serie  = (uint8_t)(resto / NUMEROS_POR_SERIE_DA_ENERGIA);
    resto               %= NUMEROS_POR_SERIE_DA_ENERGIA;
    if (ambito >= NUMERO_DE_AMBITOS_DA_ENERGIA || serie >= NUMERO_DE_SERIES_DA_ENERGIA) continue;

    void* campo = base + l.posicao;
    if (resto == INDICADOR_TEMPO_CONHECIDO && l.tamanho == sizeof(uint16_t)) {
      aeTempoConhecido[ambito][serie] = static_cast<CampoDePercentagem*>(campo);
    } else if (resto == INDICADOR_PERIODO_CERTO && l.tamanho == sizeof(uint16_t)) {
      aePeriodoCerto[ambito][serie] = static_cast<CampoDePercentagem*>(campo);
    } else if (resto == INDICADOR_TEMPO_CONHECIDO_MS && l.tamanho == sizeof(int64_t)) {
      aeTempoConhecidoMs[ambito][serie] = static_cast<CampoDeDuracao*>(campo);
    } else if (resto < NUMERO_DE_CONTAS_DA_ENERGIA * NUMEROS_POR_CONTA_DA_ENERGIA &&
               l.tamanho == sizeof(int64_t) && l.p.nascimento) {
      aeGrandeza[ambito][serie][resto / NUMEROS_POR_CONTA_DA_ENERGIA][resto % NUMEROS_POR_CONTA_DA_ENERGIA] =
          static_cast<CampoDeGrandeza*>(campo);
    }
  }

  EstadoAgregacaoEnergia& d = aeTrabalho;
  aePerfilDoConsumo[SERIE_TOTAL]    = &d.perfilDoConsumo;
  aePerfilDoConsumo[SERIE_L1]       = &d.perfilDoConsumoL1;
  aePerfilDoConsumo[SERIE_L2]       = &d.perfilDoConsumoL2;
  aePerfilDoConsumo[SERIE_L3]       = &d.perfilDoConsumoL3;
  aePerfilDoExcedente[SERIE_TOTAL]  = &d.perfilDoExcedente;
  aePerfilDoExcedente[SERIE_L1]     = &d.perfilDoExcedenteL1;
  aePerfilDoExcedente[SERIE_L2]     = &d.perfilDoExcedenteL2;
  aePerfilDoExcedente[SERIE_L3]     = &d.perfilDoExcedenteL3;
  aePerfilDoCancelado[SERIE_TOTAL]  = &d.perfilDoCancelado;
  aePerfilDoCancelado[SERIE_L1]     = &d.perfilDoCanceladoL1;
  aePerfilDoCancelado[SERIE_L2]     = &d.perfilDoCanceladoL2;
  aePerfilDoCancelado[SERIE_L3]     = &d.perfilDoCanceladoL3;
  aePerfilHorasValidas[SERIE_TOTAL] = &d.perfilHorasValidas;
  aePerfilHorasValidas[SERIE_L1]    = &d.perfilHorasValidasL1;
  aePerfilHorasValidas[SERIE_L2]    = &d.perfilHorasValidasL2;
  aePerfilHorasValidas[SERIE_L3]    = &d.perfilHorasValidasL3;
  aeUltimaLacunaPeloPerfil[SERIE_TOTAL] = &d.ultimaLacunaPeloPerfilEmUtc;
  aeUltimaLacunaPeloPerfil[SERIE_L1]    = &d.ultimaLacunaPeloPerfilL1EmUtc;
  aeUltimaLacunaPeloPerfil[SERIE_L2]    = &d.ultimaLacunaPeloPerfilL2EmUtc;
  aeUltimaLacunaPeloPerfil[SERIE_L3]    = &d.ultimaLacunaPeloPerfilL3EmUtc;

#define AE_LIGAR_QUARTO(S, SUF)                                                  aeQuartoEmVigor[S][CONTA_CONSUMO]      = &d.quartoEmVigorConsumo##SUF;         aeQuartoEmVigor[S][CONTA_EXCEDENTE]    = &d.quartoEmVigorExcedente##SUF;       aeQuartoEmVigor[S][CONTA_CANCELADO]    = &d.quartoEmVigorCancelado##SUF;       aeQuartoEmVigor[S][AE_BRUTO_IMPORTADO] = &d.quartoEmVigorBrutoImportado##SUF;   aeQuartoEmVigor[S][AE_BRUTO_EXPORTADO] = &d.quartoEmVigorBrutoExportado##SUF;
  AE_LIGAR_QUARTO(SERIE_TOTAL, )
  AE_LIGAR_QUARTO(SERIE_L1, L1)
  AE_LIGAR_QUARTO(SERIE_L2, L2)
  AE_LIGAR_QUARTO(SERIE_L3, L3)
#undef AE_LIGAR_QUARTO
}

// ---------------------------------------------------------------------------
//  Contas pequenas
// ---------------------------------------------------------------------------

static int32_t aeParaInt32(int64_t valor) {
  if (valor > (int64_t)INT32_MAX) return INT32_MAX;
  if (valor < (int64_t)INT32_MIN) return INT32_MIN;
  return (int32_t)valor;
}

//  Big-endian, como o contador os dá.
static void aeEscrever32(uint8_t* destino, uint32_t valor) {
  destino[0] = (uint8_t)(valor >> 24);
  destino[1] = (uint8_t)(valor >> 16);
  destino[2] = (uint8_t)(valor >> 8);
  destino[3] = (uint8_t)(valor);
}

static uint32_t aeLer32(const uint8_t* origem) {
  return ((uint32_t)origem[0] << 24) | ((uint32_t)origem[1] << 16) | ((uint32_t)origem[2] << 8) |
         (uint32_t)origem[3];
}

static uint32_t aeParaRegisto(bool existe, int64_t valor) {
  if (!existe || valor < 0 || valor >= (int64_t)REGISTO_SEM_VALOR) return REGISTO_SEM_VALOR;
  return (uint32_t)valor;
}

// ---------------------------------------------------------------------------
//  As ligações do motor
// ---------------------------------------------------------------------------

//  A última hora legal pedida pelo motor, inteira, e o UTC dela. O dia típico
//  pede a hora legal de um quarto e logo a seguir o período do mesmo UTC: a
//  classificação aproveita-a e não converte outra vez, e gasta-a: só serve a
//  classificação que vem logo a seguir. Só a tarefa lhe mexe.
static bool      aeTemUltimaHoraLegal = false;
static int64_t   aeUltimaHoraLegalUtc = 0;
static HoraLegal aeUltimaHoraLegal    = {};

static bool aeHoraLegal(void*, int64_t utc, HoraLegalDoMotor& destino) {
  HoraLegal h = {};
  aeTemUltimaHoraLegal = false;
  if (!relogioParaHoraLegal(utc, h)) return false;
  aeTemUltimaHoraLegal = true;
  aeUltimaHoraLegalUtc = utc;
  aeUltimaHoraLegal    = h;
  destino.ano     = (int32_t)h.ano;
  destino.mes     = h.mes;
  destino.dia     = h.dia;
  destino.hora    = h.hora;
  destino.minuto  = h.minuto;
  destino.segundo = h.segundo;
  return true;
}

static bool aeClassificar(void*, int64_t utc, int8_t& noCicloDiario, int8_t& noCicloSemanal) {
  ClassificacaoDoPeriodo c = {};
  const bool classificado = (aeTemUltimaHoraLegal && aeUltimaHoraLegalUtc == utc)
                                ? erseClassificarPeriodoDaHoraLegal(utc, aeUltimaHoraLegal, c)
                                : erseClassificarPeriodo(utc, c);
  aeTemUltimaHoraLegal = false;   // serve uma vez só, à classificação logo a seguir
  if (!classificado) return false;
  noCicloDiario  = (int8_t)c.periodoNoCicloDiario;
  noCicloSemanal = (int8_t)c.periodoNoCicloSemanal;
  return true;
}

static void aeCeder(void*) { vTaskDelay(1); }

static const LigacoesDoMotor& aeLigacoes();

//  O índice de um período no balde, ou -1 se não couber num ciclo.
static int8_t aeIndiceDoPeriodo(int8_t periodo) {
  return (periodo >= 1 && periodo <= (int8_t)PERIODOS_POR_CICLO) ? (int8_t)(periodo - 1) : (int8_t)-1;
}

//  As três contas de uma energia num balde, nos dois ciclos, ou no por
//  classificar se não houver período. Serve a energia que entra e o
//  provisório do quarto em vigor.
static void aeSomarContas(BaldeDeEnergia& b, const int64_t energia[NUMERO_DE_CONTAS_DA_ENERGIA],
                          bool classificado, int8_t noCicloDiario, int8_t noCicloSemanal) {
  const int8_t diario  = classificado ? aeIndiceDoPeriodo(noCicloDiario) : (int8_t)-1;
  const int8_t semanal = classificado ? aeIndiceDoPeriodo(noCicloSemanal) : (int8_t)-1;
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
    if (diario < 0 || semanal < 0) {
      b.porClassificar[c] += energia[c];
      continue;
    }
    b.porCiclo[AE_CICLO_DIARIO][c][diario]   += energia[c];
    b.porCiclo[AE_CICLO_SEMANAL][c][semanal] += energia[c];
  }
}

//  A peça que o motor fechou, nos baldes de agora a que o quarto pertence. Um
//  quarto de ontem vai para a fatura, se for desta, mas não para hoje.
static void aePeca(void*, uint8_t serie, const PecaDeEnergia& p) {
  if (serie >= NUMERO_DE_SERIES_DA_ENERGIA) return;
  const int64_t inicio = p.quarto * MOTOR_QUARTO_S;
  const int32_t data   = motorDataLegal(aeLigacoes(), inicio);
  if (data == 0) return;

  int8_t     diario = -1, semanal = -1;
  const bool classificado = aeClassificar(nullptr, inicio, diario, semanal);

  int64_t total = 0;
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) total += p.energia[c];

  BaldeDeEnergia* baldes[2] = {nullptr, nullptr};
  if (data == aeDataDeHoje) baldes[0] = &aeHoje[serie];
  if (aeInicioDaFatura != 0 &&
      motorInicioDaFatura(data, aeTrabalho.diaDeFaturacao.valor) == aeInicioDaFatura) {
    baldes[1] = &aeFatura[serie];
  }
  for (uint8_t i = 0; i < 2; i++) {
    if (baldes[i] == nullptr) continue;
    aeSomarContas(*baldes[i], p.energia, classificado, diario, semanal);
    baldes[i]->segundosConhecidos += p.segundos;
    if (p.periodoIncerto) baldes[i]->energiaPeriodoIncerto += total;
    baldes[i]->atualizadoEmMs = agoraEmMs();
  }
}

//  O registo de 5 min do total vai logo; o das fases junta as três e vai
//  quando as três tiverem decidido o mesmo limite, ou quando um limite novo
//  chegar.
struct RegistoDasFases {
  int64_t  utc;                   // 0 = nenhum por entregar
  uint8_t  decididas;             // um bit por fase
  uint32_t valores[6];            // A+ L1..L3, A− L1..L3
};

static RegistoDasFases aeRegistoDasFases = {};

static void aeEntregar(FamiliaDeRegisto familia, int64_t utc, const uint8_t* bytes, uint8_t tamanho) {
  if (armazenamentoGravarRegisto(familia, utc, bytes, tamanho)) aeRegistosEntregues++;
  else                                                          aeRegistosRecusados++;
  if (utc > aeUltimoRegistoUtc) aeUltimoRegistoUtc = utc;
}

static void aeEntregarRegistoDasFases() {
  RegistoDasFases& r = aeRegistoDasFases;
  if (r.utc == 0) return;
  uint8_t bytes[TAMANHO_DO_REGISTO_DE_TRI_ENERGIA];
  for (uint8_t i = 0; i < 6; i++) aeEscrever32(bytes + i * 4, r.valores[i]);
  aeEntregar(FAMILIA_TRI_ENERGIA, r.utc, bytes, sizeof(bytes));
  r = RegistoDasFases();
}

static void aeRegistoDecidido(void*, uint8_t serie, int64_t utc, bool temImportada, int64_t importada,
                              bool temExportada, int64_t exportada) {
  if (serie == SERIE_TOTAL) {
    uint8_t bytes[TAMANHO_DO_REGISTO_DE_ENERGIA];
    aeEscrever32(bytes, aeParaRegisto(temImportada, importada));
    aeEscrever32(bytes + 4, aeParaRegisto(temExportada, exportada));
    aeEntregar(FAMILIA_ENERGIA, utc, bytes, sizeof(bytes));
    return;
  }
  if (serie >= NUMERO_DE_SERIES_DA_ENERGIA) return;

  RegistoDasFases& r = aeRegistoDasFases;
  if (r.utc != utc) {
    aeEntregarRegistoDasFases();
    r.utc = utc;
    for (uint8_t i = 0; i < 6; i++) r.valores[i] = REGISTO_SEM_VALOR;
  }
  const uint8_t fase = (uint8_t)(serie - SERIE_L1);
  r.valores[fase]     = aeParaRegisto(temImportada, importada);
  r.valores[3 + fase] = aeParaRegisto(temExportada, exportada);
  r.decididas        |= (uint8_t)(1u << fase);
  if (r.decididas == 0x07) aeEntregarRegistoDasFases();
}

//  Só os saltos do total vão ao registo: é o que se fatura. Os das fases
//  contam-se.
static void aeDescontinuidade(void*, uint8_t serie, bool exportada, int64_t salto) {
  if (serie != SERIE_TOTAL) {
    aeDescontinuidadesNasFases++;
    return;
  }
  registarLog(LOG_AVISO, exportada ? LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO : LOG_TOTALIZADOR_DESCONTINUO,
              aeParaInt32(salto));
}

static void aeLacunaRepartida(void*, uint8_t serie, int64_t desdeUtc, int64_t ateUtc, bool) {
  if (serie == SERIE_TOTAL) registarLog(LOG_NOTA, LOG_LACUNA_REPARTIDA, aeParaInt32(ateUtc - desdeUtc));
}

static const LigacoesDoMotor AE_LIGACOES = {nullptr,          aeHoraLegal,       aeClassificar,
                                            aePeca,           aeRegistoDecidido, aeDescontinuidade,
                                            aeLacunaRepartida, aeCeder};

static const LigacoesDoMotor& aeLigacoes() { return AE_LIGACOES; }

// ---------------------------------------------------------------------------
//  Os âmbitos
// ---------------------------------------------------------------------------

//  Hoje e a fatura mudam pela data legal de agora. Um balde novo começa vazio,
//  com o início na meia-noite legal.
static void aeVirarAmbitos(int64_t agoraUtc) {
  const int32_t hoje = motorDataLegal(AE_LIGACOES, agoraUtc);
  if (hoje == 0) return;

  if (hoje != aeDataDeHoje) {
    const int64_t inicio = motorMeiaNoite(AE_LIGACOES, hoje, agoraUtc);
    for (uint8_t s = 0; s < NUMERO_DE_SERIES_DA_ENERGIA; s++) {
      aeHoje[s]           = BaldeDeEnergia();
      aeHoje[s].inicioUtc = inicio;
    }
    aeDataDeHoje = hoje;
  }

  const int32_t fatura = motorInicioDaFatura(hoje, aeTrabalho.diaDeFaturacao.valor);
  if (fatura != aeInicioDaFatura) {
    const int64_t inicio = motorMeiaNoite(AE_LIGACOES, fatura, agoraUtc);
    for (uint8_t s = 0; s < NUMERO_DE_SERIES_DA_ENERGIA; s++) {
      aeFatura[s]           = BaldeDeEnergia();
      aeFatura[s].inicioUtc = inicio;
    }
    aeInicioDaFatura = fatura;
  }
}

//  O dia típico de cada série até ao quarto do último poste: os quartos antes
//  dele estão fechados. Com uma lacuna aberta não se refaz, e fica o das
//  168 h antes dela.
//
//  MEDE-SE O TEMPO DE PROCESSADOR da passagem das séries juntas, e não o de
//  parede: o contador de cada tarefa do FreeRTOS não conta o tempo das outras
//  (nem as pausas do motorCeder). Só se atualiza quando a tarefa sai do
//  processador, e por isso a passagem fica entre duas pausas: a primeira faz
//  a conta começar logo depois de a tarefa entrar, a segunda fecha-a. As
//  interrupções ficam dentro, e são pouco.
static bool aeRefazerSerie(uint8_t s, int64_t& ate) {
  const MotorDeEnergia& m = aeMotores[s];
  if (m.diaTipico == nullptr || m.lacunaAberta || !m.ultimoPoste.existe) return false;
  ate = m.ultimoPoste.utc / MOTOR_QUARTO_S;
  return m.diaTipico->ateQuarto != ate;
}

static uint32_t aeTempoDeProcessador() {
  TaskStatus_t estado;
  vTaskGetInfo(nullptr, &estado, pdFALSE, eRunning);
  return (uint32_t)estado.ulRunTimeCounter;   // µs, pelo esp_timer
}

static void aeRefazerDiasTipicos() {
  bool    haPorRefazer = false;
  int64_t ate          = 0;
  for (uint8_t s = 0; s < aeSeries && !haPorRefazer; s++) haPorRefazer = aeRefazerSerie(s, ate);

  if (haPorRefazer) {
    vTaskDelay(1);
    const uint32_t inicio = aeTempoDeProcessador();
    for (uint8_t s = 0; s < aeSeries; s++) {
      if (aeRefazerSerie(s, ate)) motorRefazerDiaTipico(aeMotores[s], ate);
    }
    vTaskDelay(1);
    aeDuracaoCalculoDoDiaTipico = aeTempoDeProcessador() - inicio;
    if (aeDuracaoCalculoDoDiaTipico > aeDuracaoMaximaCalculoDoDiaTipico) {
      aeDuracaoMaximaCalculoDoDiaTipico = aeDuracaoCalculoDoDiaTipico;
    }
    aeDiaTipicoMedido = true;
  }

  //  O nascimento da média: quando o dia típico mudou, aqui ou numa lacuna.
  for (uint8_t s = 0; s < aeSeries; s++) {
    const DiaTipico* dt = aeMotores[s].diaTipico;
    if (dt == nullptr || dt->ateQuarto == aeDiaTipicoVistoAte[s]) continue;
    aeDiaTipicoVistoAte[s]    = dt->ateQuarto;
    aeDiaTipicoRefeitoEmMs[s] = agoraEmMs();
  }
}

//  Uma casa de uma conta de um balde: o simples leva o por classificar; o fora
//  de vazio é tudo o que tem período e não é vazio.
static int64_t aeValorDaCasa(const BaldeDeEnergia& b, uint8_t conta, uint8_t casa) {
  if (casa == CASA_DO_SIMPLES) {
    int64_t soma = b.porClassificar[conta];
    for (uint8_t p = 0; p < PERIODOS_POR_CICLO; p++) soma += b.porCiclo[AE_CICLO_DIARIO][conta][p];
    return soma;
  }
  const uint8_t ciclo   = (casa >= CASAS_DO_CICLO_SEMANAL) ? AE_CICLO_SEMANAL : AE_CICLO_DIARIO;
  const uint8_t periodo = (uint8_t)(casa - ((ciclo == AE_CICLO_SEMANAL) ? CASAS_DO_CICLO_SEMANAL : CASAS_DO_CICLO_DIARIO));
  if (periodo == CASA_DO_FORA_DE_VAZIO) {
    int64_t soma = 0;
    for (uint8_t p = 0; p < PERIODOS_POR_CICLO; p++) {
      if (p + 1 != (uint8_t)PERIODO_VAZIO) soma += b.porCiclo[ciclo][conta][p];
    }
    return soma;
  }
  if (periodo < 1 || periodo > PERIODOS_POR_CICLO) return 0;
  return b.porCiclo[ciclo][conta][periodo - 1];
}

static int64_t aeTotalDoBalde(const BaldeDeEnergia& b) {
  int64_t total = 0;
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) total += aeValorDaCasa(b, c, CASA_DO_SIMPLES);
  return total;
}

// ---------------------------------------------------------------------------
//  A publicação das grandezas
// ---------------------------------------------------------------------------

//  Em décimas de ponto percentual, arredondadas para baixo: 100,0 % só com
//  tudo conhecido.
static int64_t aeDecimas(int64_t parte, int64_t todo) {
  if (todo <= 0) return -1;
  int64_t d = parte * 1000LL / todo;
  if (d < 0) d = 0;
  if (d > 1000) d = 1000;
  return d;
}

static void aeDefinirPercentagem(CampoDePercentagem* campo, int64_t decimas) {
  if (campo == nullptr) return;
  if (decimas < 0) campo->semValor();
  else             campo->definir((uint16_t)decimas);
}

static void aeAmbitoSemValor(uint8_t a, uint8_t s) {
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
    for (uint8_t k = 0; k < AE_CASAS_POR_CONTA; k++) {
      if (aeGrandeza[a][s][c][k] != nullptr) aeGrandeza[a][s][c][k]->semValor();
    }
  }
  aeDefinirPercentagem(aeTempoConhecido[a][s], -1);
  aeDefinirPercentagem(aePeriodoCerto[a][s], -1);
  if (aeTempoConhecidoMs[a][s] != nullptr) aeTempoConhecidoMs[a][s]->semValor();
}

//  Um âmbito a partir de um balde, com um fator: num balde vai tal e qual
//  (1/1); na média, que vem em mWh, passa a Wh (1/1000).
static void aeDefinirAmbito(uint8_t a, uint8_t s, const BaldeDeEnergia& b, int64_t numerador,
                            int64_t denominador, int64_t nascimento) {
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
    for (uint8_t k = 0; k < AE_CASAS_POR_CONTA; k++) {
      CampoDeGrandeza* g = aeGrandeza[a][s][c][k];
      if (g == nullptr) continue;
      const int64_t v = aeValorDaCasa(b, c, k);
      g->definir((denominador == 1) ? v : motorDividirArredondado(v * numerador, denominador), nascimento);
    }
  }
}

//  Um balde com o provisório somado, se o quarto em vigor for desse âmbito.
//  Devolve os segundos que o provisório acrescentou.
static int64_t aeComProvisorio(const BaldeDeEnergia& origem, const ProvisorioDoQuarto& q, bool conta,
                               bool classificado, int8_t diario, int8_t semanal, BaldeDeEnergia& destino) {
  destino = origem;
  if (!conta || !q.existe) return 0;
  int64_t energia[NUMERO_DE_CONTAS_DA_ENERGIA];
  motorBalanco(q.importado, q.exportado, energia);
  aeSomarContas(destino, energia, classificado, diario, semanal);
  if (destino.atualizadoEmMs == 0 || q.instanteEmMs > destino.atualizadoEmMs) destino.atualizadoEmMs = q.instanteEmMs;
  return q.segundos;
}

//  Os segundos até à meia-noite legal do próximo dia de faturação. Zero sem
//  hora legal.
static int64_t aeFimDaFatura(int64_t agoraUtc) {
  if (aeInicioDaFatura == 0) return 0;
  return motorMeiaNoite(AE_LIGACOES, motorMesSeguinte(aeInicioDaFatura), agoraUtc);
}

//  Uma hora do dia típico somada a um balde em mWh, vezes uma fração dela.
static void aeSomarHora(BaldeDeEnergia& b, const HoraDoDiaTipico& h, int64_t numerador, int64_t denominador) {
  for (uint8_t k = 0; k < 2; k++) {
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
      for (uint8_t p = 0; p < PERIODOS_POR_CICLO; p++) {
        b.porCiclo[k][c][p] += motorDividirArredondado(h.porCiclo[k][c][p] * numerador, denominador);
      }
    }
  }
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
    b.porClassificar[c] += motorDividirArredondado(h.porClassificar[c] * numerador, denominador);
  }
  b.energiaPeriodoIncerto += motorDividirArredondado(h.energiaPeriodoIncerto * numerador, denominador);
}

//  Um balde vezes um número de dias, somado a outro.
static void aeSomarDias(BaldeDeEnergia& b, const BaldeDeEnergia& dia, int64_t dias) {
  for (uint8_t k = 0; k < 2; k++) {
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
      for (uint8_t p = 0; p < PERIODOS_POR_CICLO; p++) b.porCiclo[k][c][p] += dia.porCiclo[k][c][p] * dias;
    }
  }
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) b.porClassificar[c] += dia.porClassificar[c] * dias;
  b.energiaPeriodoIncerto += dia.energiaPeriodoIncerto * dias;
}

//  A média, em mWh: as 24 horas do dia típico. Falso sem horas válidas que
//  cheguem.
static bool aeMediaDoDiaTipico(const DiaTipico* dt, BaldeDeEnergia& destino) {
  destino = BaldeDeEnergia();
  if (dt == nullptr || !dt->util) return false;
  for (uint8_t h = 0; h < MOTOR_HORAS_DO_DIA; h++) aeSomarHora(destino, dt->horas[h], 1, 1);
  return true;
}

//  O que falta da fatura, em mWh: o resto da hora em vigor e as horas que
//  faltam hoje, do dia típico, mais os dias inteiros que faltam, da média.
//  Falso sem hora legal.
static bool aeRestoDaFatura(const DiaTipico& dt, const BaldeDeEnergia& media, int64_t agoraUtc,
                            BaldeDeEnergia& destino) {
  destino = BaldeDeEnergia();
  HoraLegalDoMotor h = {};
  if (!aeHoraLegal(nullptr, agoraUtc, h) || h.hora >= MOTOR_HORAS_DO_DIA || aeDataDeHoje == 0) return false;

  const int64_t passou = (int64_t)h.minuto * 60LL + (int64_t)h.segundo;
  aeSomarHora(destino, dt.horas[h.hora], MOTOR_HORA_S - passou, MOTOR_HORA_S);
  for (uint8_t hora = (uint8_t)(h.hora + 1); hora < MOTOR_HORAS_DO_DIA; hora++) {
    aeSomarHora(destino, dt.horas[hora], 1, 1);
  }

  const int64_t amanha = motorDiasDesdeEpoca(aeDataDeHoje) + 1;
  const int64_t dias   = motorDiasDesdeEpoca(motorMesSeguinte(aeInicioDaFatura)) - amanha;
  if (dias > 0) aeSomarDias(destino, media, dias);
  return true;
}

static void aePublicarSerie(uint8_t s, int64_t agoraUtc, int64_t fimDaFatura) {
  const MotorDeEnergia& m = aeMotores[s];

  //  O provisório do quarto em vigor, e o período dele.
  ProvisorioDoQuarto q = {};
  motorProvisorio(m, q);
  int8_t     diario = -1, semanal = -1;
  const bool classificado = q.existe && aeClassificar(nullptr, q.quarto * MOTOR_QUARTO_S, diario, semanal);
  const int32_t dataDoQuarto = q.existe ? motorDataLegal(AE_LIGACOES, q.quarto * MOTOR_QUARTO_S) : 0;
  const bool    noDia        = q.existe && dataDoQuarto == aeDataDeHoje;
  const bool    naFatura     = q.existe && dataDoQuarto != 0 &&
                               motorInicioDaFatura(dataDoQuarto, aeTrabalho.diaDeFaturacao.valor) == aeInicioDaFatura;

  //  Os segundos entre a última leitura e agora contam como conhecidos: são o
  //  atraso normal das leituras, e a energia deles chega na leitura seguinte.
  //  Só com a lacuna fechada e até à tolerância do limite.
  int64_t               atraso = 0;
  const LeituraDoMotor& mais   = m.ultimaLeitura[MOTOR_IMPORTADA];
  if (q.existe && !m.lacunaAberta && mais.existe) {
    atraso = agoraUtc - mais.utc;
    if (atraso < 0 || atraso > MOTOR_TOLERANCIA_DO_LIMITE_S) atraso = 0;
  }

  // --- hoje e a fatura ---
  BaldeDeEnergia hoje, fatura;
  int64_t        segundosDeHoje = aeComProvisorio(aeHoje[s], q, noDia, classificado, diario, semanal, hoje);
  if (noDia) segundosDeHoje += atraso;
  segundosDeHoje += hoje.segundosConhecidos;
  int64_t segundosDaFatura = aeComProvisorio(aeFatura[s], q, naFatura, classificado, diario, semanal, fatura);
  if (naFatura) segundosDaFatura += atraso;
  segundosDaFatura += fatura.segundosConhecidos;

  const BaldeDeEnergia* baldes[2]   = {&hoje, &fatura};
  const int64_t         segundos[2] = {segundosDeHoje, segundosDaFatura};
  const uint8_t         ambitos[2]  = {AMBITO_HOJE, AMBITO_FATURA};
  for (uint8_t i = 0; i < 2; i++) {
    const BaldeDeEnergia& b = *baldes[i];
    const uint8_t         a = ambitos[i];
    if (b.inicioUtc == 0 || segundos[i] <= 0) {
      aeAmbitoSemValor(a, s);
      continue;
    }
    aeDefinirAmbito(a, s, b, 1, 1, b.atualizadoEmMs);
    const int64_t total = aeTotalDoBalde(b);
    aeDefinirPercentagem(aeTempoConhecido[a][s], aeDecimas(segundos[i], agoraUtc - b.inicioUtc));
    aeDefinirPercentagem(aePeriodoCerto[a][s], aeDecimas(total - b.energiaPeriodoIncerto, total));
    if (aeTempoConhecidoMs[a][s] != nullptr) aeTempoConhecidoMs[a][s]->definir(segundos[i] * 1000LL);
  }

  // --- a média: um dia do dia típico ---
  //  O tempo conhecido mostra-se mesmo sem média, para se ver porque não há.
  const DiaTipico* dt               = m.diaTipico;
  const bool       feito            = (dt != nullptr && dt->ateQuarto != 0);
  BaldeDeEnergia   media;
  const bool       temMedia         = aeMediaDoDiaTipico(dt, media);
  const int64_t    janela           = (int64_t)MOTOR_QUARTOS_DO_DIA_TIPICO * MOTOR_QUARTO_S;
  const int64_t    conhecidaDaMedia = feito ? aeDecimas(dt->segundos, janela) : -1;
  if (temMedia) {
    aeDefinirAmbito(AMBITO_MEDIA, s, media, 1, 1000, aeDiaTipicoRefeitoEmMs[s]);
    const int64_t total = aeTotalDoBalde(media);
    aeDefinirPercentagem(aePeriodoCerto[AMBITO_MEDIA][s], aeDecimas(total - media.energiaPeriodoIncerto, total));
  } else {
    aeAmbitoSemValor(AMBITO_MEDIA, s);
  }
  aeDefinirPercentagem(aeTempoConhecido[AMBITO_MEDIA][s], conhecidaDaMedia);
  if (aeTempoConhecidoMs[AMBITO_MEDIA][s] != nullptr) {
    if (feito) aeTempoConhecidoMs[AMBITO_MEDIA][s]->definir(dt->segundos * 1000LL);
    else       aeTempoConhecidoMs[AMBITO_MEDIA][s]->semValor();
  }

  // --- a estimativa ---
  //  A fatura até agora, mais o dia típico pelo tempo que falta, com uma
  //  divisão só, para arredondar uma vez. O tempo conhecido é o da fatura
  //  contra o mês de faturação inteiro: diz quanto da estimativa é medido. O
  //  período certo é o da energia da estimativa toda, em mWh: a incerta da
  //  fatura mais a do resto, que vem do dia típico.
  BaldeDeEnergia resto;
  if (temMedia && fimDaFatura > agoraUtc && fatura.inicioUtc != 0 && aeRestoDaFatura(*dt, media, agoraUtc, resto)) {
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
      for (uint8_t k = 0; k < AE_CASAS_POR_CONTA; k++) {
        CampoDeGrandeza* g = aeGrandeza[AMBITO_ESTIMATIVA][s][c][k];
        if (g == nullptr) continue;
        g->definir(aeValorDaCasa(fatura, c, k) + motorDividirArredondado(aeValorDaCasa(resto, c, k), 1000LL),
                   fatura.atualizadoEmMs);
      }
    }
    const int64_t conhecidos = (segundosDaFatura > 0) ? segundosDaFatura : 0;
    aeDefinirPercentagem(aeTempoConhecido[AMBITO_ESTIMATIVA][s],
                         aeDecimas(conhecidos, fimDaFatura - fatura.inicioUtc));
    const int64_t total   = aeTotalDoBalde(fatura) * 1000LL + aeTotalDoBalde(resto);
    const int64_t incerta = fatura.energiaPeriodoIncerto * 1000LL + resto.energiaPeriodoIncerto;
    aeDefinirPercentagem(aePeriodoCerto[AMBITO_ESTIMATIVA][s], aeDecimas(total - incerta, total));
    if (aeTempoConhecidoMs[AMBITO_ESTIMATIVA][s] != nullptr) {
      aeTempoConhecidoMs[AMBITO_ESTIMATIVA][s]->definir(conhecidos * 1000LL);
    }
  } else {
    aeAmbitoSemValor(AMBITO_ESTIMATIVA, s);
  }

  // --- o perfil: o dia típico em W ---
  if (feito) {
    uint32_t consumo[MOTOR_HORAS_DO_DIA], excedente[MOTOR_HORAS_DO_DIA], cancelado[MOTOR_HORAS_DO_DIA];
    bool     validas[MOTOR_HORAS_DO_DIA];
    for (uint8_t h = 0; h < MOTOR_HORAS_DO_DIA; h++) {
      consumo[h]   = motorPerfilEmWatts(m, h, CONTA_CONSUMO);
      excedente[h] = motorPerfilEmWatts(m, h, CONTA_EXCEDENTE);
      cancelado[h] = motorPerfilEmWatts(m, h, CONTA_CANCELADO);
      validas[h]   = dt->horas[h].valida;
    }
    aePerfilDoConsumo[s]->definir(consumo);
    aePerfilDoExcedente[s]->definir(excedente);
    aePerfilDoCancelado[s]->definir(cancelado);
    aePerfilHorasValidas[s]->definir(validas);
  }
  if (m.ultimaLacunaPeloPerfilUtc != 0) aeUltimaLacunaPeloPerfil[s]->definir(m.ultimaLacunaPeloPerfilUtc);

  // --- o quarto em vigor: o saldo de até agora e os brutos ---
  if (q.existe) {
    int64_t valores[AE_CAMPOS_DO_QUARTO];
    motorBalanco(q.importado, q.exportado, valores);
    valores[AE_BRUTO_IMPORTADO] = q.importado;
    valores[AE_BRUTO_EXPORTADO] = q.exportado;
    for (uint8_t c = 0; c < AE_CAMPOS_DO_QUARTO; c++) aeQuartoEmVigor[s][c]->definir(valores[c], q.instanteEmMs);
  } else {
    for (uint8_t c = 0; c < AE_CAMPOS_DO_QUARTO; c++) aeQuartoEmVigor[s][c]->semValor();
  }
}

static void aePublicarMotor(int64_t agoraUtc) {
  EstadoAgregacaoEnergia& d = aeTrabalho;
  const MotorDeEnergia&   m = aeMotores[SERIE_TOTAL];

  if (m.ultimoPoste.existe) d.ultimoPosteEmUtc.definir(m.ultimoPoste.utc);
  d.lacunaAberta.definir(m.lacunaAberta);
  if (m.lacunaAberta) d.lacunaDesdeEmUtc.definir(m.lacunaDesdeUtc);
  else                d.lacunaDesdeEmUtc.semValor();

  const ContadoresDoMotor& c = m.contadores;
  d.registosSemPoste.definir(c.registosSemPoste);
  d.registosEmFalta.definir(c.registosEmFalta);
  d.quartosMedidos.definir(c.quartosMedidos);
  d.interpolacoes.definir(c.interpolacoes);
  d.lacunasRepartidas.definir(c.lacunas);
  d.lacunasPeloPerfil.definir(c.lacunasPeloPerfil);
  d.lacunasAPotenciaConstante.definir(c.lacunasAPotenciaConstante);
  d.cortes.definir(c.cortes);
  d.descontinuidades.definir(c.descontinuidades);
  d.descontinuidadesNasFases.definir(aeDescontinuidadesNasFases);
  d.amostrasIgnoradas.definir(c.amostrasIgnoradas);

  d.anelEmMemoria.definir(m.anel != nullptr);
  if (m.quartoLimpo > 0) d.anelFimEmUtc.definir((m.quartoLimpo + 1) * MOTOR_QUARTO_S - 1);
  if (m.anel != nullptr) {
    uint16_t comEnergia = 0;
    for (uint16_t i = 0; i < NUMERO_DE_CASAS_DO_ANEL; i++) {
      if (m.anel[i].segundosConhecidos > 0) comEnergia++;
    }
    d.casasDoAnelComEnergia.definir(comEnergia);
  }

  d.registosEntregues.definir(aeRegistosEntregues);
  d.registosRecusados.definir(aeRegistosRecusados);
  if (aeUltimoRegistoUtc > 0) d.ultimoRegistoEmUtc.definir(aeUltimoRegistoUtc);

  //  Os fins publicam-se no último segundo (o limite exclusivo menos 1).
  if (aeDataDeHoje != 0) d.hojeInicioEmUtc.definir(aeHoje[SERIE_TOTAL].inicioUtc);
  if (aeInicioDaFatura != 0) {
    d.faturaInicioEmUtc.definir(aeFatura[SERIE_TOTAL].inicioUtc);
    const int64_t fim = aeFimDaFatura(agoraUtc);
    if (fim > 0) d.faturaFimEmUtc.definir(fim - 1);
  }

  //  O intervalo do quarto em vigor, o do total; o saldo e os brutos, por
  //  série, vão com o resto dela (aePublicarSerie).
  ProvisorioDoQuarto q = {};
  if (motorProvisorio(m, q)) {
    d.quartoEmVigorInicioEmUtc.definir(q.quarto * MOTOR_QUARTO_S);
    d.quartoEmVigorFimEmUtc.definir((q.quarto + 1) * MOTOR_QUARTO_S - 1);
  } else {
    d.quartoEmVigorInicioEmUtc.semValor();
    d.quartoEmVigorFimEmUtc.semValor();
  }

  const DiaTipico* dt = m.diaTipico;
  if (dt != nullptr && dt->ateQuarto != 0) {
    d.diaTipicoRefeitoEmMs.definir(aeDiaTipicoRefeitoEmMs[SERIE_TOTAL]);
    d.diaTipicoFimEmUtc.definir(dt->ateQuarto * MOTOR_QUARTO_S - 1);
    d.horasValidasDoDiaTipico.definir(dt->horasValidas);
  }
  if (aeDiaTipicoMedido) {
    d.duracaoCalculoDoDiaTipico.definir(aeDuracaoCalculoDoDiaTipico);
    d.duracaoMaximaCalculoDoDiaTipico.definir(aeDuracaoMaximaCalculoDoDiaTipico);
  }
}

// ---------------------------------------------------------------------------
//  As leituras
// ---------------------------------------------------------------------------
//  O A+ e o A− de cada série, copiados do codec_mundo numa leitura parcial.

struct LeiturasDoCodec {
  bool    tem[NUMERO_DE_SERIES_DA_ENERGIA][2];
  int64_t valor[NUMERO_DE_SERIES_DA_ENERGIA][2];
  int64_t instanteEmMs[NUMERO_DE_SERIES_DA_ENERGIA][2];
};

static void aeCopiarLeitura(const Dado<uint32_t, true>& dado, LeiturasDoCodec& l, uint8_t s, uint8_t t) {
  l.tem[s][t]          = dado.valorJaExisteFuncao();
  l.valor[s][t]        = (int64_t)dado.valor;
  l.instanteEmMs[s][t] = dado.nascimento;
}

static void aeCopiarLeituras(const EstadoCodecMundo& e, void* contexto) {
  LeiturasDoCodec& l = *static_cast<LeiturasDoCodec*>(contexto);
  aeCopiarLeitura(e.energiaImportada,   l, SERIE_TOTAL, MOTOR_IMPORTADA);
  aeCopiarLeitura(e.energiaExportada,   l, SERIE_TOTAL, MOTOR_EXPORTADA);
  aeCopiarLeitura(e.energiaImportadaL1, l, SERIE_L1,    MOTOR_IMPORTADA);
  aeCopiarLeitura(e.energiaExportadaL1, l, SERIE_L1,    MOTOR_EXPORTADA);
  aeCopiarLeitura(e.energiaImportadaL2, l, SERIE_L2,    MOTOR_IMPORTADA);
  aeCopiarLeitura(e.energiaExportadaL2, l, SERIE_L2,    MOTOR_EXPORTADA);
  aeCopiarLeitura(e.energiaImportadaL3, l, SERIE_L3,    MOTOR_IMPORTADA);
  aeCopiarLeitura(e.energiaExportadaL3, l, SERIE_L3,    MOTOR_EXPORTADA);
}

static void aeLerLeituras(LeiturasDoCodec& destino) {
  destino = LeiturasDoCodec();
  codecMundoConsultar(aeCopiarLeituras, &destino);
}

//  Uma leitura fresca: com valor, com hora, e dentro da idade máxima.
static bool aeLeituraFresca(const LeiturasDoCodec& l, uint8_t s, uint8_t t, int64_t agoraUtc, int64_t& utc) {
  if (!l.tem[s][t] || l.instanteEmMs[s][t] == 0) return false;
  if (!relogioUtcDe(l.instanteEmMs[s][t], utc)) return false;
  return agoraUtc - utc <= AE_IDADE_MAXIMA_DA_LEITURA_S;
}

static bool aeSerieFresca(const LeiturasDoCodec& l, uint8_t s, int64_t agoraUtc) {
  int64_t utc = 0;
  if (!aeLeituraFresca(l, s, MOTOR_IMPORTADA, agoraUtc, utc)) return false;
  return !aeComExportacao || aeLeituraFresca(l, s, MOTOR_EXPORTADA, agoraUtc, utc);
}

static void aeRecolherLeituras(int64_t agoraUtc) {
  LeiturasDoCodec l;
  aeLerLeituras(l);
  const uint8_t totalizadores = aeComExportacao ? 2 : 1;
  for (uint8_t s = 0; s < aeSeries; s++) {
    for (uint8_t t = 0; t < totalizadores; t++) {
      const int64_t instante = l.instanteEmMs[s][t];
      if (!l.tem[s][t] || instante == 0 || instante == aeUltimoInstante[s][t]) continue;
      //  Um instante que anda para trás não é leitura nova.
      if (aeUltimoInstante[s][t] != 0 && instante < aeUltimoInstante[s][t]) continue;
      aeUltimoInstante[s][t] = instante;

      int64_t utc = 0;
      if (!relogioUtcDe(instante, utc)) continue;
      if (agoraUtc - utc > AE_IDADE_MAXIMA_DA_LEITURA_S) {
        aeMotores[s].contadores.amostrasIgnoradas++;
        continue;
      }
      motorAmostrar(aeMotores[s], t, utc, l.valor[s][t], instante);
    }
  }
}

// ---------------------------------------------------------------------------
//  O mundo e as esperas
// ---------------------------------------------------------------------------

struct RetratoDoMundo {
  bool     apurado;
  bool     trifasico;
  bool     temExportacao;
  uint8_t  mundo;                // para o .existeSe (comum.h)
  uint32_t potenciaContratada;   // VA
  bool     cicloSemanal;
};

static void aeCopiarMundo(const EstadoSondagemMundo& e, void* contexto) {
  RetratoDoMundo& r = *static_cast<RetratoDoMundo*>(contexto);
  r.apurado            = e.mundoApurado.valorJaExisteFuncao() && e.mundoApurado.valor;
  r.trifasico          = e.numeroDeFases.valorJaExisteFuncao() && e.numeroDeFases.valor == FASES_TRIFASICO;
  r.temExportacao      = e.temExportacao.valorJaExisteFuncao() && e.temExportacao.valor;
  r.mundo              = sondagemMundoDoRetrato(e);
  r.potenciaContratada = e.potenciaContratada.valorJaExisteFuncao() ? e.potenciaContratada.valor : 0;
  r.cicloSemanal       = e.cicloHorario.valorJaExisteFuncao() && e.cicloHorario.valor == CICLO_SEMANAL;
}

static RetratoDoMundo aeLerMundo() {
  RetratoDoMundo r = {};
  sondagemMundoConsultar(aeCopiarMundo, &r);
  return r;
}

//  Do que se está à espera, pela ordem em que se verifica. Sem espera, a
//  situação devolvida é a de reconstruir.
static SituacaoDaAgregacaoEnergia aeAEsperaDe(const RetratoDoMundo& mundo, int64_t& agoraUtc) {
  if (!mundo.apurado) return AGREGACAO_A_ESPERA_DO_MUNDO;
  if (!armazenamentoMontagemDecidida()) return AGREGACAO_A_ESPERA_DA_FLASH;
  if (!relogioAgora(agoraUtc)) return AGREGACAO_A_ESPERA_DA_HORA;

  int8_t diario = -1, semanal = -1;
  if (!aeClassificar(nullptr, agoraUtc, diario, semanal)) return AGREGACAO_A_ESPERA_DA_ERSE;

  aeComExportacao = mundo.temExportacao;
  LeiturasDoCodec l;
  aeLerLeituras(l);
  if (!aeSerieFresca(l, SERIE_TOTAL, agoraUtc)) return AGREGACAO_A_ESPERA_DAS_LEITURAS;
  return AGREGACAO_A_RECONSTRUIR;
}

//  Tudo a zero, com o que vem do mundo e dos parâmetros, e os âmbitos de
//  agora.
static void aePreparar(const RetratoDoMundo& mundo, int64_t agoraUtc) {
  aeSeries        = mundo.trifasico ? NUMERO_DE_SERIES_DA_ENERGIA : 1;
  aeComExportacao = mundo.temExportacao;
  aeCicloSemanal  = mundo.cicloSemanal;

  ParametrosDoMotor p          = {};
  p.comExportacao              = aeComExportacao;
  p.potenciaContratadaEmVa     = (int64_t)mundo.potenciaContratada;
  p.fatorDeImportacaoEmDecimas = aeTrabalho.fatorDeImportacao.valor;
  p.fatorDeExportacaoEmDecimas = aeTrabalho.fatorDeExportacao.valor;
  p.lacunasPeloPerfil          = (aeTrabalho.metodoDasLacunas.valor == LACUNAS_PELO_PERFIL);
  p.cicloSemanal               = aeCicloSemanal;

  for (uint8_t s = 0; s < NUMERO_DE_SERIES_DA_ENERGIA; s++) {
    motorIniciar(aeMotores[s], s, aeAneis[s], aeDiasTipicos[s], p, AE_LIGACOES);
    aeUltimoInstante[s][MOTOR_IMPORTADA] = 0;
    aeUltimoInstante[s][MOTOR_EXPORTADA] = 0;
    aeDiaTipicoVistoAte[s]               = 0;
    aeDiaTipicoRefeitoEmMs[s]            = 0;
  }
  //  O que o contador em vigor não tem, pelo .existeSe de cada linha.
  marcarExistenciaNoMundo(TABELA_DE_DADOS, NUMERO_DE_DADOS, &aeTrabalho, mundo.mundo);
  aeDataDeHoje     = 0;
  aeInicioDaFatura = 0;
  aeVirarAmbitos(agoraUtc);
}

// ---------------------------------------------------------------------------
//  A reconstrução
// ---------------------------------------------------------------------------
//  Lê os registos de cada série por ordem e entrega-os ao motor dela como
//  postes ou como registos em falta; no fim, a leitura viva é o último poste.
//  O total lê o ficheiro de energia; as fases, o tri-energia.

static uint8_t aeBloco[AE_REGISTOS_POR_BLOCO * TAMANHO_DO_REGISTO_DE_TRI_ENERGIA];

struct FonteDaSerie {
  FamiliaDeRegisto familia;
  uint8_t          tamanho;
  uint8_t          posicaoDaImportada;
  uint8_t          posicaoDaExportada;
};

static FonteDaSerie aeFonte(uint8_t s) {
  if (s == SERIE_TOTAL) return {FAMILIA_ENERGIA, TAMANHO_DO_REGISTO_DE_ENERGIA, 0, 4};
  const uint8_t fase = (uint8_t)(s - SERIE_L1);
  return {FAMILIA_TRI_ENERGIA, TAMANHO_DO_REGISTO_DE_TRI_ENERGIA, (uint8_t)(fase * 4), (uint8_t)(12 + fase * 4)};
}

//  Um registo é válido com o A+ e, com exportação, também o A−.
static bool aeRegistoValido(const FonteDaSerie& f, const uint8_t* registo, int64_t& importada, int64_t& exportada) {
  const uint32_t mais  = aeLer32(registo + f.posicaoDaImportada);
  const uint32_t menos = aeLer32(registo + f.posicaoDaExportada);
  if (mais == REGISTO_SEM_VALOR) return false;
  if (aeComExportacao && menos == REGISTO_SEM_VALOR) return false;
  importada = (int64_t)mais;
  exportada = aeComExportacao ? (int64_t)menos : 0;
  return true;
}

static uint16_t aeRegistosQueCabem(const FonteDaSerie& f) {
  return (uint16_t)(sizeof(aeBloco) / f.tamanho < AE_REGISTOS_POR_BLOCO ? sizeof(aeBloco) / f.tamanho
                                                                         : AE_REGISTOS_POR_BLOCO);
}

//  O último registo válido até ao início da janela, procurado para trás até
//  ao início do mês UTC anterior ao dela. Zero se não houver.
static int64_t aeProcurarPrimeiroPoste(const FonteDaSerie& f, int64_t janelaUtc, bool& falhou) {
  const int64_t  limite = motorInicioDoMesUtcAnterior(janelaUtc);
  const uint16_t cabem  = aeRegistosQueCabem(f);
  int64_t        fim    = janelaUtc - janelaUtc % MOTOR_INTERVALO_S;

  while (fim >= limite) {
    int64_t desde = fim - (int64_t)(cabem - 1) * MOTOR_INTERVALO_S;
    if (desde < limite) desde = limite;
    const uint16_t quantos = (uint16_t)((fim - desde) / MOTOR_INTERVALO_S + 1);

    uint16_t lidos = 0;
    if (!armazenamentoLerRegistos(f.familia, desde, quantos, aeBloco, sizeof(aeBloco), lidos)) {
      falhou = true;
      return 0;
    }
    for (int32_t i = (int32_t)lidos - 1; i >= 0; i--) {
      int64_t importada = 0, exportada = 0;
      if (aeRegistoValido(f, aeBloco + i * f.tamanho, importada, exportada)) {
        return desde + (int64_t)i * MOTOR_INTERVALO_S;
      }
    }
    fim = desde - MOTOR_INTERVALO_S;
    vTaskDelay(1);
  }
  return 0;
}

//  Os registos de uma série desde a janela, até ao fim. Devolve quantos leu.
static uint32_t aeReconstruirSerie(uint8_t s, int64_t inicioDaJanelaUtc, int64_t agoraUtc, bool& falhou,
                                   int64_t& desdeUtc) {
  MotorDeEnergia&    m = aeMotores[s];
  const FonteDaSerie f = aeFonte(s);
  const uint16_t     cabem = aeRegistosQueCabem(f);

  const int64_t primeiroPoste = aeProcurarPrimeiroPoste(f, inicioDaJanelaUtc, falhou);
  if (falhou) return 0;

  //  Com primeiro poste, começa-se sete dias legais antes dele, para haver
  //  dia típico; sem ele, não há nada antes da janela, e começa-se nela.
  int64_t desde = inicioDaJanelaUtc;
  if (primeiroPoste > 0) {
    const int64_t antes = motorMeiaNoite(
        AE_LIGACOES,
        motorDataMenosDias(motorDataLegal(AE_LIGACOES, primeiroPoste), MOTOR_DIAS_DO_DIA_TIPICO), primeiroPoste);
    if (antes > 0) desde = antes;
  }
  desde -= desde % MOTOR_INTERVALO_S;
  if (s == SERIE_TOTAL) desdeUtc = desde;

  uint32_t lidosNoTotal = 0;
  int64_t  utc          = desde;
  while (utc < agoraUtc) {
    uint16_t lidos = 0;
    if (!armazenamentoLerRegistos(f.familia, utc, cabem, aeBloco, sizeof(aeBloco), lidos)) {
      falhou = true;
      break;
    }
    if (lidos == 0) break;
    for (uint16_t i = 0; i < lidos; i++) {
      const int64_t instante  = utc + (int64_t)i * MOTOR_INTERVALO_S;
      int64_t       importada = 0, exportada = 0;
      if (aeRegistoValido(f, aeBloco + i * f.tamanho, importada, exportada)) {
        motorReceberPoste(m, instante, importada, exportada, 0, 0, 0);
      } else {
        motorRegistoEmFalta(m, instante);
      }
    }
    lidosNoTotal += lidos;
    utc          += (int64_t)lidos * MOTOR_INTERVALO_S;
    vTaskDelay(1);
    if (lidos < cabem) break;
  }
  return lidosNoTotal;
}

//  A leitura viva de cada série, tirada no início da reconstrução: é o último
//  poste dela, e a primeira leitura do regime.
struct LeituraViva {
  bool    existe;
  int64_t utc[2];
  int64_t valor[2];
  int64_t instanteEmMs[2];
};

static LeituraViva aeVivas[NUMERO_DE_SERIES_DA_ENERGIA];

static void aeReconstruir(int64_t agoraUtc) {
  EstadoAgregacaoEnergia& d = aeTrabalho;
  const int64_t inicioEmMs = agoraEmMs();
  d.reconstrucaoIniciadaEmMs.definir(inicioEmMs);

  // --- as leituras vivas ---
  LeiturasDoCodec l;
  aeLerLeituras(l);
  for (uint8_t s = 0; s < NUMERO_DE_SERIES_DA_ENERGIA; s++) {
    LeituraViva& v = aeVivas[s];
    v              = LeituraViva();
    if (s >= aeSeries) continue;
    bool existe = true;
    for (uint8_t t = 0; t < (aeComExportacao ? 2 : 1); t++) {
      if (!aeLeituraFresca(l, s, t, agoraUtc, v.utc[t])) existe = false;
      v.valor[t]        = l.valor[s][t];
      v.instanteEmMs[t] = l.instanteEmMs[s][t];
    }
    v.existe = existe;
  }

  // --- os ficheiros ---
  const int64_t inicioDoAnel =
      motorMeiaNoite(AE_LIGACOES, motorDataMenosDias(aeDataDeHoje, MOTOR_DIAS_DO_DIA_TIPICO), agoraUtc);
  const int64_t inicioDaFatura = aeFatura[SERIE_TOTAL].inicioUtc;
  const int64_t janela = (inicioDoAnel != 0 && inicioDoAnel < inicioDaFatura) ? inicioDoAnel : inicioDaFatura;

  if (!armazenamentoGuardaRegistos() || janela <= 0) {
    d.resultadoDaReconstrucao.definir(RECONSTRUCAO_SEM_FICHEIROS);
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_INICIADA, 0);
  } else {
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_INICIADA,
                aeParaInt32((agoraUtc - janela + MOTOR_DIA_S - 1) / MOTOR_DIA_S));
    estadoDaTarefa.publicar(d);

    bool     falhou = false;
    int64_t  desde  = 0;
    uint32_t lidos  = 0;
    for (uint8_t s = 0; s < aeSeries && !falhou; s++) lidos += aeReconstruirSerie(s, janela, agoraUtc, falhou, desde);
    d.registosLidosNaReconstrucao.definir(lidos);
    if (desde > 0) d.reconstrucaoDesdeEmUtc.definir(desde);
    d.resultadoDaReconstrucao.definir(falhou ? RECONSTRUCAO_LEITURA_FALHOU : RECONSTRUCAO_CONCLUIDA);
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_CONCLUIDA, aeParaInt32((int64_t)lidos));
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_SEM_DADOS,
                aeParaInt32((int64_t)aeMotores[SERIE_TOTAL].contadores.registosSemPoste));
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_COM_LACUNAS,
                aeParaInt32((int64_t)aeMotores[SERIE_TOTAL].contadores.registosEmFalta));
  }

  // --- a leitura viva, o último poste ---
  for (uint8_t s = 0; s < aeSeries; s++) {
    const LeituraViva& v = aeVivas[s];
    if (!v.existe) continue;
    motorReceberPoste(aeMotores[s], v.utc[MOTOR_IMPORTADA], v.valor[MOTOR_IMPORTADA],
                      aeComExportacao ? v.valor[MOTOR_EXPORTADA] : 0, 0, 0, v.instanteEmMs[MOTOR_IMPORTADA]);
  }
  for (uint8_t s = 0; s < aeSeries; s++) motorLimparAte(aeMotores[s], agoraUtc / MOTOR_QUARTO_S);
  const int64_t fimEmMs = agoraEmMs();
  d.reconstrucaoConcluidaEmMs.definir(fimEmMs);
  d.duracaoDaReconstrucaoMs.definir(fimEmMs - inicioEmMs);
}

//  O regime começa na leitura viva: é a primeira leitura de cada totalizador,
//  e os limites começam a seguir a ela. Sem leitura viva, os limites começam
//  no relógio, e a primeira leitura que chegar faz o resto.
static void aeEntrarEmRegime(int64_t agoraUtc) {
  for (uint8_t s = 0; s < aeSeries; s++) {
    MotorDeEnergia&    m = aeMotores[s];
    const LeituraViva& v = aeVivas[s];
    int64_t            depoisDe = agoraUtc;
    if (v.existe) {
      for (uint8_t t = 0; t < (aeComExportacao ? 2 : 1); t++) {
        motorUsarLeituraViva(m, t, v.utc[t], v.valor[t], v.instanteEmMs[t]);
        aeUltimoInstante[s][t] = v.instanteEmMs[t];
      }
      depoisDe = v.utc[MOTOR_IMPORTADA];
    }
    if (m.ultimoPoste.existe && m.ultimoPoste.utc > depoisDe) depoisDe = m.ultimoPoste.utc;
    motorIniciarLimites(m, depoisDe);
  }
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static bool aeTrancarAnel(TickType_t espera) {
  return aeTrancaDoAnel != nullptr && xSemaphoreTake(aeTrancaDoAnel, espera) == pdTRUE;
}

static void aeDestrancarAnel() { xSemaphoreGive(aeTrancaDoAnel); }

static void aePublicar(SituacaoDaAgregacaoEnergia situacao, int64_t cadenciaMs) {
  EstadoAgregacaoEnergia& d = aeTrabalho;
  d.situacao.definir(situacao);
  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DA_AGREGACAO_ENERGIA);
  d.cadenciaMs.definir(cadenciaMs);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());
  estadoDaTarefa.publicar(d);
}

//  Uma passagem em regime, com o anel trancado.
static void aePassagemEmRegime(int64_t agoraUtc) {
  aeVirarAmbitos(agoraUtc);
  for (uint8_t s = 0; s < aeSeries; s++) motorLimparAte(aeMotores[s], agoraUtc / MOTOR_QUARTO_S);
  aeRecolherLeituras(agoraUtc);
  for (uint8_t s = 0; s < aeSeries; s++) {
    motorDecidirLimites(aeMotores[s], agoraUtc);
    motorFecharLacunaPelaLeitura(aeMotores[s]);
  }
  //  O registo das fases que ficou à espera de uma fase que não veio.
  if (aeRegistoDasFases.utc != 0 && agoraUtc >= aeRegistoDasFases.utc + 2LL * MOTOR_INTERVALO_S) {
    aeEntregarRegistoDasFases();
  }
  aeRefazerDiasTipicos();

  const int64_t fim = aeFimDaFatura(agoraUtc);
  for (uint8_t s = 0; s < aeSeries; s++) aePublicarSerie(s, agoraUtc, fim);
  aePublicarMotor(agoraUtc);
}

static void agregacaoEnergiaTarefa(void* /*parametro*/) {
  //  Os parâmetros gravados, antes de qualquer conta.
  configuracaoCarregar(REGISTO_DA_TAREFA, &aeTrabalho);

  SituacaoDaAgregacaoEnergia situacao = AGREGACAO_A_ESPERA_DO_MUNDO;
  for (;;) {
    const RetratoDoMundo mundo = aeLerMundo();

    //  O mundo retirado em regime é sempre parar: vem aí um reinício.
    if (situacao == AGREGACAO_EM_REGIME && !mundo.apurado) situacao = AGREGACAO_PARADA;
    if (situacao == AGREGACAO_PARADA) {
      aePublicar(situacao, AE_CADENCIA_A_ESPERA_MS);
      vTaskDelay(pdMS_TO_TICKS(AE_CADENCIA_A_ESPERA_MS));
      continue;
    }

    if (situacao != AGREGACAO_EM_REGIME) {
      int64_t agoraUtc = 0;
      situacao         = aeAEsperaDe(mundo, agoraUtc);
      if (situacao != AGREGACAO_A_RECONSTRUIR) {
        aePublicar(situacao, AE_CADENCIA_A_ESPERA_MS);
        vTaskDelay(pdMS_TO_TICKS(AE_CADENCIA_A_ESPERA_MS));
        continue;
      }
      if (aeTrancarAnel(portMAX_DELAY)) {
        aePreparar(mundo, agoraUtc);
        aePublicar(situacao, AE_CADENCIA_A_ESPERA_MS);
        aeReconstruir(agoraUtc);
        aeEntrarEmRegime(agoraUtc);
        aeDestrancarAnel();
      }
      situacao = AGREGACAO_EM_REGIME;
    }

    int64_t agoraUtc = 0;
    if (relogioAgora(agoraUtc) && aeTrancarAnel(portMAX_DELAY)) {
      aePassagemEmRegime(agoraUtc);
      aeDestrancarAnel();
    }
    aePublicar(situacao, AE_CADENCIA_EM_REGIME_MS);
    vTaskDelay(pdMS_TO_TICKS(AE_CADENCIA_EM_REGIME_MS));
  }
}

// ---------------------------------------------------------------------------
//  O contrato
// ---------------------------------------------------------------------------

void agregacaoEnergiaLer(EstadoAgregacaoEnergia& destino) { estadoDaTarefa.ler(destino); }

void agregacaoEnergiaConsultar(void (*funcao)(const EstadoAgregacaoEnergia& estado, void* contexto),
                               void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoAgregacaoEnergia& estado) { funcao(estado, contexto); });
}

bool agregacaoEnergiaCopiarAnel(SerieDaEnergia serie, uint16_t desde, uint16_t quantas, CasaDoAnel* destino,
                                int64_t& quartoMaisRecente) {
  quartoMaisRecente = 0;
  if (serie >= NUMERO_DE_SERIES_DA_ENERGIA || destino == nullptr) return false;
  if (!aeTrancarAnel(pdMS_TO_TICKS(AE_ESPERA_PELA_TRANCA_DO_ANEL_MS))) return false;

  const MotorDeEnergia& m = aeMotores[serie];
  const bool            temAnel = (m.anel != nullptr && m.quartoLimpo > 0);
  if (temAnel) {
    quartoMaisRecente = m.quartoLimpo;
    for (uint16_t i = 0; i < quantas; i++) {
      const CasaDoAnel* casa = motorCasa(m, m.quartoLimpo - (int64_t)desde - (int64_t)i);
      if (casa != nullptr) destino[i] = *casa;
      else                 memset(&destino[i], 0, sizeof(CasaDoAnel));
    }
  }
  aeDestrancarAnel();
  return temAnel;
}

// ---------------------------------------------------------------------------
//  O comando anel da consola
// ---------------------------------------------------------------------------
//    anel                          os doze quartos mais recentes da série total
//    anel serie=l2 quantos=96      um dia da fase 2
//    anel saltar=96 quantos=96     o dia de ontem

static void aeComandoAnel(char** argumentos, uint8_t quantos) {
  uint8_t     serie = SERIE_TOTAL;
  const char* texto = consolaParametro(argumentos, quantos, "serie");
  if (texto != nullptr) {
    if      (strcmp(texto, "total") == 0) serie = SERIE_TOTAL;
    else if (strcmp(texto, "l1") == 0)    serie = SERIE_L1;
    else if (strcmp(texto, "l2") == 0)    serie = SERIE_L2;
    else if (strcmp(texto, "l3") == 0)    serie = SERIE_L3;
    else {
      Serial.println(F("erro: serie=total|l1|l2|l3"));
      return;
    }
  }
  long saltar = 0, numero = 12;
  texto = consolaParametro(argumentos, quantos, "saltar");
  if (texto != nullptr) saltar = atol(texto);
  texto = consolaParametro(argumentos, quantos, "quantos");
  if (texto != nullptr) numero = atol(texto);
  if (saltar < 0 || saltar >= NUMERO_DE_CASAS_DO_ANEL || numero < 1 || numero > AE_MAXIMO_DE_CASAS_NO_COMANDO) {
    Serial.printf("erro: saltar=0..%u quantos=1..%u\n", (unsigned)(NUMERO_DE_CASAS_DO_ANEL - 1),
                  (unsigned)AE_MAXIMO_DE_CASAS_NO_COMANDO);
    return;
  }

  CasaDoAnel* casas = static_cast<CasaDoAnel*>(
      heap_caps_malloc(sizeof(CasaDoAnel) * (size_t)numero, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (casas == nullptr) casas = static_cast<CasaDoAnel*>(heap_caps_malloc(sizeof(CasaDoAnel) * (size_t)numero, MALLOC_CAP_8BIT));
  if (casas == nullptr) {
    Serial.println(F("erro: sem memória para copiar o anel"));
    return;
  }

  int64_t maisRecente = 0;
  if (!agregacaoEnergiaCopiarAnel((SerieDaEnergia)serie, (uint16_t)saltar, (uint16_t)numero, casas, maisRecente)) {
    Serial.println(F("sem anel: a tarefa ainda não está em regime, ou está ocupada"));
    heap_caps_free(casas);
    return;
  }

  Serial.println(F("  quarto                     consumo  excedente  cancelado  conhecidos  hora incerta  período incerto"));
  for (long i = 0; i < numero; i++) {
    const CasaDoAnel& c   = casas[i];
    const int64_t     utc = (maisRecente - saltar - i) * MOTOR_QUARTO_S;
    char              hora[TAMANHO_DA_HORA_ISO];
    if (!relogioFormatarIsoLegal(utc, hora, sizeof(hora))) snprintf(hora, sizeof(hora), "%lld", (long long)utc);
    Serial.printf("  %-25s %6lu Wh  %6lu Wh  %6lu Wh  %6u s    %6u s     %6lu Wh\n", hora,
                  (unsigned long)c.energia[CONTA_CONSUMO], (unsigned long)c.energia[CONTA_EXCEDENTE],
                  (unsigned long)c.energia[CONTA_CANCELADO], (unsigned)c.segundosConhecidos,
                  (unsigned)c.segundosHoraIncerta, (unsigned long)c.energiaPeriodoIncerto);
  }
  heap_caps_free(casas);
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor, sem estados nem trancas.

static void aeTraduzirSalto(const char* totalizador, int32_t valor, char* destino, size_t tamanho) {
  const int64_t magnitude = (valor < 0) ? -(int64_t)valor : (int64_t)valor;
  const bool    noLimite  = (valor == INT32_MAX || valor == INT32_MIN);
  snprintf(destino, tamanho, "%s %s %s%lld Wh", totalizador, (valor < 0) ? "desceu" : "subiu",
           noLimite ? "mais de " : "", (long long)magnitude);
}

static void aeTraduzirImportada(int32_t valor, char* destino, size_t tamanho) {
  aeTraduzirSalto("O A+", valor, destino, tamanho);
}

static void aeTraduzirExportada(int32_t valor, char* destino, size_t tamanho) {
  aeTraduzirSalto("O A−", valor, destino, tamanho);
}

static void aeTraduzirIniciada(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 0) snprintf(destino, tamanho, "sem ficheiros a ler");
  else            snprintf(destino, tamanho, "%ld dias a ler", (long)valor);
}

static void aeTraduzirConcluida(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld registos lidos", (long)valor);
}

//  As posições são de 5 min, e o tempo que fazem diz-se ao lado delas.
static void aeTraduzirPosicoes(int32_t valor, const char* oQueSao, const char* seNenhuma, char* destino,
                               size_t tamanho) {
  if (valor <= 0) {
    snprintf(destino, tamanho, "%s", seNenhuma);
    return;
  }
  char texto[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor * MOTOR_INTERVALO_S * 1000LL, texto, sizeof(texto));
  snprintf(destino, tamanho, "%ld %s, %s", (long)valor, oQueSao, texto);
}

static void aeTraduzirSemDados(int32_t valor, char* destino, size_t tamanho) {
  aeTraduzirPosicoes(valor, "antes do primeiro poste", "dados desde o início", destino, tamanho);
}

static void aeTraduzirComLacunas(int32_t valor, char* destino, size_t tamanho) {
  aeTraduzirPosicoes(valor, "em falta", "sem lacunas", destino, tamanho);
}

static void aeTraduzirLacuna(int32_t valor, char* destino, size_t tamanho) {
  char texto[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)valor * 1000LL, texto, sizeof(texto));
  snprintf(destino, tamanho, "a Base faltou %s", texto);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void agregacaoEnergiaIniciar() {
  estadoDaTarefa.iniciar();
  aeTrancaDoAnel = xSemaphoreCreateMutex();
  REGISTO_DA_TAREFA.aplicarIniciais(&aeTrabalho);
  aeLigarCampos();

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_AGREGACAO_ENERGIA);
  }

  //  Os anéis e os dias típicos vivem na PSRAM; sem ela, na interna. Sem
  //  nenhuma, a série trabalha sem eles: sem média, sem estimativa, e com as
  //  lacunas sempre a potência constante.
  for (uint8_t s = 0; s < NUMERO_DE_SERIES_DA_ENERGIA; s++) {
    const size_t bytes = sizeof(CasaDoAnel) * NUMERO_DE_CASAS_DO_ANEL;
    aeAneis[s] = static_cast<CasaDoAnel*>(heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (aeAneis[s] == nullptr) aeAneis[s] = static_cast<CasaDoAnel*>(heap_caps_calloc(1, bytes, MALLOC_CAP_8BIT));
    aeDiasTipicos[s] =
        static_cast<DiaTipico*>(heap_caps_calloc(1, sizeof(DiaTipico), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (aeDiasTipicos[s] == nullptr) {
      aeDiasTipicos[s] = static_cast<DiaTipico*>(heap_caps_calloc(1, sizeof(DiaTipico), MALLOC_CAP_8BIT));
    }
  }

  LOGS_REGISTAR_TRADUTOR(LOG_TOTALIZADOR_DESCONTINUO,           aeTraduzirImportada);
  LOGS_REGISTAR_TRADUTOR(LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO, aeTraduzirExportada);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_INICIADA,             aeTraduzirIniciada);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_CONCLUIDA,            aeTraduzirConcluida);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_SEM_DADOS,            aeTraduzirSemDados);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_COM_LACUNAS,          aeTraduzirComLacunas);
  LOGS_REGISTAR_TRADUTOR(LOG_LACUNA_REPARTIDA,                  aeTraduzirLacuna);

  consolaRegistarComando("anel", aeComandoAnel,
                         "os quartos de hora do anel da agregacao_energia\n"
                         "anel                    os 12 mais recentes da série total\n"
                         "  serie=l1              a série: total, l1, l2 ou l3\n"
                         "  quantos=N             quantos quartos, até 96 (um dia)\n"
                         "  saltar=N              salta os N mais recentes: saltar=96\n"
                         "                        quantos=96 é o dia de ontem");

  estadoDaTarefa.publicar(aeTrabalho);

  if (xTaskCreatePinnedToCore(agregacaoEnergiaTarefa, "agregacao_energia", PILHA_DA_AGREGACAO_ENERGIA, nullptr,
                              PRIORIDADE_DA_AGREGACAO_ENERGIA, &agregacaoEnergiaHandle,
                              NUCLEO_DA_AGREGACAO_ENERGIA) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_AGREGACAO_ENERGIA);
  }
}
