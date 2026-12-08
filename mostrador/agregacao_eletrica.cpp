// ============================================================================
//  agregacao_eletrica.cpp — A tensão e a aparente no tempo, e o ICP
//
//  PAPEL
//    Dá ao motor elétrico (motor_eletrico.h) as leituras do codec_mundo — a
//    tensão de cada fase e a aparente de cada série —, e recebe dele os
//    minutos e os extremos de 5 min que fecham: entrega-os ao armazenamento,
//    e soma-os aos resumos dos dias, de onde tira os indicadores de hoje e
//    dos últimos 30 dias. Ao lado, a potência ativa mínima do dia e o ICP
//    simulado pela curva de disparo do contador.
//
//  OS FICHEIROS SÃO DO ARMAZENAMENTO: entrega um registo por minuto (as
//  médias) e um por 5 min (os extremos), e no arranque lê os dos últimos 30
//  dias. Gravar de minuto a minuto faz um corte de energia perder no máximo
//  um minuto de médias e 5 min de extremos; os extremos perdidos tiram-se,
//  na reconstrução, das médias desses minutos. Num reinício anunciado, o
//  minuto e os 5 min que vão a meio gravam-se antes, nas posições deles, e o
//  arranque seguinte retoma-os.
//
//  O EXCESSO NO ICP. Quando o contador abre o ICP, o Mostrador fica sem
//  corrente, e o que estava por gravar perde-se. Por isso o excesso e o fim
//  dele são EVENTO, que a logs grava logo; e os extremos dos 5 min em curso
//  gravam-se durante o excesso, sempre que a máxima da aparente sobe, para o
//  ficheiro a ter quando a luz cai. Julgar se um corte foi o ICP é da
//  página, com as médias dos ficheiros: o produto mostra só o que existe.
//
//  CADÊNCIA
//    500 ms em regime, mais depressa do que a Base lê, para não deixar escapar
//    nenhuma leitura; 1 s à espera.
// ============================================================================

#include "agregacao_eletrica.h"
#include "motor_eletrico.h"
#include "registo.h"
#include "logs.h"
#include "valores.h"
#include "configuracao.h"
#include "armazenamento.h"
#include "codec_mundo.h"
#include "sondagem_mundo.h"
#include "relogio.h"
#include "sistema.h"

#include <esp_heap_caps.h>

#define LISTA_DADOS     "agregacao_eletrica_dados.h"
#define ESTADO          EstadoAgregacaoEletrica
#define NOME_DA_TAREFA  "agregacao_eletrica"
#define BLOCO_DA_TAREFA BLOCO_DA_AGREGACAO_ELETRICA
#define ESTADO_NA_PSRAM true
#include "gerar_tabela.h"

static TaskHandle_t agregacaoEletricaHandle = nullptr;

// ---------------------------------------------------------------------------
//  Medidas
// ---------------------------------------------------------------------------

static const int64_t AEL_CADENCIA_EM_REGIME_MS = 500LL;
static const int64_t AEL_CADENCIA_A_ESPERA_MS  = 1000LL;

//  Uma leitura mais velha do que isto não entra em nada: os intervalos a que
//  pertencia já fecharam pelo relógio.
static const int64_t AEL_IDADE_MAXIMA_DA_LEITURA_S = 2LL * ELETRICO_INTERVALO_S;

//  A reconstrução lê aos blocos de 240 registos: quatro horas de minutos.
static const uint16_t AEL_REGISTOS_POR_BLOCO = 240;

//  O /fantasma.json cabe nisto: dois grupos de quatro pares, uns 300 B.
static const size_t AEL_TAMANHO_DO_FANTASMA = 512;

//  O valor dos logs do ICP: série × isto + o resto.
static const int32_t AEL_ESCALA_DA_SERIE_NO_LOG = 1000000;

// ---------------------------------------------------------------------------
//  O estado de trabalho e o motor
// ---------------------------------------------------------------------------

static EstadoAgregacaoEletrica& aelTrabalho = reservarNaPsram<EstadoAgregacaoEletrica>();
static MotorEletrico           aelMotor;
static ResumoDoDia*            aelDias  = nullptr;   // ELETRICO_DIAS_DOS_RESUMOS, na PSRAM
static uint8_t*                aelBloco = nullptr;   // a reconstrução, na PSRAM
static size_t                  aelTamanhoDoBloco = 0;

//  Do mundo, fixados ao entrar em regime: o mundo não muda em execução.
static bool    aelTrifasico   = false;
static int64_t aelContratada  = 0;    // VA
static int64_t aelLimitePorFase = 0;  // VA; a zero, o ICP não controla as fases
static uint8_t aelTolerancia  = 0;    // décimas, a do mundo

//  O instante da última leitura vista de cada canal.
static int64_t aelUltimaTensao[ELETRICO_FASES];
static int64_t aelUltimaAparente[ELETRICO_SERIES];
static int64_t aelUltimaAtiva[ELETRICO_SERIES];
static int64_t aelUltimaDoIcp[ELETRICO_SERIES];

static ContadorDoIcp aelIcp[ELETRICO_SERIES];

//  A janela das horas a que pertence a potência mínima em curso de cada
//  série: a data legal em que ela começou. 0 = nenhuma em curso.
static int32_t aelJanelaDaPotenciaMinima[ELETRICO_SERIES];

//  A potência mínima mudou desde a última gravação do /fantasma.json, e a
//  hora legal dessa gravação (-1 sem nenhuma neste arranque).
static bool   aelFantasmaPorGravar        = false;
static int8_t aelHoraDaGravacaoDoFantasma = -1;

//  O reinício anunciado: em regime há contas a meio, e entregam-se uma vez.
//  Lidas pelo sistema, na tarefa dele: cada uma lê-se numa instrução.
static volatile bool aelEmRegime          = false;
static volatile bool aelParciaisEntregues = false;

static uint32_t aelLeiturasVelhas    = 0;
static uint32_t aelRegistosEntregues = 0;
static uint32_t aelRegistosRecusados = 0;

// ---------------------------------------------------------------------------
//  Os campos, pelo índice
// ---------------------------------------------------------------------------
//  Os indicadores são gerados; chega-se a eles pelo âmbito, pela série e pelo
//  indicador, a partir da tabela: o número diz o lugar, e a posição diz onde
//  está o campo. Os outros ligam-se à mão. Preenche-se uma vez, no Iniciar().

typedef Dado<uint16_t, true>       CampoDaTensao;
typedef Dado<uint32_t, true>       CampoDaAparente;
typedef Dado<uint16_t, false>      CampoDecimas;
typedef Dado<uint32_t, false>      CampoVa;
typedef Dado<OrigemDoValor, false> CampoDaOrigem;
typedef Dado<SentidoDaAparente, false> CampoDoSentido;

static void* aelIndicador[NUMERO_DE_AMBITOS_ELETRICOS][ELETRICO_SERIES][NUMEROS_POR_SERIE_ELETRICA];

static CampoDecimas*            aelUltimoMinutoTensao[ELETRICO_FASES];
static CampoVa*                 aelUltimoMinutoAparente[ELETRICO_SERIES];
static CampoDecimas*            aelUltimosExtremosTensaoMinima[ELETRICO_FASES];
static CampoDecimas*            aelUltimosExtremosTensaoMaxima[ELETRICO_FASES];
static CampoVa*                 aelUltimosExtremosAparenteMaxima[ELETRICO_SERIES];
static Dado<int32_t, true>*     aelMinimaFechada[ELETRICO_SERIES];
static CampoDaOrigem*           aelOrigemDaMinimaFechada[ELETRICO_SERIES];
static Dado<int32_t, true>*     aelMinimaEmCurso[ELETRICO_SERIES];
static CampoDaOrigem*           aelOrigemDaMinimaEmCurso[ELETRICO_SERIES];
static Dado<bool, false>*       aelEmExcesso[ELETRICO_SERIES];
static Dado<int64_t, false>*    aelDisparoPrevisto[ELETRICO_SERIES];

