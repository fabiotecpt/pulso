// ============================================================================
//  agregacao_eletrica.cpp — A tensão e a aparente no tempo, e o ICP
//
//  PAPEL
//    Dá ao motor elétrico (motor_eletrico.h) as leituras do codec_mundo — a
//    tensão de cada fase e a aparente de cada série —, e recebe dele os
//    minutos e os extremos de 5 min que fecham: entrega-os ao armazenamento,
//    e soma-os aos resumos dos dias, de onde tira os indicadores dos últimos
//    30 e 365 dias. Ao lado, a potência ativa mínima do dia e o ICP simulado
//    pela curva de disparo do contador.
//
//  OS FICHEIROS SÃO DO ARMAZENAMENTO: entrega um registo por minuto (as
//  médias) e um por 5 min (os extremos), e no arranque lê os dos últimos 365
//  dias. Gravar de minuto a minuto faz um corte de energia perder no máximo
//  um minuto de médias e 5 min de extremos.
//
//  O CORTE PELO ICP. Quando o contador abre o ICP, o Mostrador fica sem
//  corrente, e o que estava por gravar perde-se. Por isso o excesso é um
//  EVENTO, que a logs grava logo. No arranque seguinte, se faltou a energia e
//  o último excesso da sessão anterior não terminou, o último minuto gravado
//  diz se o corte caiu no tempo de disparo dele: se sim, foi provavelmente o
//  ICP.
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

//  A potência mínima reconstrói-se só dos dois últimos dias: a janela das
//  horas mais recente cabe sempre neles.
static const int64_t AEL_DIAS_DA_POTENCIA_MINIMA = 2;

//  O corte pelo ICP: o último minuto gravado tem de cair até ao tempo de
//  disparo do excesso, mais esta folga. Sem tempo de disparo (o excesso foi
//  registado com outros parâmetros), vale o máximo.
static const int64_t AEL_FOLGA_DO_CORTE_S          = 120LL;
static const int64_t AEL_DISPARO_MAXIMO_SEM_CURVA_S = 600LL;

//  O valor dos logs do ICP: série × isto + o resto.
static const int32_t AEL_ESCALA_DA_SERIE_NO_LOG = 1000000;

// ---------------------------------------------------------------------------
//  O estado de trabalho e o motor
// ---------------------------------------------------------------------------

static EstadoAgregacaoEletrica aelTrabalho;
static MotorEletrico           aelMotor;
static ResumoDoDia*            aelDias  = nullptr;   // ELETRICO_DIAS_DOS_RESUMOS, na PSRAM
static uint8_t*                aelBloco = nullptr;   // a reconstrução, na PSRAM
static size_t                  aelTamanhoDoBloco = 0;

//  Do mundo, fixados ao entrar em regime: o mundo não muda em execução.
static bool    aelTrifasico   = false;
static int64_t aelContratada  = 0;    // VA
static int64_t aelLimitePorFase = 0;  // VA
static uint8_t aelTolerancia  = 0;    // décimas, a do mundo

//  O instante da última leitura vista de cada canal.
static int64_t aelUltimaTensao[ELETRICO_FASES];
static int64_t aelUltimaAparente[ELETRICO_SERIES];
static int64_t aelUltimaAtiva[ELETRICO_SERIES];
static int64_t aelUltimaDoIcp[ELETRICO_SERIES];

static ContadorDoIcp aelIcp[ELETRICO_SERIES];

//  A janela das horas a que pertence o valor da potência mínima de cada
//  série: a data legal em que ela começou. 0 = nenhuma.
static int32_t aelJanelaDaPotenciaMinima[ELETRICO_SERIES];

static uint32_t aelLeiturasVelhas    = 0;
static uint32_t aelRegistosEntregues = 0;
static uint32_t aelRegistosRecusados = 0;
static bool     aelRefazerIndicadores = false;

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

static void* aelIndicador[NUMERO_DE_AMBITOS_ELETRICOS][ELETRICO_SERIES][NUMEROS_POR_SERIE_ELETRICA];

static CampoDecimas*            aelUltimoMinutoTensao[ELETRICO_FASES];
static CampoVa*                 aelUltimoMinutoAparente[ELETRICO_SERIES];
static CampoDecimas*            aelUltimosExtremosTensaoMinima[ELETRICO_FASES];
static CampoDecimas*            aelUltimosExtremosTensaoMaxima[ELETRICO_FASES];
static CampoVa*                 aelUltimosExtremosAparenteMaxima[ELETRICO_SERIES];
static Dado<int32_t, true>*     aelPotenciaMinima[ELETRICO_SERIES];
static CampoDaOrigem*           aelOrigemDaPotenciaMinima[ELETRICO_SERIES];
static Dado<bool, false>*       aelEmExcesso[ELETRICO_SERIES];
static Dado<int64_t, false>*    aelDisparoPrevisto[ELETRICO_SERIES];