static void aelLigarCampos() {
  memset(aelIndicador, 0, sizeof(aelIndicador));
  uint8_t* base = reinterpret_cast<uint8_t*>(&aelTrabalho);
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    const LinhaDado& l = TABELA_DE_DADOS[i];
    if (l.numero < INICIO_DOS_INDICADORES_ELETRICOS) continue;
    uint16_t      resto  = (uint16_t)(l.numero - INICIO_DOS_INDICADORES_ELETRICOS);
    const uint8_t ambito = (uint8_t)(resto / NUMEROS_POR_AMBITO_ELETRICO);
    resto               %= NUMEROS_POR_AMBITO_ELETRICO;
    const uint8_t serie  = (uint8_t)(resto / NUMEROS_POR_SERIE_ELETRICA);
    const uint8_t ind    = (uint8_t)(resto % NUMEROS_POR_SERIE_ELETRICA);
    if (ambito >= NUMERO_DE_AMBITOS_ELETRICOS || serie >= ELETRICO_SERIES) continue;
    aelIndicador[ambito][serie][ind] = base + l.posicao;
  }

  EstadoAgregacaoEletrica& d = aelTrabalho;
  aelUltimoMinutoTensao[0] = &d.ultimoMinutoTensaoL1;
  aelUltimoMinutoTensao[1] = &d.ultimoMinutoTensaoL2;
  aelUltimoMinutoTensao[2] = &d.ultimoMinutoTensaoL3;
  aelUltimoMinutoAparente[SERIE_TOTAL] = &d.ultimoMinutoAparente;
  aelUltimoMinutoAparente[SERIE_L1]    = &d.ultimoMinutoAparenteL1;
  aelUltimoMinutoAparente[SERIE_L2]    = &d.ultimoMinutoAparenteL2;
  aelUltimoMinutoAparente[SERIE_L3]    = &d.ultimoMinutoAparenteL3;

  aelUltimosExtremosTensaoMinima[0] = &d.ultimosExtremosTensaoMinimaL1;
  aelUltimosExtremosTensaoMinima[1] = &d.ultimosExtremosTensaoMinimaL2;
  aelUltimosExtremosTensaoMinima[2] = &d.ultimosExtremosTensaoMinimaL3;
  aelUltimosExtremosTensaoMaxima[0] = &d.ultimosExtremosTensaoMaximaL1;
  aelUltimosExtremosTensaoMaxima[1] = &d.ultimosExtremosTensaoMaximaL2;
  aelUltimosExtremosTensaoMaxima[2] = &d.ultimosExtremosTensaoMaximaL3;
  aelUltimosExtremosAparenteMaxima[SERIE_TOTAL] = &d.ultimosExtremosAparenteMaxima;
  aelUltimosExtremosAparenteMaxima[SERIE_L1]    = &d.ultimosExtremosAparenteMaximaL1;
  aelUltimosExtremosAparenteMaxima[SERIE_L2]    = &d.ultimosExtremosAparenteMaximaL2;
  aelUltimosExtremosAparenteMaxima[SERIE_L3]    = &d.ultimosExtremosAparenteMaximaL3;

  aelMinimaFechada[SERIE_TOTAL]         = &d.potenciaAtivaMinimaDaJanelaFechada;
  aelMinimaFechada[SERIE_L1]            = &d.potenciaAtivaMinimaDaJanelaFechadaL1;
  aelMinimaFechada[SERIE_L2]            = &d.potenciaAtivaMinimaDaJanelaFechadaL2;
  aelMinimaFechada[SERIE_L3]            = &d.potenciaAtivaMinimaDaJanelaFechadaL3;
  aelOrigemDaMinimaFechada[SERIE_TOTAL] = &d.potenciaAtivaMinimaDaJanelaFechadaOrigem;
  aelOrigemDaMinimaFechada[SERIE_L1]    = &d.potenciaAtivaMinimaDaJanelaFechadaL1Origem;
  aelOrigemDaMinimaFechada[SERIE_L2]    = &d.potenciaAtivaMinimaDaJanelaFechadaL2Origem;
  aelOrigemDaMinimaFechada[SERIE_L3]    = &d.potenciaAtivaMinimaDaJanelaFechadaL3Origem;
  aelMinimaEmCurso[SERIE_TOTAL]         = &d.potenciaAtivaMinimaDaJanelaEmCurso;
  aelMinimaEmCurso[SERIE_L1]            = &d.potenciaAtivaMinimaDaJanelaEmCursoL1;
  aelMinimaEmCurso[SERIE_L2]            = &d.potenciaAtivaMinimaDaJanelaEmCursoL2;
  aelMinimaEmCurso[SERIE_L3]            = &d.potenciaAtivaMinimaDaJanelaEmCursoL3;
  aelOrigemDaMinimaEmCurso[SERIE_TOTAL] = &d.potenciaAtivaMinimaDaJanelaEmCursoOrigem;
  aelOrigemDaMinimaEmCurso[SERIE_L1]    = &d.potenciaAtivaMinimaDaJanelaEmCursoL1Origem;
  aelOrigemDaMinimaEmCurso[SERIE_L2]    = &d.potenciaAtivaMinimaDaJanelaEmCursoL2Origem;
  aelOrigemDaMinimaEmCurso[SERIE_L3]    = &d.potenciaAtivaMinimaDaJanelaEmCursoL3Origem;

  aelEmExcesso[SERIE_TOTAL]       = &d.emExcessoNoIcp;
  aelEmExcesso[SERIE_L1]          = &d.emExcessoNoIcpL1;
  aelEmExcesso[SERIE_L2]          = &d.emExcessoNoIcpL2;
  aelEmExcesso[SERIE_L3]          = &d.emExcessoNoIcpL3;
  aelDisparoPrevisto[SERIE_TOTAL] = &d.disparoDoIcpPrevistoEmMs;
  aelDisparoPrevisto[SERIE_L1]    = &d.disparoDoIcpPrevistoL1EmMs;
  aelDisparoPrevisto[SERIE_L2]    = &d.disparoDoIcpPrevistoL2EmMs;
  aelDisparoPrevisto[SERIE_L3]    = &d.disparoDoIcpPrevistoL3EmMs;
}

// ---------------------------------------------------------------------------
//  Contas pequenas
// ---------------------------------------------------------------------------

static int32_t aelParaInt32(int64_t valor) {
  if (valor > (int64_t)INT32_MAX) return INT32_MAX;
  if (valor < (int64_t)INT32_MIN) return INT32_MIN;
  return (int32_t)valor;
}

//  O valor de um log do ICP: a série e o resto, com o resto limitado.
static int32_t aelValorDoLog(uint8_t serie, int64_t resto) {
  if (resto < 0) resto = 0;
  if (resto >= AEL_ESCALA_DA_SERIE_NO_LOG) resto = AEL_ESCALA_DA_SERIE_NO_LOG - 1;
  return (int32_t)serie * AEL_ESCALA_DA_SERIE_NO_LOG + (int32_t)resto;
}

//  Big-endian, como o contador os dá.
static void aelEscrever16(uint8_t* destino, uint16_t valor) {
  destino[0] = (uint8_t)(valor >> 8);
  destino[1] = (uint8_t)(valor);
}

static void aelEscrever32(uint8_t* destino, uint32_t valor) {
  destino[0] = (uint8_t)(valor >> 24);
  destino[1] = (uint8_t)(valor >> 16);
  destino[2] = (uint8_t)(valor >> 8);
  destino[3] = (uint8_t)(valor);
}

static uint16_t aelLer16(const uint8_t* origem) { return (uint16_t)(((uint16_t)origem[0] << 8) | origem[1]); }

static uint32_t aelLer32(const uint8_t* origem) {
  return ((uint32_t)origem[0] << 24) | ((uint32_t)origem[1] << 16) | ((uint32_t)origem[2] << 8) |
         (uint32_t)origem[3];
}

//  Um extremo de um ficheiro: o valor e o início do intervalo dele.
static ExtremoEletrico aelExtremoDoFicheiro(uint32_t valor, uint32_t semValor, int64_t utc) {
  ExtremoEletrico e = {};
  if (valor == semValor) return e;
  e.existe = true;
  e.valor  = valor;
  e.utc    = utc;
  return e;
}

//  O nascimento de um extremo: o instante da leitura, ou o do início do
//  intervalo, se veio de um ficheiro.
static int64_t aelNascimento(const ExtremoEletrico& e) {
  if (e.instanteEmMs != 0) return e.instanteEmMs;
  int64_t instante = 0;
  relogioInstanteDe(e.utc, instante);
  return instante;
}

static FamiliaDeRegisto aelFamiliaDosMinutos() { return aelTrifasico ? FAMILIA_TRI_ELETRICO : FAMILIA_MONO_ELETRICO; }
static FamiliaDeRegisto aelFamiliaDosExtremos() { return aelTrifasico ? FAMILIA_TRI_EXTREMOS : FAMILIA_MONO_EXTREMOS; }

static uint8_t aelTamanhoDosMinutos() {
  return aelTrifasico ? TAMANHO_DO_REGISTO_TRI_ELETRICO : TAMANHO_DO_REGISTO_MONO_ELETRICO;
}

static uint8_t aelTamanhoDosExtremos() {
  return aelTrifasico ? TAMANHO_DO_REGISTO_TRI_EXTREMOS : TAMANHO_DO_REGISTO_MONO_EXTREMOS;
}

// ---------------------------------------------------------------------------
//  Os registos, de e para os ficheiros
// ---------------------------------------------------------------------------
//  armazenamento.h tem a forma de cada um. A aparente total do trifásico não
//  se guarda no minuto: é a soma das fases, e refaz-se ao ler.

static uint32_t aelAparenteDoMinuto(const MinutoEletrico& m, uint8_t serie) {
  if (!m.temAparente[serie]) return REGISTO_SEM_VALOR;
  return eletricoJuntarAparente(m.importada[serie], m.exportada[serie], m.segundosAImportar[serie]);
}

static bool aelLerAparenteDoMinuto(const uint8_t* bytes, uint8_t serie, MinutoEletrico& m) {
  if (!eletricoSepararAparente(aelLer32(bytes), m.importada[serie], m.exportada[serie],
                               m.segundosAImportar[serie])) {
    return false;
  }
  m.temAparente[serie] = true;
  m.aparente[serie]    = m.importada[serie] + m.exportada[serie];
  return true;
}

static uint32_t aelAparenteDosExtremos(const ExtremosEletricos& x, uint8_t serie) {
  const ExtremoEletrico& importada = x.importadaMaxima[serie];
  const ExtremoEletrico& exportada = x.exportadaMaxima[serie];
  if (!importada.existe && !exportada.existe) return REGISTO_SEM_VALOR;
  const uint32_t i = importada.existe ? importada.valor : 0;
  const uint32_t e = exportada.existe ? exportada.valor : 0;
  const bool     comTotal = aelTrifasico && serie == SERIE_TOTAL && x.totalMaximo.existe;
  return eletricoJuntarAparente(i, e, comTotal ? eletricoPontoDoTotal(i, e, x.totalMaximo.valor) : SEGUNDOS_SEM_VALOR);
}

static void aelMontarMinuto(const MinutoEletrico& m, uint8_t* bytes) {
  if (!aelTrifasico) {
    aelEscrever16(bytes, m.temTensao[0] ? m.tensao[0] : REGISTO_SEM_VALOR_16);
    aelEscrever32(bytes + 2, aelAparenteDoMinuto(m, SERIE_TOTAL));
    return;
  }
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    aelEscrever16(bytes + 2 * f, m.temTensao[f] ? m.tensao[f] : REGISTO_SEM_VALOR_16);
    aelEscrever32(bytes + 6 + 4 * f, aelAparenteDoMinuto(m, (uint8_t)(SERIE_L1 + f)));
  }
}

//  Falso se o registo não tem valor nenhum.
static bool aelDescodificarMinuto(const uint8_t* bytes, int64_t utc, MinutoEletrico& m) {
  m     = MinutoEletrico();
  m.utc = utc;
  bool algum = false;
  if (!aelTrifasico) {
    const uint16_t v = aelLer16(bytes);
    if (v != REGISTO_SEM_VALOR_16) {
      m.temTensao[0] = algum = true;
      m.tensao[0]    = v;
    }
    if (aelLerAparenteDoMinuto(bytes + 2, SERIE_TOTAL, m)) algum = true;
    return algum;
  }
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    const uint16_t v = aelLer16(bytes + 2 * f);
    if (v != REGISTO_SEM_VALOR_16) {
      m.temTensao[f] = algum = true;
      m.tensao[f]    = v;
    }
    if (aelLerAparenteDoMinuto(bytes + 6 + 4 * f, (uint8_t)(SERIE_L1 + f), m)) algum = true;
  }
  eletricoTotalDasFases(m);
  return algum;
}

static void aelMontarExtremos(const ExtremosEletricos& x, uint8_t* bytes) {
  auto tensao = [](const ExtremoEletrico& e) { return e.existe ? (uint16_t)e.valor : REGISTO_SEM_VALOR_16; };
  if (!aelTrifasico) {
    aelEscrever16(bytes, tensao(x.tensaoMinima[0]));
    aelEscrever16(bytes + 2, tensao(x.tensaoMaxima[0]));
    aelEscrever32(bytes + 4, aelAparenteDosExtremos(x, SERIE_TOTAL));
    return;
  }
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    aelEscrever16(bytes + 4 * f, tensao(x.tensaoMinima[f]));
    aelEscrever16(bytes + 4 * f + 2, tensao(x.tensaoMaxima[f]));
    aelEscrever32(bytes + 12 + 4 * f, aelAparenteDosExtremos(x, (uint8_t)(SERIE_L1 + f)));
  }
  aelEscrever32(bytes + 24, aelAparenteDosExtremos(x, SERIE_TOTAL));
}

static void aelLerAparenteDosExtremos(const uint8_t* bytes, uint8_t serie, int64_t utc, ExtremosEletricos& x) {
  uint32_t importada = 0, exportada = 0;
  uint8_t  ponto     = 0;
  if (!eletricoSepararAparente(aelLer32(bytes), importada, exportada, ponto)) return;
  x.importadaMaxima[serie] = aelExtremoDoFicheiro(importada, REGISTO_SEM_VALOR, utc);
  x.exportadaMaxima[serie] = aelExtremoDoFicheiro(exportada, REGISTO_SEM_VALOR, utc);
  if (serie == SERIE_TOTAL) {
    x.totalMaximo = aelExtremoDoFicheiro(eletricoTotalDoPonto(importada, exportada, ponto), REGISTO_SEM_VALOR, utc);
  }
}

static bool aelDescodificarExtremos(const uint8_t* bytes, int64_t utc, ExtremosEletricos& x) {
  x     = ExtremosEletricos();
  x.utc = utc;
  if (!aelTrifasico) {
    x.tensaoMinima[0] = aelExtremoDoFicheiro(aelLer16(bytes), REGISTO_SEM_VALOR_16, utc);
    x.tensaoMaxima[0] = aelExtremoDoFicheiro(aelLer16(bytes + 2), REGISTO_SEM_VALOR_16, utc);
    aelLerAparenteDosExtremos(bytes + 4, SERIE_TOTAL, utc, x);
  } else {
    for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
      x.tensaoMinima[f] = aelExtremoDoFicheiro(aelLer16(bytes + 4 * f), REGISTO_SEM_VALOR_16, utc);
      x.tensaoMaxima[f] = aelExtremoDoFicheiro(aelLer16(bytes + 4 * f + 2), REGISTO_SEM_VALOR_16, utc);
      aelLerAparenteDosExtremos(bytes + 12 + 4 * f, (uint8_t)(SERIE_L1 + f), utc, x);
    }
    aelLerAparenteDosExtremos(bytes + 24, SERIE_TOTAL, utc, x);
  }
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (x.tensaoMinima[f].existe || x.tensaoMaxima[f].existe) return true;
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (x.importadaMaxima[s].existe) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
//  As ligações do motor
// ---------------------------------------------------------------------------

static bool aelHoraLegal(void*, int64_t utc, HoraLegalDoMotor& destino) {
  HoraLegal h = {};
  if (!relogioParaHoraLegal(utc, h)) return false;
  destino.ano     = (int32_t)h.ano;
  destino.mes     = h.mes;
  destino.dia     = h.dia;
  destino.hora    = h.hora;
  destino.minuto  = h.minuto;
  destino.segundo = h.segundo;
  return true;
}

static void aelEntregar(FamiliaDeRegisto familia, int64_t utc, const uint8_t* bytes, uint8_t tamanho) {
  if (armazenamentoGravarRegisto(familia, utc, bytes, tamanho)) aelRegistosEntregues++;
  else                                                          aelRegistosRecusados++;
}

static const LigacoesDoMotorEletrico& aelLigacoes();

static void aelMinutoFechado(void*, const MinutoEletrico& m) {
  uint8_t bytes[TAMANHO_DO_REGISTO_TRI_ELETRICO];
  aelMontarMinuto(m, bytes);
  aelEntregar(aelFamiliaDosMinutos(), m.utc, bytes, aelTamanhoDosMinutos());
  eletricoSomarMinuto(aelDias, aelLigacoes(), m);

  EstadoAgregacaoEletrica& d = aelTrabalho;
  d.ultimoMinutoFechadoInicioEmUtc.definir(m.utc);
  d.ultimoMinutoFechadoFimEmUtc.definir(m.utc + ELETRICO_MINUTO_S - 1);
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (m.temTensao[f]) aelUltimoMinutoTensao[f]->definir(m.tensao[f]);
    else                aelUltimoMinutoTensao[f]->semValor();
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (m.temAparente[s]) aelUltimoMinutoAparente[s]->definir(m.aparente[s]);
    else                  aelUltimoMinutoAparente[s]->semValor();
  }
}

static void aelExtremosFechados(void*, const ExtremosEletricos& x) {
  uint8_t bytes[TAMANHO_DO_REGISTO_TRI_EXTREMOS];
  aelMontarExtremos(x, bytes);
  aelEntregar(aelFamiliaDosExtremos(), x.utc, bytes, aelTamanhoDosExtremos());
  eletricoSomarExtremos(aelDias, aelLigacoes(), x);

  EstadoAgregacaoEletrica& d = aelTrabalho;
  d.ultimosExtremosFechadosInicioEmUtc.definir(x.utc);
  d.ultimosExtremosFechadosFimEmUtc.definir(x.utc + ELETRICO_INTERVALO_S - 1);
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (x.tensaoMinima[f].existe) aelUltimosExtremosTensaoMinima[f]->definir((uint16_t)x.tensaoMinima[f].valor);
    else                          aelUltimosExtremosTensaoMinima[f]->semValor();
    if (x.tensaoMaxima[f].existe) aelUltimosExtremosTensaoMaxima[f]->definir((uint16_t)x.tensaoMaxima[f].valor);
    else                          aelUltimosExtremosTensaoMaxima[f]->semValor();
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    const ExtremoEletrico maxima = eletricoAparenteMaxima(x, s, aelLigacoes().contaExportacao);
    if (maxima.existe) aelUltimosExtremosAparenteMaxima[s]->definir(maxima.valor);
    else               aelUltimosExtremosAparenteMaxima[s]->semValor();
  }
}