static bool aelEIndicadorDaTensao(uint8_t indicador) {
  return indicador <= INDICADOR_TENSAO_MEDIA || indicador == INDICADOR_TEMPO_CONHECIDO_TENSAO_MINIMA ||
         indicador == INDICADOR_TEMPO_CONHECIDO_TENSAO_MAXIMA ||
         indicador == INDICADOR_TEMPO_CONHECIDO_TENSAO_MEDIA;
}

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

  aelPotenciaMinima[SERIE_TOTAL] = &d.potenciaAtivaMinimaDoDia;
  aelPotenciaMinima[SERIE_L1]    = &d.potenciaAtivaMinimaDoDiaL1;
  aelPotenciaMinima[SERIE_L2]    = &d.potenciaAtivaMinimaDoDiaL2;
  aelPotenciaMinima[SERIE_L3]    = &d.potenciaAtivaMinimaDoDiaL3;
  aelOrigemDaPotenciaMinima[SERIE_TOTAL] = &d.potenciaAtivaMinimaDoDiaOrigem;
  aelOrigemDaPotenciaMinima[SERIE_L1]    = &d.potenciaAtivaMinimaDoDiaL1Origem;
  aelOrigemDaPotenciaMinima[SERIE_L2]    = &d.potenciaAtivaMinimaDoDiaL2Origem;
  aelOrigemDaPotenciaMinima[SERIE_L3]    = &d.potenciaAtivaMinimaDoDiaL3Origem;

  aelEmExcesso[SERIE_TOTAL]       = &d.emExcessoNoIcp;
  aelEmExcesso[SERIE_L1]          = &d.emExcessoNoIcpL1;
  aelEmExcesso[SERIE_L2]          = &d.emExcessoNoIcpL2;
  aelEmExcesso[SERIE_L3]          = &d.emExcessoNoIcpL3;
  aelDisparoPrevisto[SERIE_TOTAL] = &d.disparoDoIcpPrevistoEmMs;
  aelDisparoPrevisto[SERIE_L1]    = &d.disparoDoIcpPrevistoL1EmMs;
  aelDisparoPrevisto[SERIE_L2]    = &d.disparoDoIcpPrevistoL2EmMs;
  aelDisparoPrevisto[SERIE_L3]    = &d.disparoDoIcpPrevistoL3EmMs;
}

//  O que o contador em vigor não tem. No monofásico, como no codec_mundo, a
//  tensão é a L1, e a aparente e a ativa são o total; o resto só existe no
//  trifásico.
static void aelMarcarOQueExiste() {
  EstadoAgregacaoEletrica& d = aelTrabalho;
  const void* soNoTrifasico[] = {
      &d.ultimoMinutoTensaoL2,          &d.ultimoMinutoTensaoL3,          &d.ultimoMinutoAparenteL1,
      &d.ultimoMinutoAparenteL2,        &d.ultimoMinutoAparenteL3,        &d.ultimosExtremosTensaoMinimaL2,
      &d.ultimosExtremosTensaoMinimaL3, &d.ultimosExtremosTensaoMaximaL2, &d.ultimosExtremosTensaoMaximaL3,
      &d.ultimosExtremosAparenteMaximaL1, &d.ultimosExtremosAparenteMaximaL2,
      &d.ultimosExtremosAparenteMaximaL3, &d.potenciaAtivaMinimaDoDiaL1, &d.potenciaAtivaMinimaDoDiaL1Origem,
      &d.potenciaAtivaMinimaDoDiaL2,    &d.potenciaAtivaMinimaDoDiaL2Origem, &d.potenciaAtivaMinimaDoDiaL3,
      &d.potenciaAtivaMinimaDoDiaL3Origem, &d.limiarDoIcpPorFase,      &d.emExcessoNoIcpL1,
      &d.disparoDoIcpPrevistoL1EmMs,    &d.emExcessoNoIcpL2,              &d.disparoDoIcpPrevistoL2EmMs,
      &d.emExcessoNoIcpL3,              &d.disparoDoIcpPrevistoL3EmMs};

  uint8_t* base = reinterpret_cast<uint8_t*>(&aelTrabalho);
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    const LinhaDado& l      = TABELA_DE_DADOS[i];
    bool             existe = true;
    if (l.numero >= INICIO_DOS_INDICADORES_ELETRICOS) {
      const uint16_t resto = (uint16_t)((l.numero - INICIO_DOS_INDICADORES_ELETRICOS) % NUMEROS_POR_AMBITO_ELETRICO);
      const uint8_t  serie = (uint8_t)(resto / NUMEROS_POR_SERIE_ELETRICA);
      const uint8_t  ind   = (uint8_t)(resto % NUMEROS_POR_SERIE_ELETRICA);
      existe = aelTrifasico || serie == (aelEIndicadorDaTensao(ind) ? SERIE_L1 : SERIE_TOTAL);
    } else {
      for (const void* campo : soNoTrifasico) {
        if (campo == base + l.posicao) existe = aelTrifasico;
      }
    }
    base[l.posicaoDoNaoExisteNoContador] = existe ? 0 : 1;
  }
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

static void aelMontarMinuto(const MinutoEletrico& m, uint8_t* bytes) {
  if (!aelTrifasico) {
    aelEscrever16(bytes, m.temTensao[0] ? m.tensao[0] : REGISTO_SEM_VALOR_16);
    aelEscrever32(bytes + 2, m.temAparente[SERIE_TOTAL] ? m.aparente[SERIE_TOTAL] : REGISTO_SEM_VALOR);
    return;
  }
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    aelEscrever16(bytes + 2 * f, m.temTensao[f] ? m.tensao[f] : REGISTO_SEM_VALOR_16);
    const uint8_t s = (uint8_t)(SERIE_L1 + f);
    aelEscrever32(bytes + 6 + 4 * f, m.temAparente[s] ? m.aparente[s] : REGISTO_SEM_VALOR);
  }
}

//  Falso se o registo não tem valor nenhum.
static bool aelDescodificarMinuto(const uint8_t* bytes, int64_t utc, MinutoEletrico& m) {
  m     = MinutoEletrico();
  m.utc = utc;
  bool algum = false;
  if (!aelTrifasico) {
    const uint16_t v = aelLer16(bytes);
    const uint32_t s = aelLer32(bytes + 2);
    if (v != REGISTO_SEM_VALOR_16) {
      m.temTensao[0] = algum = true;
      m.tensao[0]    = v;
    }
    if (s != REGISTO_SEM_VALOR) {
      m.temAparente[SERIE_TOTAL] = algum = true;
      m.aparente[SERIE_TOTAL]    = s;
    }
    return algum;
  }
  uint64_t soma  = 0;
  uint8_t  fases = 0;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    const uint16_t v = aelLer16(bytes + 2 * f);
    const uint32_t s = aelLer32(bytes + 6 + 4 * f);
    if (v != REGISTO_SEM_VALOR_16) {
      m.temTensao[f] = algum = true;
      m.tensao[f]    = v;
    }
    if (s != REGISTO_SEM_VALOR) {
      m.temAparente[SERIE_L1 + f] = algum = true;
      m.aparente[SERIE_L1 + f]    = s;
      soma += s;
      fases++;
    }
  }
  if (fases == ELETRICO_FASES && soma < REGISTO_SEM_VALOR) {
    m.temAparente[SERIE_TOTAL] = true;
    m.aparente[SERIE_TOTAL]    = (uint32_t)soma;
  }
  return algum;
}

static void aelMontarExtremos(const ExtremosEletricos& x, uint8_t* bytes) {
  auto tensao   = [](const ExtremoEletrico& e) { return e.existe ? (uint16_t)e.valor : REGISTO_SEM_VALOR_16; };
  auto aparente = [](const ExtremoEletrico& e) { return e.existe ? e.valor : REGISTO_SEM_VALOR; };
  if (!aelTrifasico) {
    aelEscrever16(bytes, tensao(x.tensaoMinima[0]));
    aelEscrever16(bytes + 2, tensao(x.tensaoMaxima[0]));
    aelEscrever32(bytes + 4, aparente(x.aparenteMaxima[SERIE_TOTAL]));
    return;
  }
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    aelEscrever16(bytes + 4 * f, tensao(x.tensaoMinima[f]));
    aelEscrever16(bytes + 4 * f + 2, tensao(x.tensaoMaxima[f]));
    aelEscrever32(bytes + 12 + 4 * f, aparente(x.aparenteMaxima[SERIE_L1 + f]));
  }
  aelEscrever32(bytes + 24, aparente(x.aparenteMaxima[SERIE_TOTAL]));
}