//  Só o contaExportacao muda, e só no arranque: vem do parâmetro (aelPreparar).
static LigacoesDoMotorEletrico aelLigacoesDoMotor = {nullptr, aelHoraLegal, aelMinutoFechado, aelExtremosFechados};

static const LigacoesDoMotorEletrico& aelLigacoes() { return aelLigacoesDoMotor; }

// ---------------------------------------------------------------------------
//  Os indicadores
// ---------------------------------------------------------------------------

template <typename T>
static T* aelCampo(uint8_t ambito, uint8_t serie, uint8_t indicador) {
  return static_cast<T*>(aelIndicador[ambito][serie][indicador]);
}

//  Uma série que o contador em vigor não tem fica sem valor, e não com o 0 %
//  que a conta daria.
static void aelDefinirDecimas(CampoDecimas* campo, int16_t decimas) {
  if (campo == nullptr) return;
  if (decimas < 0 || !campo->existeNoContadorFuncao()) campo->semValor();
  else             campo->definir((uint16_t)decimas);
}

static void aelDefinirOrigem(CampoDaOrigem* campo, const ExtremoEletrico& e) {
  if (campo == nullptr) return;
  if (e.existe) campo->definir(e.adaptado ? VALOR_ADAPTADO : (e.medido ? VALOR_MEDIDO : VALOR_RECONSTRUIDO));
  else          campo->semValor();
}

static void aelDefinirTensao(CampoDaTensao* campo, const ExtremoEletrico& e) {
  if (campo == nullptr) return;
  if (e.existe) campo->definir((uint16_t)e.valor, aelNascimento(e));
  else          campo->semValor();
}

static void aelPublicarIndicadores(int64_t agoraUtc) {
  for (uint8_t a = 0; a < NUMERO_DE_AMBITOS_ELETRICOS; a++) {
    IndicadoresEletricos r;
    eletricoIndicadores(aelDias, aelLigacoes(), DIAS_DOS_AMBITOS_ELETRICOS[a], agoraUtc, &aelMotor, r);
    Dado<int64_t, false>& inicio =
        (a == AMBITO_ELETRICO_HOJE) ? aelTrabalho.hojeInicioEmUtc : aelTrabalho.ultimos30DiasInicioEmUtc;
    if (r.inicioUtc > 0) inicio.definir(r.inicioUtc);
    else                 inicio.semValor();

    for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
      const uint8_t              s = (uint8_t)(SERIE_L1 + f);
      const IndicadoresDaTensao& t = r.tensao[f];
      aelDefinirTensao(aelCampo<CampoDaTensao>(a, s, INDICADOR_TENSAO_MINIMA), t.minima);
      aelDefinirOrigem(aelCampo<CampoDaOrigem>(a, s, INDICADOR_TENSAO_MINIMA_ORIGEM), t.minima);
      aelDefinirTensao(aelCampo<CampoDaTensao>(a, s, INDICADOR_TENSAO_MAXIMA), t.maxima);
      aelDefinirOrigem(aelCampo<CampoDaOrigem>(a, s, INDICADOR_TENSAO_MAXIMA_ORIGEM), t.maxima);
      CampoDecimas* media = aelCampo<CampoDecimas>(a, s, INDICADOR_TENSAO_MEDIA);
      if (media != nullptr) {
        if (t.temMedia) media->definir(t.media);
        else            media->semValor();
      }
      aelDefinirDecimas(aelCampo<CampoDecimas>(a, s, INDICADOR_TEMPO_CONHECIDO_TENSAO_MINIMA), t.conhecidoDosExtremos);
      aelDefinirDecimas(aelCampo<CampoDecimas>(a, s, INDICADOR_TEMPO_CONHECIDO_TENSAO_MAXIMA), t.conhecidoDosExtremos);
      aelDefinirDecimas(aelCampo<CampoDecimas>(a, s, INDICADOR_TEMPO_CONHECIDO_TENSAO_MEDIA), t.conhecidoDaMedia);
    }

    for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
      const IndicadoresDaAparente& p      = r.aparente[s];
      CampoDaAparente*             maxima = aelCampo<CampoDaAparente>(a, s, INDICADOR_APARENTE_MAXIMA);
      if (maxima != nullptr) {
        if (p.maxima.existe) maxima->definir(p.maxima.valor, aelNascimento(p.maxima));
        else                 maxima->semValor();
      }
      aelDefinirOrigem(aelCampo<CampoDaOrigem>(a, s, INDICADOR_APARENTE_MAXIMA_ORIGEM), p.maxima);
      CampoDoSentido* sentido = aelCampo<CampoDoSentido>(a, s, INDICADOR_APARENTE_MAXIMA_SENTIDO);
      if (sentido != nullptr) {
        if (p.maxima.existe) sentido->definir(p.maxima.injetada ? APARENTE_INJETADA : APARENTE_CONSUMIDA);
        else                 sentido->semValor();
      }
      CampoVa* media = aelCampo<CampoVa>(a, s, INDICADOR_APARENTE_MEDIA);
      if (media != nullptr) {
        if (p.temMedia) media->definir(p.media);
        else            media->semValor();
      }
      aelDefinirDecimas(aelCampo<CampoDecimas>(a, s, INDICADOR_TEMPO_CONHECIDO_APARENTE_MAXIMA), p.conhecidoDaMaxima);
      aelDefinirDecimas(aelCampo<CampoDecimas>(a, s, INDICADOR_TEMPO_CONHECIDO_APARENTE_MEDIA), p.conhecidoDaMedia);
    }
  }
}

// ---------------------------------------------------------------------------
//  A potência ativa mínima
// ---------------------------------------------------------------------------

//  A data legal em que começou a janela das horas a que este UTC pertence;
//  zero fora dela, ou sem hora legal.
static int32_t aelJanelaDe(int64_t utc) {
  HoraLegalDoMotor h = {};
  if (!aelHoraLegal(nullptr, utc, h)) return 0;
  return eletricoDataDaJanelaHoraria(aelTrabalho.inicioDaMedicaoDaPotenciaAtivaMinima.valor,
                                     aelTrabalho.fimDaMedicaoDaPotenciaAtivaMinima.valor, h);
}

//  Fecha a janela em curso de uma série: a mínima dela passa para a da
//  janela fechada, com o nascimento e a origem, e a em curso fica sem
//  valor. Uma janela sem nenhum valor deixa a fechada como estava.
static void aelFecharJanelaDaMinima(uint8_t serie) {
  Dado<int32_t, true>& emCurso = *aelMinimaEmCurso[serie];
  if (emCurso.valorJaExisteFuncao()) {
    aelMinimaFechada[serie]->definir(emCurso.valor, emCurso.nascimento);
    aelOrigemDaMinimaFechada[serie]->definir(aelOrigemDaMinimaEmCurso[serie]->valor);
    aelFantasmaPorGravar = true;
  }
  emCurso.semValor();
  aelOrigemDaMinimaEmCurso[serie]->semValor();
  aelJanelaDaPotenciaMinima[serie] = 0;
}

//  Um valor para a mínima de uma série. Fora da janela, fecha a em curso;
//  numa janela nova, fecha a anterior e recomeça a conta; dentro dela, fica
//  a menor. Uma medida menor que a lida do /fantasma.json passa a origem a
//  medida.
static void aelSomarPotenciaMinima(uint8_t serie, int64_t utc, int64_t valor, int64_t instanteEmMs,
                                   OrigemDoValor origem) {
  const int32_t janela = aelJanelaDe(utc);
  if (janela != aelJanelaDaPotenciaMinima[serie]) aelFecharJanelaDaMinima(serie);
  if (janela == 0) return;

  Dado<int32_t, true>& minima = *aelMinimaEmCurso[serie];
  if (minima.valorJaExisteFuncao() && valor >= minima.valor) return;
  minima.definir(aelParaInt32(valor), instanteEmMs);
  aelOrigemDaMinimaEmCurso[serie]->definir(origem);
  aelJanelaDaPotenciaMinima[serie] = janela;
  aelFantasmaPorGravar             = true;
}

//  O /fantasma.json: a fechada e a em curso, cada uma com o valor e o UTC do
//  nascimento de cada série ("total", "L1", "L2", "L3"; null sem valor ou sem
//  a série), e a em curso com a data legal em que a janela dela começou. Só
//  a ativa serve: a aparente dos aparelhos em espera chega ao dobro dela, e
//  por isso não há reconstrução dos ficheiros. Grava-se de hora a hora
//  enquanto muda, no fecho da janela e antes de um reinício anunciado.
static const char* const AEL_NOMES_DAS_SERIES[ELETRICO_SERIES] = {"total", "L1", "L2", "L3"};
static bool aelSerieExiste(uint8_t serie);

static void aelEscreverPar(JsonObject grupo, uint8_t serie, const Dado<int32_t, true>& minima) {
  int64_t utc = 0;
  if (!aelSerieExiste(serie) || !minima.valorJaExisteFuncao() || !relogioUtcDe(minima.nascimento, utc)) {
    grupo[AEL_NOMES_DAS_SERIES[serie]] = nullptr;
    return;
  }
  JsonObject par = grupo[AEL_NOMES_DAS_SERIES[serie]].to<JsonObject>();
  par["valor"]   = minima.valor;
  par["utc"]     = utc;
}

static void aelGravarFantasma(int8_t hora) {
  JsonDocument doc;
  JsonObject   fechada = doc["fechada"].to<JsonObject>();
  JsonObject   emCurso = doc["emCurso"].to<JsonObject>();
  int32_t      janela  = 0;
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    aelEscreverPar(fechada, s, *aelMinimaFechada[s]);
    if (aelSerieExiste(s) && aelJanelaDaPotenciaMinima[s] != 0) janela = aelJanelaDaPotenciaMinima[s];
  }
  emCurso["janela"] = janela;
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) aelEscreverPar(emCurso, s, *aelMinimaEmCurso[s]);

  char         texto[AEL_TAMANHO_DO_FANTASMA];
  const size_t n = serializeJson(doc, texto, sizeof(texto));
  if (n == 0 || n >= sizeof(texto)) return;
  if (armazenamentoGravarFicheiro(FICHEIRO_DO_FANTASMA, (const uint8_t*)texto, n)) {
    aelFantasmaPorGravar        = false;
    aelHoraDaGravacaoDoFantasma = hora;
  }
}

//  Um par do ficheiro para uma mínima, com a origem reconstruída. Falso sem
//  ele, ou sem o relógio para lhe dar o nascimento.
static bool aelReporPar(JsonObjectConst par, Dado<int32_t, true>& minima, CampoDaOrigem& origem) {
  if (par.isNull() || !par["valor"].is<int32_t>() || !par["utc"].is<int64_t>()) return false;
  int64_t instante = 0;
  if (!relogioInstanteDe(par["utc"].as<int64_t>(), instante)) return false;
  minima.definir(par["valor"].as<int32_t>(), instante);
  origem.definir(VALOR_RECONSTRUIDO);
  return true;
}

//  No arranque. Uma em curso de uma janela que já acabou passa logo à
//  fechada; da janela que decorre, a conta continua dela.
static void aelLerFantasma(int64_t agoraUtc) {
  uint8_t bytes[AEL_TAMANHO_DO_FANTASMA];
  size_t  lidos = 0;
  if (!armazenamentoLerFicheiro(FICHEIRO_DO_FANTASMA, bytes, sizeof(bytes), lidos)) return;
  JsonDocument doc;
  if (deserializeJson(doc, bytes, lidos) != DeserializationError::Ok) return;

  JsonObjectConst fechada = doc["fechada"];
  JsonObjectConst emCurso = doc["emCurso"];
  const int32_t   janela  = emCurso["janela"] | (int32_t)0;
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!aelSerieExiste(s)) continue;
    aelReporPar(fechada[AEL_NOMES_DAS_SERIES[s]], *aelMinimaFechada[s], *aelOrigemDaMinimaFechada[s]);
    if (janela != 0 &&
        aelReporPar(emCurso[AEL_NOMES_DAS_SERIES[s]], *aelMinimaEmCurso[s], *aelOrigemDaMinimaEmCurso[s])) {
      aelJanelaDaPotenciaMinima[s] = janela;
    }
  }

  HoraLegalDoMotor h = {};
  if (!aelHoraLegal(nullptr, agoraUtc, h)) return;
  const int32_t agora = aelJanelaDe(agoraUtc);
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (aelSerieExiste(s) && aelJanelaDaPotenciaMinima[s] != 0 && aelJanelaDaPotenciaMinima[s] != agora) {
      aelFecharJanelaDaMinima(s);
    }
  }
}

// ---------------------------------------------------------------------------
//  As leituras
// ---------------------------------------------------------------------------
//  Copiadas do codec_mundo numa leitura parcial.

struct LeituraDoCodec {
  bool    existe;          // no contador em vigor
  bool    tem;             // com valor
  int64_t valor;
  int64_t instanteEmMs;
};

//  A aparente de uma série: a derivada do codec_mundo (o valor e o instante),
//  e a mesma repartida pelos dois sentidos.
struct LeituraDaAparente : LeituraDoCodec {
  int64_t importada;
  int64_t exportada;
};

struct LeiturasEletricas {
  LeituraDoCodec    tensao[ELETRICO_FASES];
  LeituraDaAparente aparente[ELETRICO_SERIES];
  LeituraDoCodec ativa[ELETRICO_SERIES];
};

template <typename V>
static LeituraDoCodec aelLeitura(const Dado<V, true>& dado) {
  LeituraDoCodec l;
  l.existe       = dado.existeNoContadorFuncao();
  l.tem          = dado.valorJaExisteFuncao();
  l.valor        = (int64_t)dado.valor;
  l.instanteEmMs = dado.nascimento;
  return l;
}

//  O contador diz a importada e a exportada; no HAN V0, que não as tem, a
//  derivada vai toda para o sentido da potência ativa.
static LeituraDaAparente aelLeituraDaAparente(const Dado<uint32_t, true>& derivada,
                                              const Dado<uint32_t, true>& importada,
                                              const Dado<uint32_t, true>& exportada, const LeituraDoCodec& ativa) {
  LeituraDaAparente l = {};
  static_cast<LeituraDoCodec&>(l) = aelLeitura(derivada);
  if (!l.tem) return l;
  if (importada.existeNoContadorFuncao()) {
    l.importada = (int64_t)importada.valor;
    l.exportada = exportada.existeNoContadorFuncao() ? (int64_t)exportada.valor : 0;
  } else if (ativa.tem && ativa.valor < 0) {
    l.exportada = l.valor;
  } else {
    l.importada = l.valor;
  }
  return l;
}

static void aelCopiarLeituras(const EstadoCodecMundo& e, void* contexto) {
  LeiturasEletricas& l = *static_cast<LeiturasEletricas*>(contexto);
  l.tensao[0] = aelLeitura(e.tensaoL1);
  l.tensao[1] = aelLeitura(e.tensaoL2);
  l.tensao[2] = aelLeitura(e.tensaoL3);

  l.ativa[SERIE_TOTAL] = aelLeitura(e.potenciaAtiva);
  l.ativa[SERIE_L1]    = aelLeitura(e.potenciaAtivaL1);
  l.ativa[SERIE_L2]    = aelLeitura(e.potenciaAtivaL2);
  l.ativa[SERIE_L3]    = aelLeitura(e.potenciaAtivaL3);

  l.aparente[SERIE_TOTAL] = aelLeituraDaAparente(e.potenciaAparente, e.potenciaAparenteImportada,
                                                 e.potenciaAparenteExportada, l.ativa[SERIE_TOTAL]);
  l.aparente[SERIE_L1]    = aelLeituraDaAparente(e.potenciaAparenteL1, e.potenciaAparenteImportadaL1,
                                                 e.potenciaAparenteExportadaL1, l.ativa[SERIE_L1]);
  l.aparente[SERIE_L2]    = aelLeituraDaAparente(e.potenciaAparenteL2, e.potenciaAparenteImportadaL2,
                                                 e.potenciaAparenteExportadaL2, l.ativa[SERIE_L2]);
  l.aparente[SERIE_L3]    = aelLeituraDaAparente(e.potenciaAparenteL3, e.potenciaAparenteImportadaL3,
                                                 e.potenciaAparenteExportadaL3, l.ativa[SERIE_L3]);

  //  O total de um trifásico no HAN V0 soma as fases de cada sentido, que não
  //  se descontam umas às outras.
  LeituraDaAparente& total = l.aparente[SERIE_TOTAL];
  if (total.tem && l.aparente[SERIE_L1].tem && !e.potenciaAparenteImportada.existeNoContadorFuncao()) {
    total.importada = total.exportada = 0;
    for (uint8_t s = SERIE_L1; s <= SERIE_L3; s++) {
      total.importada += l.aparente[s].importada;
      total.exportada += l.aparente[s].exportada;
    }
  }
}