static bool aelDescodificarExtremos(const uint8_t* bytes, int64_t utc, ExtremosEletricos& x) {
  x     = ExtremosEletricos();
  x.utc = utc;
  if (!aelTrifasico) {
    x.tensaoMinima[0]             = aelExtremoDoFicheiro(aelLer16(bytes), REGISTO_SEM_VALOR_16, utc);
    x.tensaoMaxima[0]             = aelExtremoDoFicheiro(aelLer16(bytes + 2), REGISTO_SEM_VALOR_16, utc);
    x.aparenteMaxima[SERIE_TOTAL] = aelExtremoDoFicheiro(aelLer32(bytes + 4), REGISTO_SEM_VALOR, utc);
  } else {
    for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
      x.tensaoMinima[f] = aelExtremoDoFicheiro(aelLer16(bytes + 4 * f), REGISTO_SEM_VALOR_16, utc);
      x.tensaoMaxima[f] = aelExtremoDoFicheiro(aelLer16(bytes + 4 * f + 2), REGISTO_SEM_VALOR_16, utc);
      x.aparenteMaxima[SERIE_L1 + f] = aelExtremoDoFicheiro(aelLer32(bytes + 12 + 4 * f), REGISTO_SEM_VALOR, utc);
    }
    x.aparenteMaxima[SERIE_TOTAL] = aelExtremoDoFicheiro(aelLer32(bytes + 24), REGISTO_SEM_VALOR, utc);
  }
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (x.tensaoMinima[f].existe || x.tensaoMaxima[f].existe) return true;
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (x.aparenteMaxima[s].existe) return true;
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
  aelRefazerIndicadores = true;

  EstadoAgregacaoEletrica& d = aelTrabalho;
  d.ultimoMinutoFechadoEmUtc.definir(m.utc);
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
  aelRefazerIndicadores = true;

  EstadoAgregacaoEletrica& d = aelTrabalho;
  d.ultimosExtremosFechadosEmUtc.definir(x.utc);
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (x.tensaoMinima[f].existe) aelUltimosExtremosTensaoMinima[f]->definir((uint16_t)x.tensaoMinima[f].valor);
    else                          aelUltimosExtremosTensaoMinima[f]->semValor();
    if (x.tensaoMaxima[f].existe) aelUltimosExtremosTensaoMaxima[f]->definir((uint16_t)x.tensaoMaxima[f].valor);
    else                          aelUltimosExtremosTensaoMaxima[f]->semValor();
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (x.aparenteMaxima[s].existe) aelUltimosExtremosAparenteMaxima[s]->definir(x.aparenteMaxima[s].valor);
    else                            aelUltimosExtremosAparenteMaxima[s]->semValor();
  }
}

static const LigacoesDoMotorEletrico AEL_LIGACOES = {nullptr, aelHoraLegal, aelMinutoFechado,
                                                     aelExtremosFechados};

static const LigacoesDoMotorEletrico& aelLigacoes() { return AEL_LIGACOES; }

// ---------------------------------------------------------------------------
//  Os indicadores
// ---------------------------------------------------------------------------

template <typename T>
static T* aelCampo(uint8_t ambito, uint8_t serie, uint8_t indicador) {
  return static_cast<T*>(aelIndicador[ambito][serie][indicador]);
}

static void aelDefinirDecimas(CampoDecimas* campo, int16_t decimas) {
  if (campo == nullptr) return;
  if (decimas < 0) campo->semValor();
  else             campo->definir((uint16_t)decimas);
}