//  Uma leitura nova: com valor, com um instante que avançou, e com hora. As
//  velhas demais contam-se e ficam de fora.
static bool aelLeituraNova(const LeituraDoCodec& l, int64_t& ultimo, int64_t agoraUtc, int64_t& utc) {
  if (!l.tem || l.instanteEmMs == 0 || l.instanteEmMs == ultimo) return false;
  if (ultimo != 0 && l.instanteEmMs < ultimo) return false;
  ultimo = l.instanteEmMs;
  if (!relogioUtcDe(l.instanteEmMs, utc)) return false;
  if (agoraUtc - utc > AEL_IDADE_MAXIMA_DA_LEITURA_S) {
    aelLeiturasVelhas++;
    return false;
  }
  return true;
}

//  A aparente que o ICP vê numa série (anexo B1): a importada. Com o controlo
//  da exportação ligado, a maior das duas, que num trifásico podem existir ao
//  mesmo tempo no total. Falso sem leitura.
static bool aelAparenteDoIcp(const LeiturasEletricas& l, uint8_t serie, int64_t& va, int64_t& instanteEmMs) {
  const LeituraDaAparente& s = l.aparente[serie];
  if (!s.tem) return false;
  va           = s.importada;
  instanteEmMs = s.instanteEmMs;
  if (aelTrabalho.controloDaExportacaoNoIcp.valor && s.exportada > va) va = s.exportada;
  return true;
}

static bool aelSerieExiste(uint8_t serie) { return aelTrifasico || serie == SERIE_TOTAL; }

static void aelAmostrarIcp(uint8_t serie, int64_t instanteEmMs, int64_t va) {
  if (aelContratada <= 0) return;
  const int64_t  limite  = (serie == SERIE_TOTAL) ? aelContratada : aelLimitePorFase;
  ContadorDoIcp& c       = aelIcp[serie];
  const uint8_t  mudanca = eletricoAmostrarIcp(c, instanteEmMs, va, aelTrabalho.constanteQDoIcp.valor,
                                              aelTolerancia, limite);
  if (mudanca == ICP_EXCESSO_COMECOU) {
    registarLog(LOG_EVENTO, LOG_EXCESSO_NO_ICP, aelValorDoLog(serie, va));
  } else if (mudanca == ICP_EXCESSO_TERMINOU) {
    registarLog(LOG_EVENTO, LOG_EXCESSO_NO_ICP_TERMINOU, aelValorDoLog(serie, (instanteEmMs - c.desdeEmMs) / 1000LL));
  }
}

static void aelRecolherLeituras(int64_t agoraUtc) {
  LeiturasEletricas l = {};
  codecMundoConsultar(aelCopiarLeituras, &l);
  const bool aMedir = aelTrabalho.aMedirPotenciaAtivaMinima.valorJaExisteFuncao() &&
                      aelTrabalho.aMedirPotenciaAtivaMinima.valor;

  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    int64_t utc = 0;
    if (!aelMotor.tensaoExiste[f] || !aelLeituraNova(l.tensao[f], aelUltimaTensao[f], agoraUtc, utc)) continue;
    eletricoAmostrarTensao(aelMotor, f, utc, (uint16_t)l.tensao[f].valor, l.tensao[f].instanteEmMs);
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!aelSerieExiste(s)) continue;
    int64_t utc = 0;
    if (aelLeituraNova(l.aparente[s], aelUltimaAparente[s], agoraUtc, utc)) {
      eletricoAmostrarAparente(aelMotor, s, utc, (uint32_t)l.aparente[s].importada,
                               (uint32_t)l.aparente[s].exportada, l.aparente[s].instanteEmMs);
    }
    //  A potência mínima só com o agora dentro da janela: uma leitura
    //  atrasada de uma janela que já acabou não mexe em nada.
    if (aelLeituraNova(l.ativa[s], aelUltimaAtiva[s], agoraUtc, utc) && aMedir) {
      aelSomarPotenciaMinima(s, utc, l.ativa[s].valor, l.ativa[s].instanteEmMs, VALOR_MEDIDO);
    }
    int64_t va = 0, instante = 0;
    if (aelAparenteDoIcp(l, s, va, instante) && instante != 0 && instante != aelUltimaDoIcp[s]) {
      aelUltimaDoIcp[s] = instante;
      aelAmostrarIcp(s, instante, va);
    }
  }
}

// ---------------------------------------------------------------------------
//  O mundo e as esperas
// ---------------------------------------------------------------------------

struct RetratoDoMundo {
  bool     apurado;
  bool     trifasico;
  uint8_t  mundo;                // para o .existeSe (comum.h)
  uint32_t potenciaContratada;   // VA
};

static void aelCopiarMundo(const EstadoSondagemMundo& e, void* contexto) {
  RetratoDoMundo& r = *static_cast<RetratoDoMundo*>(contexto);
  r.apurado            = e.mundoApurado.valorJaExisteFuncao() && e.mundoApurado.valor;
  r.trifasico          = e.numeroDeFases.valorJaExisteFuncao() && e.numeroDeFases.valor == FASES_TRIFASICO;
  r.mundo              = sondagemMundoDoRetrato(e);
  r.potenciaContratada = e.potenciaContratada.valorJaExisteFuncao() ? e.potenciaContratada.valor : 0;
}

static RetratoDoMundo aelLerMundo() {
  RetratoDoMundo r = {};
  sondagemMundoConsultar(aelCopiarMundo, &r);
  return r;
}

//  Do que se está à espera, pela ordem em que se verifica. Sem espera, a
//  situação devolvida é a de reconstruir.
static SituacaoDaAgregacaoEletrica aelAEsperaDe(const RetratoDoMundo& mundo, int64_t& agoraUtc) {
  if (!mundo.apurado) return ELETRICA_A_ESPERA_DO_MUNDO;
  if (!armazenamentoMontagemDecidida()) return ELETRICA_A_ESPERA_DA_FLASH;
  if (!relogioAgora(agoraUtc)) return ELETRICA_A_ESPERA_DA_HORA;
  return ELETRICA_A_RECONSTRUIR;
}

//  Tudo a zero, com o que vem do mundo e dos parâmetros.
static void aelPreparar(const RetratoDoMundo& mundo) {
  EstadoAgregacaoEletrica& d = aelTrabalho;
  aelTrifasico     = mundo.trifasico;
  aelContratada    = (int64_t)mundo.potenciaContratada;
  aelTolerancia    = aelTrifasico ? d.toleranciaDoIcpTrifasico.valor : d.toleranciaDoIcpMonofasico.valor;
  aelLimitePorFase = 0;
  if (eletricoIcpControlaAsFases(aelContratada, d.controloSoDaSomaDasFasesNoIcp.valor,
                                 (int64_t)d.contratadaMaximaDaSomaDasFasesNoIcp.valor)) {
    aelLimitePorFase = eletricoLimiteDoIcpPorFase(aelContratada, (int64_t)d.potenciaMaximaPorFaseDoIcp.valor,
                                                  aelTolerancia);
  }

  aelLigacoesDoMotor.contaExportacao = d.controloDaExportacaoNoIcp.valor;
  ParametrosDoMotorEletrico p = {aelTrifasico, d.minimoDeAmostrasPorMedia.valor};
  eletricoIniciar(aelMotor, p, aelLigacoes());
  eletricoLimparResumos(aelDias);

  for (uint8_t f = 0; f < ELETRICO_FASES; f++) aelUltimaTensao[f] = 0;
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    aelUltimaAparente[s]         = 0;
    aelUltimaAtiva[s]            = 0;
    aelUltimaDoIcp[s]            = 0;
    aelIcp[s]                    = ContadorDoIcp();
    aelJanelaDaPotenciaMinima[s] = 0;
  }

  if (aelContratada > 0) {
    d.limiarDoIcp.definir((uint32_t)eletricoLimiarDoIcp(aelTolerancia, aelContratada));
    if (aelTrifasico && aelLimitePorFase > 0) {
      d.limiteDoIcpPorFase.definir((uint32_t)aelLimitePorFase);
      d.limiarDoIcpPorFase.definir((uint32_t)eletricoLimiarDoIcp(aelTolerancia, aelLimitePorFase));
    }
  }
  //  O que o contador em vigor não tem, pelo .existeSe de cada linha.
  marcarExistenciaNoMundo(TABELA_DE_DADOS, NUMERO_DE_DADOS, &aelTrabalho, mundo.mundo);
}

// ---------------------------------------------------------------------------
//  A reconstrução
// ---------------------------------------------------------------------------
//  Os resumos dos últimos 30 dias legais, dos ficheiros de extremos e de
//  médias; a potência mínima, do /fantasma.json; e o último
//  minuto gravado antes deste arranque. Os extremos leem-se primeiro, e cada
//  intervalo de 5 min com registo marca-se: um minuto de um intervalo sem
//  ele dá os extremos das médias, sem contar no tempo conhecido.

static uint16_t aelRegistosQueCabem(uint8_t tamanho) {
  const size_t cabem = aelTamanhoDoBloco / tamanho;
  return (uint16_t)(cabem < AEL_REGISTOS_POR_BLOCO ? cabem : AEL_REGISTOS_POR_BLOCO);
}

//  Os registos de uma família desde este UTC até agora, um a um, à função.
//  Devolve quantos leu; falhou diz se a leitura parou a meio.
template <typename Funcao>
static uint32_t aelLerFamilia(FamiliaDeRegisto familia, uint8_t tamanho, int64_t intervalo, int64_t desdeUtc,
                              int64_t agoraUtc, bool& falhou, Funcao funcao) {
  const uint16_t cabem = aelRegistosQueCabem(tamanho);
  if (cabem == 0) {
    falhou = true;
    return 0;
  }
  uint32_t lidosNoTotal = 0;
  int64_t  utc          = desdeUtc - desdeUtc % intervalo;
  while (utc < agoraUtc) {
    uint16_t lidos = 0;
    if (!armazenamentoLerRegistos(familia, utc, cabem, aelBloco, aelTamanhoDoBloco, lidos)) {
      falhou = true;
      break;
    }
    if (lidos == 0) break;
    for (uint16_t i = 0; i < lidos; i++) funcao(aelBloco + (size_t)i * tamanho, utc + (int64_t)i * intervalo);
    lidosNoTotal += lidos;
    utc          += (int64_t)lidos * intervalo;
    vTaskDelay(1);
    if (lidos < cabem) break;
  }
  return lidosNoTotal;
}

static void aelReconstruir(int64_t agoraUtc) {
  EstadoAgregacaoEletrica& d = aelTrabalho;
  const int64_t inicioEmMs   = agoraEmMs();
  d.reconstrucaoIniciadaEmMs.definir(inicioEmMs);

  LigacoesDoMotor datas = {};
  datas.horaLegal       = aelHoraLegal;
  const int32_t hoje    = motorDataLegal(datas, agoraUtc);
  const int64_t desde   = (hoje != 0) ? motorMeiaNoite(datas, motorDataMenosDias(hoje, ELETRICO_DIAS_DOS_RESUMOS - 2), agoraUtc) : 0;

  //  Os intervalos em curso: um registo deles só pode ter ficado a meio.
  const int64_t minutoEmCurso   = agoraUtc - agoraUtc % ELETRICO_MINUTO_S;
  const int64_t extremosEmCurso = agoraUtc - agoraUtc % ELETRICO_INTERVALO_S;
  MinutoEletrico    minutoARetomar   = {};
  ExtremosEletricos extremosARetomar = {};
  bool              retomarMinuto    = false;
  bool              retomarExtremos  = false;

  int64_t ultimoMinutoUtc = 0;
  if (!armazenamentoGuardaRegistos() || desde <= 0 || aelDias == nullptr || aelBloco == nullptr) {
    d.resultadoDaReconstrucao.definir(RECONSTRUCAO_ELETRICA_SEM_FICHEIROS);
  } else {
    d.reconstrucaoDesdeEmUtc.definir(desde);
    estadoDaTarefa.publicar(d);

    bool     falhou = false;
    uint32_t lidos  = 0;

    //  A hora legal só se pergunta quando um registo sai do dia em curso.
    DiaLegalEmCurso diaDosExtremos = {};
    DiaLegalEmCurso diaDosMinutos  = {};

    bool falhouNosExtremos = false;
    lidos += aelLerFamilia(aelFamiliaDosExtremos(), aelTamanhoDosExtremos(), ELETRICO_INTERVALO_S, desde, agoraUtc,
                           falhouNosExtremos, [&](const uint8_t* registo, int64_t utc) {
                             ExtremosEletricos x;
                             if (!aelDescodificarExtremos(registo, utc, x)) return;
                             if (utc == extremosEmCurso) {
                               extremosARetomar = x;
                               retomarExtremos  = true;
                               return;
                             }
                             eletricoSomarExtremos(aelDias, aelLigacoes(), x, true, &diaDosExtremos);
                           });
    if (falhouNosExtremos) {
      registarLog(LOG_AVISO, LOG_RECONSTRUCAO_ELETRICA_FALHOU, (int32_t)aelFamiliaDosExtremos());
    }

    lidos += aelLerFamilia(aelFamiliaDosMinutos(), aelTamanhoDosMinutos(), ELETRICO_MINUTO_S, desde, agoraUtc, falhou,
                           [&](const uint8_t* registo, int64_t utc) {
                             MinutoEletrico m;
                             if (!aelDescodificarMinuto(registo, utc, m)) return;
                             ultimoMinutoUtc = utc;
                             if (utc == minutoEmCurso) {
                               minutoARetomar = m;
                               retomarMinuto  = true;
                               return;
                             }
                             eletricoSomarMinuto(aelDias, aelLigacoes(), m, &diaDosMinutos);

                             //  A média também como extremo, adaptado: preenche os
                             //  intervalos que perderam os extremos.
                             ExtremosEletricos x;
                             eletricoExtremosDoMinuto(m, x);
                             eletricoSomarExtremos(aelDias, aelLigacoes(), x, false, &diaDosMinutos);
                           });
    if (falhou) registarLog(LOG_AVISO, LOG_RECONSTRUCAO_ELETRICA_FALHOU, (int32_t)aelFamiliaDosMinutos());

    d.registosLidosNaReconstrucao.definir(lidos);
    d.resultadoDaReconstrucao.definir((falhou || falhouNosExtremos) ? RECONSTRUCAO_ELETRICA_LEITURA_FALHOU
                                                                     : RECONSTRUCAO_ELETRICA_CONCLUIDA);
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_ELETRICA_CONCLUIDA, aelParaInt32((int64_t)lidos));
  }

  //  O que ficou a meio antes do reinício: as contas continuam daí.
  if (retomarMinuto) eletricoRetomarMinuto(aelMotor, minutoARetomar);
  if (retomarExtremos) eletricoRetomarExtremos(aelMotor, extremosARetomar);

  if (ultimoMinutoUtc > 0) d.ultimoRegistoAntesDoArranqueEmUtc.definir(ultimoMinutoUtc);
  aelLerFantasma(agoraUtc);
  aelPublicarIndicadores(agoraUtc);
  d.reconstrucaoConcluidaEmMs.definir(agoraEmMs());
  d.duracaoDaReconstrucaoMs.definir(agoraEmMs() - inicioEmMs);
}

//  Com o reinício anunciado, o minuto e os 5 min que vão a meio vão para as
//  posições deles, uma vez. Se fecharem antes do reinício, o registo final
//  escreve por cima.
static void aelEntregarParciais() {
  if (aelParciaisEntregues || !vaiReiniciar()) return;
  MinutoEletrico m;
  if (eletricoMinutoParcial(aelMotor, m)) {
    uint8_t bytes[TAMANHO_DO_REGISTO_TRI_ELETRICO];
    aelMontarMinuto(m, bytes);
    aelEntregar(aelFamiliaDosMinutos(), m.utc, bytes, aelTamanhoDosMinutos());
  }
  ExtremosEletricos x;
  if (eletricoExtremosParciais(aelMotor, x)) {
    uint8_t bytes[TAMANHO_DO_REGISTO_TRI_EXTREMOS];
    aelMontarExtremos(x, bytes);
    aelEntregar(aelFamiliaDosExtremos(), x.utc, bytes, aelTamanhoDosExtremos());
  }
  aelParciaisEntregues = true;
}

//  Em excesso no ICP, os extremos dos 5 min em curso vão logo para a posição
//  deles: se o ICP abrir, o ficheiro fica com a máxima que o fez abrir. Só se
//  repete quando a máxima de uma série sobe, e o registo final escreve por cima.
static void aelEntregarExtremosDoExcesso() {
  static int64_t  utcEntregue = 0;
  static uint32_t maximaEntregue[ELETRICO_SERIES];

  bool emExcesso = false;
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (aelSerieExiste(s) && aelIcp[s].emExcesso) emExcesso = true;
  }
  ExtremosEletricos x;
  if (!emExcesso || !eletricoExtremosParciais(aelMotor, x)) return;

  if (x.utc != utcEntregue) {
    utcEntregue = x.utc;
    memset(maximaEntregue, 0, sizeof(maximaEntregue));
  }
  bool subiu = false;
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    //  A soma das duas máximas sobe quando uma delas sobe; sem extremo, é zero.
    const uint32_t maxima = x.importadaMaxima[s].valor + x.exportadaMaxima[s].valor;
    if (maxima <= maximaEntregue[s]) continue;
    maximaEntregue[s] = maxima;
    subiu             = true;
  }
  if (!subiu) return;

  uint8_t bytes[TAMANHO_DO_REGISTO_TRI_EXTREMOS];
  aelMontarExtremos(x, bytes);
  aelEntregar(aelFamiliaDosExtremos(), x.utc, bytes, aelTamanhoDosExtremos());
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void aelPublicar(SituacaoDaAgregacaoEletrica situacao, int64_t cadenciaMs) {
  EstadoAgregacaoEletrica& d = aelTrabalho;
  d.situacao.definir(situacao);
  d.amostrasIgnoradas.definir(aelMotor.amostrasIgnoradas + aelLeiturasVelhas);
  d.registosEntregues.definir(aelRegistosEntregues);
  d.registosRecusados.definir(aelRegistosRecusados);
  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DA_AGREGACAO_ELETRICA);
  d.cadenciaMs.definir(cadenciaMs);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());
  estadoDaTarefa.publicar(d);
}