static void aelDefinirOrigem(CampoDaOrigem* campo, const ExtremoEletrico& e) {
  if (campo == nullptr) return;
  if (e.existe) campo->definir(e.medido ? VALOR_MEDIDO : VALOR_RECONSTRUIDO);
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
    eletricoIndicadores(aelDias, AEL_LIGACOES, DIAS_DOS_AMBITOS_ELETRICOS[a], agoraUtc, r);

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
//  A potência ativa mínima do dia
// ---------------------------------------------------------------------------

//  A data legal em que começou a janela das horas a que este UTC pertence;
//  zero fora dela, ou sem hora legal.
static int32_t aelJanelaDe(int64_t utc) {
  HoraLegalDoMotor h = {};
  if (!aelHoraLegal(nullptr, utc, h)) return 0;
  return eletricoDataDaJanelaHoraria(aelTrabalho.inicioDaMedicaoDaPotenciaAtivaMinima.valor,
                                     aelTrabalho.fimDaMedicaoDaPotenciaAtivaMinima.valor, h);
}

//  Um valor para a mínima de uma série. A primeira de cada janela recomeça a
//  conta; dentro dela, fica a menor. Uma medida menor passa a origem a
//  medida.
static void aelSomarPotenciaMinima(uint8_t serie, int64_t utc, int64_t valor, int64_t instanteEmMs, bool medido) {
  const int32_t janela = aelJanelaDe(utc);
  if (janela == 0) return;

  Dado<int32_t, true>& minima = *aelPotenciaMinima[serie];
  if (janela == aelJanelaDaPotenciaMinima[serie] && minima.valorJaExisteFuncao() && valor >= minima.valor) return;
  minima.definir(aelParaInt32(valor), instanteEmMs);
  aelOrigemDaPotenciaMinima[serie]->definir(medido ? VALOR_MEDIDO : VALOR_RECONSTRUIDO);
  aelJanelaDaPotenciaMinima[serie] = janela;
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

struct LeiturasEletricas {
  LeituraDoCodec tensao[ELETRICO_FASES];
  LeituraDoCodec aparente[ELETRICO_SERIES];
  LeituraDoCodec ativa[ELETRICO_SERIES];
  LeituraDoCodec importada[ELETRICO_SERIES];   // as parcelas da aparente, para o ICP
  LeituraDoCodec exportada[ELETRICO_SERIES];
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

static void aelCopiarLeituras(const EstadoCodecMundo& e, void* contexto) {
  LeiturasEletricas& l = *static_cast<LeiturasEletricas*>(contexto);
  l.tensao[0] = aelLeitura(e.tensaoL1);
  l.tensao[1] = aelLeitura(e.tensaoL2);
  l.tensao[2] = aelLeitura(e.tensaoL3);

  l.aparente[SERIE_TOTAL] = aelLeitura(e.potenciaAparente);
  l.aparente[SERIE_L1]    = aelLeitura(e.potenciaAparenteL1);
  l.aparente[SERIE_L2]    = aelLeitura(e.potenciaAparenteL2);
  l.aparente[SERIE_L3]    = aelLeitura(e.potenciaAparenteL3);

  l.ativa[SERIE_TOTAL] = aelLeitura(e.potenciaAtiva);
  l.ativa[SERIE_L1]    = aelLeitura(e.potenciaAtivaL1);
  l.ativa[SERIE_L2]    = aelLeitura(e.potenciaAtivaL2);
  l.ativa[SERIE_L3]    = aelLeitura(e.potenciaAtivaL3);

  l.importada[SERIE_TOTAL] = aelLeitura(e.potenciaAparenteImportada);
  l.importada[SERIE_L1]    = aelLeitura(e.potenciaAparenteImportadaL1);
  l.importada[SERIE_L2]    = aelLeitura(e.potenciaAparenteImportadaL2);
  l.importada[SERIE_L3]    = aelLeitura(e.potenciaAparenteImportadaL3);
  l.exportada[SERIE_TOTAL] = aelLeitura(e.potenciaAparenteExportada);
  l.exportada[SERIE_L1]    = aelLeitura(e.potenciaAparenteExportadaL1);
  l.exportada[SERIE_L2]    = aelLeitura(e.potenciaAparenteExportadaL2);
  l.exportada[SERIE_L3]    = aelLeitura(e.potenciaAparenteExportadaL3);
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

//  A aparente que o ICP vê numa série, pelo controlo da exportação (anexo B1):
//  desligado, a importada; ligado, no total a maior das duas, e numa fase a
//  que não for zero. Sem as parcelas lidas, a junção do codec_mundo.
static bool aelAparenteDoIcp(const LeiturasEletricas& l, uint8_t serie, int64_t& va, int64_t& instanteEmMs) {
  const LeituraDoCodec& mais  = l.importada[serie];
  const LeituraDoCodec& menos = l.exportada[serie];
  if (!mais.existe) {
    const LeituraDoCodec& s = l.aparente[serie];
    if (!s.tem) return false;
    va           = s.valor;
    instanteEmMs = s.instanteEmMs;
    return true;
  }
  if (!mais.tem) return false;
  va           = mais.valor;
  instanteEmMs = mais.instanteEmMs;
  if (aelTrabalho.controloDaExportacaoNoIcp.valor && menos.existe && menos.tem) {
    if (menos.instanteEmMs > instanteEmMs) instanteEmMs = menos.instanteEmMs;
    if (serie == SERIE_TOTAL) {
      if (menos.valor > va) va = menos.valor;
    } else if (va == 0) {
      va = menos.valor;
    }
  }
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
    registarLog(LOG_NOTA, LOG_EXCESSO_NO_ICP_TERMINOU, aelValorDoLog(serie, (instanteEmMs - c.desdeEmMs) / 1000LL));
  }
}

static void aelRecolherLeituras(int64_t agoraUtc) {
  LeiturasEletricas l = {};
  codecMundoConsultar(aelCopiarLeituras, &l);
  const bool aMedir = aelTrabalho.aMedirPotenciaAtivaMinimaDoDia.valorJaExisteFuncao() &&
                      aelTrabalho.aMedirPotenciaAtivaMinimaDoDia.valor;

  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    int64_t utc = 0;
    if (!aelMotor.tensaoExiste[f] || !aelLeituraNova(l.tensao[f], aelUltimaTensao[f], agoraUtc, utc)) continue;
    eletricoAmostrarTensao(aelMotor, f, utc, (uint16_t)l.tensao[f].valor, l.tensao[f].instanteEmMs);
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!aelSerieExiste(s)) continue;
    int64_t utc = 0;
    if (aelLeituraNova(l.aparente[s], aelUltimaAparente[s], agoraUtc, utc)) {
      eletricoAmostrarAparente(aelMotor, s, utc, (uint32_t)l.aparente[s].valor, l.aparente[s].instanteEmMs);
    }
    //  A potência mínima só com o agora dentro da janela: uma leitura
    //  atrasada de uma janela que já acabou não mexe em nada.
    if (aelLeituraNova(l.ativa[s], aelUltimaAtiva[s], agoraUtc, utc) && aMedir) {
      aelSomarPotenciaMinima(s, utc, l.ativa[s].valor, l.ativa[s].instanteEmMs, true);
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
  uint32_t potenciaContratada;   // VA
};

static void aelCopiarMundo(const EstadoSondagemMundo& e, void* contexto) {
  RetratoDoMundo& r = *static_cast<RetratoDoMundo*>(contexto);
  r.apurado            = e.mundoApurado.valorJaExisteFuncao() && e.mundoApurado.valor;
  r.trifasico          = e.numeroDeFases.valorJaExisteFuncao() && e.numeroDeFases.valor == FASES_TRIFASICO;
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
  aelLimitePorFase = eletricoLimiteDoIcpPorFase(aelContratada, (int64_t)d.potenciaMaximaPorFaseDoIcp.valor,
                                                aelTolerancia);

  ParametrosDoMotorEletrico p = {aelTrifasico, d.minimoDeAmostrasPorMedia.valor};
  eletricoIniciar(aelMotor, p, AEL_LIGACOES);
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
    if (aelTrifasico) d.limiarDoIcpPorFase.definir((uint32_t)eletricoLimiarDoIcp(aelTolerancia, aelLimitePorFase));
  }
  aelMarcarOQueExiste();
}

// ---------------------------------------------------------------------------
//  A reconstrução
// ---------------------------------------------------------------------------
//  Os resumos dos últimos 365 dias legais, dos ficheiros de médias e de
//  extremos; a potência mínima dos dois últimos dias, da aparente; e o último
//  minuto gravado antes deste arranque.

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

//  O último excesso de cada série na sessão anterior, se não terminou.
struct ProcuraDoExcesso {
  bool    vista[ELETRICO_SERIES];      // já se viu a entrada mais recente dela
  bool    aberto[ELETRICO_SERIES];
  int64_t utc[ELETRICO_SERIES];
  int64_t va[ELETRICO_SERIES];
};

static bool aelVisitarLog(void* contexto, const MensagemDeLog& m) {
  ProcuraDoExcesso& p = *static_cast<ProcuraDoExcesso*>(contexto);
  if (m.codigo != LOG_EXCESSO_NO_ICP && m.codigo != LOG_EXCESSO_NO_ICP_TERMINOU) return true;
  const int32_t serie = m.valor / AEL_ESCALA_DA_SERIE_NO_LOG;
  if (serie < 0 || serie >= ELETRICO_SERIES || p.vista[serie]) return true;
  p.vista[serie] = true;
  if (m.codigo == LOG_EXCESSO_NO_ICP && m.utcDoEvento > 0) {
    p.aberto[serie] = true;
    p.utc[serie]    = m.utcDoEvento;
    p.va[serie]     = m.valor % AEL_ESCALA_DA_SERIE_NO_LOG;
  }
  return true;
}

static void aelCopiarArranques(const EstadoSistema& e, void* contexto) {
  uint32_t& arranques = *static_cast<uint32_t*>(contexto);
  arranques = e.arranquesSemFaltarEnergia.valorJaExisteFuncao() ? e.arranquesSemFaltarEnergia.valor : 0;
}

//  Foi o ICP? Só quando faltou a energia, com um excesso aberto na sessão
//  anterior, e com o último minuto gravado dentro do tempo de disparo dele.
//  Sem minutos gravados, basta o excesso aberto.
static void aelJulgarOCorte(int64_t ultimoMinutoUtc) {
  EstadoAgregacaoEletrica& d = aelTrabalho;
  uint32_t arranques = 0;
  sistemaConsultar(aelCopiarArranques, &arranques);
  if (arranques != 1) {
    d.corteAnteriorPorExcessoNoIcp.definir(false);
    return;
  }

  ProcuraDoExcesso p = {};
  FiltroDeLogs     filtro;
  filtro.sessoesParaTras = 1;
  logsPercorrer(filtro, aelVisitarLog, &p);

  int8_t escolhida = -1;
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (p.aberto[s] && (escolhida < 0 || p.utc[s] > p.utc[escolhida])) escolhida = (int8_t)s;
  }
  if (escolhida < 0) {
    d.corteAnteriorPorExcessoNoIcp.definir(false);
    return;
  }

  const int64_t limite  = (escolhida == SERIE_TOTAL) ? aelContratada : aelLimitePorFase;
  const int64_t disparo = eletricoTempoDeDisparoMs(d.constanteQDoIcp.valor, aelTolerancia, limite, p.va[escolhida]);
  const int64_t ateS    = (disparo >= 0) ? disparo / 1000LL : AEL_DISPARO_MAXIMO_SEM_CURVA_S;
  const int64_t excesso = p.utc[escolhida];
  const bool    provavel =
      ultimoMinutoUtc == 0 || (ultimoMinutoUtc + ELETRICO_MINUTO_S >= excesso &&
                               ultimoMinutoUtc <= excesso + ateS + AEL_FOLGA_DO_CORTE_S);
  d.corteAnteriorPorExcessoNoIcp.definir(provavel);
  if (provavel) {
    const int64_t duracao = (ultimoMinutoUtc > excesso) ? ultimoMinutoUtc + ELETRICO_MINUTO_S - excesso : 0;
    registarLog(LOG_EVENTO, LOG_CORTE_PROVAVEL_POR_EXCESSO, aelValorDoLog((uint8_t)escolhida, duracao));
  }
}

static void aelReconstruir(int64_t agoraUtc) {
  EstadoAgregacaoEletrica& d = aelTrabalho;
  d.reconstrucaoIniciadaEmMs.definir(agoraEmMs());

  LigacoesDoMotor datas = {};
  datas.horaLegal       = aelHoraLegal;
  const int32_t hoje    = motorDataLegal(datas, agoraUtc);
  const int64_t desde   = (hoje != 0) ? motorMeiaNoite(datas, motorDataMenosDias(hoje, ELETRICO_DIAS_DOS_RESUMOS - 2), agoraUtc) : 0;
  const int64_t desdeDaPotenciaMinima = agoraUtc - AEL_DIAS_DA_POTENCIA_MINIMA * MOTOR_DIA_S;

  int64_t ultimoMinutoUtc = 0;
  if (!armazenamentoGuardaRegistos() || desde <= 0 || aelDias == nullptr || aelBloco == nullptr) {
    d.resultadoDaReconstrucao.definir(RECONSTRUCAO_ELETRICA_SEM_FICHEIROS);
  } else {
    d.reconstrucaoDesdeEmUtc.definir(desde);
    estadoDaTarefa.publicar(d);

    bool     falhou = false;
    uint32_t lidos  = 0;

    lidos += aelLerFamilia(aelFamiliaDosMinutos(), aelTamanhoDosMinutos(), ELETRICO_MINUTO_S, desde, agoraUtc, falhou,
                           [&](const uint8_t* registo, int64_t utc) {
                             MinutoEletrico m;
                             if (!aelDescodificarMinuto(registo, utc, m)) return;
                             eletricoSomarMinuto(aelDias, AEL_LIGACOES, m);
                             ultimoMinutoUtc = utc;
                             if (utc < desdeDaPotenciaMinima) return;
                             int64_t instante = 0;
                             relogioInstanteDe(utc, instante);
                             for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
                               if (aelSerieExiste(s) && m.temAparente[s]) {
                                 aelSomarPotenciaMinima(s, utc, m.aparente[s], instante, false);
                               }
                             }
                           });
    if (falhou) registarLog(LOG_AVISO, LOG_RECONSTRUCAO_ELETRICA_FALHOU, (int32_t)aelFamiliaDosMinutos());

    bool falhouNosExtremos = false;
    lidos += aelLerFamilia(aelFamiliaDosExtremos(), aelTamanhoDosExtremos(), ELETRICO_INTERVALO_S, desde, agoraUtc,
                           falhouNosExtremos, [&](const uint8_t* registo, int64_t utc) {
                             ExtremosEletricos x;
                             if (aelDescodificarExtremos(registo, utc, x)) eletricoSomarExtremos(aelDias, AEL_LIGACOES, x);
                           });
    if (falhouNosExtremos) {
      registarLog(LOG_AVISO, LOG_RECONSTRUCAO_ELETRICA_FALHOU, (int32_t)aelFamiliaDosExtremos());
    }

    d.registosLidosNaReconstrucao.definir(lidos);
    d.resultadoDaReconstrucao.definir((falhou || falhouNosExtremos) ? RECONSTRUCAO_ELETRICA_LEITURA_FALHOU
                                                                     : RECONSTRUCAO_ELETRICA_CONCLUIDA);
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_ELETRICA_CONCLUIDA, aelParaInt32((int64_t)lidos));
  }

  if (ultimoMinutoUtc > 0) d.ultimoRegistoAntesDoArranqueEmUtc.definir(ultimoMinutoUtc);
  aelJulgarOCorte(ultimoMinutoUtc);
  aelPublicarIndicadores(agoraUtc);
  d.reconstrucaoConcluidaEmMs.definir(agoraEmMs());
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

  //  Se a janela das horas da potência mínima está aberta agora.
  HoraLegalDoMotor h = {};
  if (aelHoraLegal(nullptr, agoraUtc, h)) {
    d.aMedirPotenciaAtivaMinimaDoDia.definir(eletricoNaJanelaHoraria(
        d.inicioDaMedicaoDaPotenciaAtivaMinima.valor, d.fimDaMedicaoDaPotenciaAtivaMinima.valor, h.hora));
  }

  aelRecolherLeituras(agoraUtc);
  eletricoFecharPorTempo(aelMotor, agoraUtc);

  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!aelSerieExiste(s)) continue;
    aelEmExcesso[s]->definir(aelIcp[s].emExcesso);
    if (aelIcp[s].emExcesso) aelDisparoPrevisto[s]->definir(aelIcp[s].disparoPrevistoEmMs);
    else                     aelDisparoPrevisto[s]->semValor();
  }

  if (aelRefazerIndicadores) {
    aelRefazerIndicadores = false;
    aelPublicarIndicadores(agoraUtc);
  }
}

static void agregacaoEletricaTarefa(void* /*parametro*/) {
  //  Os parâmetros gravados, antes de qualquer conta.
  configuracaoCarregar(REGISTO_DA_TAREFA, &aelTrabalho);

  SituacaoDaAgregacaoEletrica situacao = ELETRICA_A_ESPERA_DO_MUNDO;
  for (;;) {
    const RetratoDoMundo mundo = aelLerMundo();

    //  O mundo retirado em regime é sempre parar: vem aí um reinício.
    if (situacao == ELETRICA_EM_REGIME && !mundo.apurado) situacao = ELETRICA_PARADA;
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
      situacao = ELETRICA_EM_REGIME;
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

static void aelTraduzirCorte(int32_t valor, char* destino, size_t tamanho) {
  aelTraduzirDuracao("%s, com %s de excesso até ao último minuto gravado", valor, destino, tamanho);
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
  LOGS_REGISTAR_TRADUTOR(LOG_CORTE_PROVAVEL_POR_EXCESSO,      aelTraduzirCorte);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_ELETRICA_CONCLUIDA, aelTraduzirConcluida);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_ELETRICA_FALHOU,    aelTraduzirFalhou);

  estadoDaTarefa.publicar(aelTrabalho);

  if (xTaskCreatePinnedToCore(agregacaoEletricaTarefa, "agregacao_eletrica", PILHA_DA_AGREGACAO_ELETRICA, nullptr,
                              PRIORIDADE_DA_AGREGACAO_ELETRICA, &agregacaoEletricaHandle,
                              NUCLEO_DA_AGREGACAO_ELETRICA) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DA_AGREGACAO_ELETRICA);
  }
}