static void aelPassagemEmRegime(int64_t agoraUtc) {
  EstadoAgregacaoEletrica& d = aelTrabalho;

  //  Se a janela das horas da potência mínima está aberta agora. Fechada,
  //  a em curso passa a fechada: sem esperar por uma leitura, que fora da
  //  janela não chega à conta.
  HoraLegalDoMotor h = {};
  if (aelHoraLegal(nullptr, agoraUtc, h)) {
    const bool aberta = eletricoNaJanelaHoraria(d.inicioDaMedicaoDaPotenciaAtivaMinima.valor,
                                                d.fimDaMedicaoDaPotenciaAtivaMinima.valor, h.hora);
    d.aMedirPotenciaAtivaMinima.definir(aberta);
    bool fechou = false;
    if (!aberta) {
      for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
        if (aelSerieExiste(s) && aelJanelaDaPotenciaMinima[s] != 0) {
          aelFecharJanelaDaMinima(s);
          fechou = true;
        }
      }
    }
    aelRecolherLeituras(agoraUtc);
    //  O /fantasma.json: no fecho, antes de um reinício, ou numa hora nova.
    if (aelFantasmaPorGravar && (fechou || vaiReiniciar() || (int8_t)h.hora != aelHoraDaGravacaoDoFantasma)) {
      aelGravarFantasma((int8_t)h.hora);
    }
  } else {
    aelRecolherLeituras(agoraUtc);
  }

  eletricoFecharPorTempo(aelMotor, agoraUtc);
  aelEntregarExtremosDoExcesso();
  aelEntregarParciais();

  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!aelSerieExiste(s)) continue;
    aelEmExcesso[s]->definir(aelIcp[s].emExcesso);
    if (aelIcp[s].emExcesso) aelDisparoPrevisto[s]->definir(aelIcp[s].disparoPrevistoEmMs);
    else                     aelDisparoPrevisto[s]->semValor();
  }

  //  Os intervalos abertos, do primeiro ao último segundo.
  const int64_t minuto   = eletricoMinutoAberto(aelMotor);
  const int64_t extremos = eletricoExtremosAbertos(aelMotor);
  if (minuto > 0) {
    d.minutoAbertoInicioEmUtc.definir(minuto);
    d.minutoAbertoFimEmUtc.definir(minuto + ELETRICO_MINUTO_S - 1);
  }
  if (extremos > 0) {
    d.extremosAbertosInicioEmUtc.definir(extremos);
    d.extremosAbertosFimEmUtc.definir(extremos + ELETRICO_INTERVALO_S - 1);
  }

  //  A cada passagem: a mínima e a máxima contam com os 5 min abertos. São
  //  31 dias de resumos, e a conta é curta.
  aelPublicarIndicadores(agoraUtc);
}

static void agregacaoEletricaTarefa(void* /*parametro*/) {
  //  Os parâmetros gravados, antes de qualquer conta.
  configuracaoCarregar(REGISTO_DA_TAREFA, &aelTrabalho);

  SituacaoDaAgregacaoEletrica situacao = ELETRICA_A_ESPERA_DO_MUNDO;
  for (;;) {
    const RetratoDoMundo mundo = aelLerMundo();

    //  O mundo retirado em regime é sempre parar: vem aí um reinício.
    if (situacao == ELETRICA_EM_REGIME && !mundo.apurado) situacao = ELETRICA_PARADA;
    aelEmRegime = (situacao == ELETRICA_EM_REGIME);
    if (situacao == ELETRICA_PARADA) {
      aelPublicar(situacao, AEL_CADENCIA_A_ESPERA_MS);
      vTaskDelay(pdMS_TO_TICKS(AEL_CADENCIA_A_ESPERA_MS));
      continue;
    }

    if (situacao != ELETRICA_EM_REGIME) {
      int64_t agoraUtc = 0;
      situacao         = aelAEsperaDe(mundo, agoraUtc);
      if (situacao != ELETRICA_A_RECONSTRUIR) {
        aelPublicar(situacao, AEL_CADENCIA_A_ESPERA_MS);
        vTaskDelay(pdMS_TO_TICKS(AEL_CADENCIA_A_ESPERA_MS));
        continue;
      }
      aelPreparar(mundo);
      aelPublicar(situacao, AEL_CADENCIA_A_ESPERA_MS);
      aelReconstruir(agoraUtc);
      situacao    = ELETRICA_EM_REGIME;
      aelEmRegime = true;
    }

    int64_t agoraUtc = 0;
    if (relogioAgora(agoraUtc)) aelPassagemEmRegime(agoraUtc);
    aelPublicar(situacao, AEL_CADENCIA_EM_REGIME_MS);
    vTaskDelay(pdMS_TO_TICKS(AEL_CADENCIA_EM_REGIME_MS));
  }
}

// ---------------------------------------------------------------------------
//  O contrato
// ---------------------------------------------------------------------------

void agregacaoEletricaLer(EstadoAgregacaoEletrica& destino) { estadoDaTarefa.ler(destino); }

bool agregacaoEletricaJaSalvou() { return !aelEmRegime || aelParciaisEntregues; }

void agregacaoEletricaConsultar(void (*funcao)(const EstadoAgregacaoEletrica& estado, void* contexto),
                                void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoAgregacaoEletrica& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor, sem estados nem trancas.

static const char* aelNomeDaSerie(int32_t valor) {
  static const char* const NOMES[ELETRICO_SERIES] = {"total", "L1", "L2", "L3"};
  const int32_t            serie = valor / AEL_ESCALA_DA_SERIE_NO_LOG;
  return (serie >= 0 && serie < ELETRICO_SERIES) ? NOMES[serie] : "?";
}

static void aelTraduzirExcesso(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s: %ld VA", aelNomeDaSerie(valor), (long)(valor % AEL_ESCALA_DA_SERIE_NO_LOG));
}

static void aelTraduzirDuracao(const char* modelo, int32_t valor, char* destino, size_t tamanho) {
  char texto[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)(valor % AEL_ESCALA_DA_SERIE_NO_LOG) * 1000LL, texto, sizeof(texto));
  snprintf(destino, tamanho, modelo, aelNomeDaSerie(valor), texto);
}

static void aelTraduzirTerminou(int32_t valor, char* destino, size_t tamanho) {
  aelTraduzirDuracao("%s, ao fim de %s", valor, destino, tamanho);
}

static void aelTraduzirConcluida(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld registos lidos", (long)valor);
}

//  A família pelo número da FamiliaDeRegisto, como nos logs do armazenamento.
static void aelTraduzirFalhou(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "família %ld", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void agregacaoEletricaIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&aelTrabalho);
  aelLigarCampos();

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DA_AGREGACAO_ELETRICA);
  }

  //  Os resumos dos dias e o bloco da reconstrução vivem na PSRAM; sem ela,
  //  na interna. Sem nenhuma, não há indicadores nem reconstrução.
  const size_t bytesDosDias = sizeof(ResumoDoDia) * ELETRICO_DIAS_DOS_RESUMOS;
  aelDias = static_cast<ResumoDoDia*>(heap_caps_calloc(1, bytesDosDias, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (aelDias == nullptr) aelDias = static_cast<ResumoDoDia*>(heap_caps_calloc(1, bytesDosDias, MALLOC_CAP_8BIT));

  aelTamanhoDoBloco = (size_t)AEL_REGISTOS_POR_BLOCO * TAMANHO_DO_REGISTO_TRI_EXTREMOS;
  aelBloco = static_cast<uint8_t*>(heap_caps_malloc(aelTamanhoDoBloco, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (aelBloco == nullptr) aelBloco = static_cast<uint8_t*>(heap_caps_malloc(aelTamanhoDoBloco, MALLOC_CAP_8BIT));
  if (aelBloco == nullptr) aelTamanhoDoBloco = 0;

  LOGS_REGISTAR_TRADUTOR(LOG_EXCESSO_NO_ICP,                  aelTraduzirExcesso);
  LOGS_REGISTAR_TRADUTOR(LOG_EXCESSO_NO_ICP_TERMINOU,         aelTraduzirTerminou);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_ELETRICA_CONCLUIDA, aelTraduzirConcluida);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_ELETRICA_FALHOU,    aelTraduzirFalhou);

  estadoDaTarefa.publicar(aelTrabalho);

  if (xTaskCreatePinnedToCore(agregacaoEletricaTarefa, "agregacao_eletrica", PILHA_DA_AGREGACAO_ELETRICA, nullptr,
                              PRIORIDADE_DA_AGREGACAO_ELETRICA, &agregacaoEletricaHandle,
                              NUCLEO_DA_AGREGACAO_ELETRICA) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_AGREGACAO_ELETRICA);
  }
}
