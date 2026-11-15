// ============================================================================
//  ambiente.cpp — A temperatura e a humidade da divisão
//
//  PAPEL
//    Lê o SHT30 de 15 em 15 s, alinhado aos 00, 15, 30 e 45 s, corrige as
//    leituras pelos parâmetros, e junta-as aos quartos de hora: a média, a
//    mínima e a máxima de cada um vão para o armazenamento (a família
//    ambiente) e para os resumos dos dias, de onde saem os indicadores de
//    hoje e dos últimos 30 dias.
//
//  O SENSOR, POR I2C, SÓ DESTA TAREFA. Pelo driver i2c_master do ESP-IDF,
//  com prazo em cada transação: um sensor que encrava devolve um erro, e não
//  prende a tarefa. Mede-se em modo único e SEM clock stretching (0x2400): o
//  sensor nunca segura o SCL. Cada palavra traz o CRC dela, e uma leitura com
//  o CRC errado não conta.
//
//  A RECUPERAÇÃO sobe por degraus, com as leituras falhadas seguidas:
//    1  soltar o barramento: 9 impulsos no SCL e um STOP, para libertar um
//       sensor que ficou a meio de um byte a segurar o SDA
//    2  reiniciar o sensor por software (0x30A2)
//    3  reiniciar o sensor pelo NRST, só com o pino ligado
//    4  desfazer o driver do I2C e criá-lo de novo
//  e volta ao primeiro. Os degraus saem no log só na primeira volta.
//
//  A CORREÇÃO, por passos que ficam todos no estado: a temperatura por
//  m × lida + b; a humidade passa para a temperatura corrigida pelo fator do
//  orvalho (a razão das pressões de saturação, Magnus), leva a reta dela, e
//  corta-se entre 0 e 100. O ponto de orvalho sai dos valores corrigidos.
//
//  O QUARTO DE HORA vai do :00 ao :14:59, e fecha quando chega a primeira
//  leitura do seguinte, ou pelo relógio. Num reinício anunciado, o quarto a
//  meio grava-se antes, na posição dele, e o arranque seguinte retoma-o com
//  o peso do tempo que cobria; num quarto já passado, fica como o registo
//  dele, e o novo começa vazio.
//
//  O porquê: documentação do ambiente, 20.
// ============================================================================

#include "ambiente.h"
#include "registo.h"
#include "logs.h"
#include "valores.h"
#include "configuracao.h"
#include "armazenamento.h"
#include "relogio.h"
#include "sistema.h"
#include "motor_de_energia.h"   // as datas legais

#include <driver/i2c_master.h>
#include <esp_heap_caps.h>
#include <math.h>

#define LISTA_DADOS     "ambiente_dados.h"
#define ESTADO          EstadoAmbiente
#define NOME_DA_TAREFA  "ambiente"
#define BLOCO_DA_TAREFA BLOCO_DO_AMBIENTE
#define ESTADO_NA_PSRAM true
#include "gerar_tabela.h"

static TaskHandle_t ambienteHandle = nullptr;

// ---------------------------------------------------------------------------
//  Medidas
// ---------------------------------------------------------------------------

static const int64_t AMB_CADENCIA_S   = 15LL;
static const int64_t AMB_CADENCIA_MS  = AMB_CADENCIA_S * 1000LL;
//  A leitura acorda um pouco depois do segundo alinhado, para cair sempre
//  dentro dele, e não no fim do anterior.
static const int64_t AMB_FOLGA_DO_ALINHAMENTO_MS = 100LL;

//  Entre leituras, de quanto em quanto se olha para um reinício anunciado.
static const int64_t AMB_VIGIA_DO_REINICIO_MS = 500LL;

//  Sem uma leitura aceite durante isto, os valores ficam sem valor e o sensor
//  sem resposta: quatro leituras perdidas.
static const int64_t AMB_VALIDADE_MS = 60000LL;

static const int64_t AMB_QUARTO_S = INTERVALO_DOS_REGISTOS_DE_AMBIENTE_S;

//  Hoje e os 30 dias anteriores. Os âmbitos são os da agregacao_eletrica
//  (DIAS_DOS_AMBITOS_ELETRICOS).
static const uint16_t AMB_DIAS_DOS_RESUMOS = 31;

//  A reconstrução lê aos blocos de 192 registos: dois dias.
static const uint16_t AMB_REGISTOS_POR_BLOCO = 192;

// --- o I2C e o sensor -------------------------------------------------------
static const int     AMB_PRAZO_DO_I2C_MS        = 50;
static const int64_t AMB_ESPERA_DA_MEDICAO_MS   = 20LL;   // a ficha dá 15 ms em alta repetibilidade
static const int64_t AMB_ESPERA_DO_REINICIO_MS  = 2LL;    // a ficha dá 1,5 ms
static const uint8_t AMB_FALHAS_ANTES_DA_RECUPERACAO = 2;
static const uint8_t AMB_DEGRAUS = 4;
//  O registo de estado lê-se a cada tantas leituras: de minuto a minuto.
static const uint8_t AMB_LEITURAS_ENTRE_ESTADOS = 4;

static const uint16_t SHT_MEDIR_SEM_STRETCHING = 0x2400;   // modo único, alta repetibilidade
static const uint16_t SHT_LER_ESTADO           = 0xF32D;
static const uint16_t SHT_LIMPAR_ESTADO        = 0x3041;
static const uint16_t SHT_REINICIAR            = 0x30A2;
static const uint16_t SHT_DESLIGAR_AQUECEDOR   = 0x3066;
static const uint16_t SHT_BIT_DO_AQUECEDOR     = 1u << 13;
static const uint16_t SHT_BIT_DO_REINICIO      = 1u << 4;

// --- Magnus, com os coeficientes da Sensirion (sobre água, −45 a 60 °C) ----
static const float MAGNUS_B = 17.62f;
static const float MAGNUS_C = 243.12f;   // °C

// ---------------------------------------------------------------------------
//  O estado de trabalho
// ---------------------------------------------------------------------------

static EstadoAmbiente& ambTrabalho = reservarNaPsram<EstadoAmbiente>();

static i2c_master_bus_handle_t ambBarramento = nullptr;
static i2c_master_dev_handle_t ambSensor     = nullptr;

static uint32_t  ambFalhasSeguidas     = 0;
static esp_err_t ambErroDoEpisodio     = ESP_OK;   // o da primeira falha seguida
static bool      ambBarramentoFalhouDito = false;
static uint8_t   ambLeiturasAteAoEstado = 0;
static int64_t   ambEstadoLidoEmMs      = 0;
static int64_t   ambArranqueEmMs        = 0;

//  O reinício anunciado: em regime há um quarto de hora a meio, e entrega-se
//  uma vez. Lidas pelo sistema, na tarefa dele: cada uma lê-se numa
//  instrução.
static volatile bool ambEmRegime          = false;
static volatile bool ambParcialEntregue   = false;

static uint32_t ambRegistosEntregues = 0;
static uint32_t ambRegistosRecusados = 0;

// ---------------------------------------------------------------------------
//  Os extremos, os quartos e os dias
// ---------------------------------------------------------------------------

//  Um extremo, com o momento em que aconteceu. O de uma leitura deste
//  arranque tem o instante dela; o de um ficheiro, o início do quarto de hora
//  e o instante a zero.
struct ExtremoDoAmbiente {
  bool          existe;
  int16_t       valor;          // décimas de °C, ou % inteiros
  int64_t       utc;
  int64_t       instanteEmMs;   // 0 = do ficheiro
  OrigemDoValor origem;
};

//  O quarto de hora aberto. A soma da humidade vai em décimas, para a média
//  arredondar certo.
struct QuartoDoAmbiente {
  int64_t           inicioUtc;   // 0 = nenhum
  uint32_t          leituras;
  int64_t           somaDaTemperatura;   // décimas
  int64_t           somaDaHumidade;      // décimas de %
  ExtremoDoAmbiente temperaturaMinima, temperaturaMaxima;
  ExtremoDoAmbiente humidadeMinima, humidadeMaxima;
};

//  Um quarto de hora fechado, como vai para o ficheiro.
struct RegistoDoAmbiente {
  int64_t  utc;
  bool     temTemperaturaMedia, temTemperaturaMinima, temTemperaturaMaxima;
  int16_t  temperaturaMedia, temperaturaMinima, temperaturaMaxima;   // décimas
  bool     temHumidadeMedia, temHumidadeMinima, temHumidadeMaxima;
  uint8_t  humidadeMedia, humidadeMinima, humidadeMaxima;            // %
};

//  O resumo de um dia legal: os extremos e as somas das médias dos quartos.
struct DiaDoAmbiente {
  int32_t           data;        // AAAAMMDD; 0 = vazio
  ExtremoDoAmbiente temperaturaMinima, temperaturaMaxima;
  ExtremoDoAmbiente humidadeMinima, humidadeMaxima;
  int64_t           somaDaTemperatura;   // das médias, em décimas
  int64_t           somaDaHumidade;      // das médias, em %
  uint32_t          quartos;             // com média
};

//  O dia legal em curso, para a hora legal só se perguntar quando um quarto
//  sai dele.
struct DiaEmCursoDoAmbiente {
  int32_t data;
  int64_t inicioUtc;
  int64_t fimUtc;    // a meia-noite seguinte, já fora do dia
};

static QuartoDoAmbiente ambQuarto = {};
static DiaDoAmbiente*   ambDias   = nullptr;   // AMB_DIAS_DOS_RESUMOS, na PSRAM
static uint8_t*         ambBloco  = nullptr;   // a reconstrução, na PSRAM
static size_t           ambTamanhoDoBloco = 0;

// ---------------------------------------------------------------------------
//  Os campos dos indicadores, pelo índice
// ---------------------------------------------------------------------------
//  São gerados; chega-se a eles pelo âmbito e pelo indicador, a partir da
//  tabela: o número diz o lugar, e a posição diz onde está o campo.

static void* ambIndicador[NUMERO_DE_AMBITOS_ELETRICOS][NUMEROS_POR_INDICADOR_DO_AMBIENTE];

static void ambLigarCampos() {
  memset(ambIndicador, 0, sizeof(ambIndicador));
  uint8_t* base = reinterpret_cast<uint8_t*>(&ambTrabalho);
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    const LinhaDado& l = TABELA_DE_DADOS[i];
    if (l.numero < INICIO_DOS_INDICADORES_DO_AMBIENTE) continue;
    const uint16_t resto  = (uint16_t)(l.numero - INICIO_DOS_INDICADORES_DO_AMBIENTE);
    const uint8_t  ambito = (uint8_t)(resto / NUMEROS_POR_AMBITO_DO_AMBIENTE);
    const uint8_t  ind    = (uint8_t)(resto % NUMEROS_POR_AMBITO_DO_AMBIENTE);
    if (ambito >= NUMERO_DE_AMBITOS_ELETRICOS || ind >= NUMEROS_POR_INDICADOR_DO_AMBIENTE) continue;
    ambIndicador[ambito][ind] = base + l.posicao;
  }
}

template <typename T>
static T* ambCampo(uint8_t ambito, uint8_t indicador) {
  return static_cast<T*>(ambIndicador[ambito][indicador]);
}

// ---------------------------------------------------------------------------
//  Contas pequenas
// ---------------------------------------------------------------------------

static int16_t ambParaInt16(float valor) {
  const long arredondado = lroundf(valor);
  if (arredondado > INT16_MAX) return INT16_MAX;
  if (arredondado < INT16_MIN) return INT16_MIN;
  return (int16_t)arredondado;
}

static uint8_t ambPercentagem(float valor) {
  if (!(valor > 0.0f)) return 0;    // também o NAN
  if (valor > 100.0f) return 100;
  return (uint8_t)lroundf(valor);
}

//  A divisão arredondada ao mais próximo, com sinal.
static int64_t ambDividir(int64_t soma, int64_t quantos) {
  if (quantos <= 0) return 0;
  return (soma >= 0) ? (soma + quantos / 2) / quantos : -((-soma + quantos / 2) / quantos);
}

//  A pressão de saturação do vapor de água, em hPa (Magnus).
static float ambPressaoDeSaturacao(float graus) { return 6.112f * expf(MAGNUS_B * graus / (MAGNUS_C + graus)); }

//  O CRC-8 do SHT30: polinómio 0x31, começa em 0xFF.
static uint8_t ambCrc(const uint8_t* bytes, size_t quantos) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < quantos; i++) {
    crc ^= bytes[i];
    for (uint8_t b = 0; b < 8; b++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
  }
  return crc;
}

//  Big-endian, como os outros registos.
static void ambEscrever16(uint8_t* destino, uint16_t valor) {
  destino[0] = (uint8_t)(valor >> 8);
  destino[1] = (uint8_t)valor;
}

static uint16_t ambLer16(const uint8_t* origem) { return (uint16_t)(((uint16_t)origem[0] << 8) | origem[1]); }

//  A temperatura no registo: décimas + 32768, e 0xFFFF sem valor.
static uint16_t ambTemperaturaParaRegisto(bool tem, int16_t decimas) {
  return tem ? (uint16_t)((int32_t)decimas + DESVIO_DA_TEMPERATURA_NO_REGISTO) : REGISTO_SEM_VALOR_16;
}

static bool ambTemperaturaDoRegisto(uint16_t valor, int16_t& decimas) {
  if (valor == REGISTO_SEM_VALOR_16) return false;
  decimas = (int16_t)((int32_t)valor - (int32_t)DESVIO_DA_TEMPERATURA_NO_REGISTO);
  return true;
}

//  O nascimento de um extremo: o instante da leitura, ou o do início do
//  quarto, se veio de um ficheiro.
static int64_t ambNascimento(const ExtremoDoAmbiente& e) {
  if (e.instanteEmMs != 0) return e.instanteEmMs;
  int64_t instante = 0;
  relogioInstanteDe(e.utc, instante);
  return instante;
}

//  Um extremo novo contra o que lá está. Num empate fica o mais recente; no
//  mesmo segundo, a melhor origem (a leitura ganha à média).
static bool ambGanha(const ExtremoDoAmbiente& novo, const ExtremoDoAmbiente& atual, bool minimo) {
  if (!novo.existe) return false;
  if (!atual.existe) return true;
  if (novo.valor != atual.valor) return minimo ? (novo.valor < atual.valor) : (novo.valor > atual.valor);
  if (novo.utc != atual.utc) return novo.utc > atual.utc;
  return (int)novo.origem < (int)atual.origem;
}

static void ambJuntarMinimo(ExtremoDoAmbiente& atual, const ExtremoDoAmbiente& novo) {
  if (ambGanha(novo, atual, true)) atual = novo;
}

static void ambJuntarMaximo(ExtremoDoAmbiente& atual, const ExtremoDoAmbiente& novo) {
  if (ambGanha(novo, atual, false)) atual = novo;
}

static ExtremoDoAmbiente ambExtremo(bool tem, int16_t valor, int64_t utc, OrigemDoValor origem) {
  ExtremoDoAmbiente e = {};
  if (!tem) return e;
  e.existe = true;
  e.valor  = valor;
  e.utc    = utc;
  e.origem = origem;
  return e;
}

// ---------------------------------------------------------------------------
//  As datas legais
// ---------------------------------------------------------------------------

static bool ambHoraLegal(void*, int64_t utc, HoraLegalDoMotor& destino) {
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

static LigacoesDoMotor ambDatas() {
  LigacoesDoMotor l = {};
  l.horaLegal       = ambHoraLegal;
  return l;
}

//  A data legal de um UTC; zero sem hora legal. Com um dia em curso, usa-o e
//  atualiza-o.
static int32_t ambDataLegal(int64_t utc, DiaEmCursoDoAmbiente* emCurso) {
  if (emCurso != nullptr && emCurso->data != 0 && utc >= emCurso->inicioUtc && utc < emCurso->fimUtc) {
    return emCurso->data;
  }
  const LigacoesDoMotor datas = ambDatas();
  const int32_t         data  = motorDataLegal(datas, utc);
  if (emCurso != nullptr && data != 0) {
    emCurso->data      = data;
    emCurso->inicioUtc = motorMeiaNoite(datas, data, utc);
    emCurso->fimUtc    = motorMeiaNoite(datas, motorDataMenosDias(data, -1), utc + MOTOR_DIA_S);
    if (emCurso->inicioUtc == 0 || emCurso->fimUtc <= emCurso->inicioUtc) emCurso->data = 0;
  }
  return data;
}

//  O lugar de uma data no anel dos dias.
static size_t ambLugarDoDia(int32_t data) {
  const int64_t dias = motorDiasDesdeEpoca(data);
  return (size_t)(((dias % AMB_DIAS_DOS_RESUMOS) + AMB_DIAS_DOS_RESUMOS) % AMB_DIAS_DOS_RESUMOS);
}

static DiaDoAmbiente* ambDiaDe(int32_t data) {
  if (ambDias == nullptr || data == 0) return nullptr;
  DiaDoAmbiente& d = ambDias[ambLugarDoDia(data)];
  if (d.data != data) {
    d      = DiaDoAmbiente();
    d.data = data;
  }
  return &d;
}

// ---------------------------------------------------------------------------
//  Os registos, de e para o ficheiro
// ---------------------------------------------------------------------------
//  armazenamento.h tem a forma: Tmédia, Tmín, Tmáx, Hmédia, Hmín, Hmáx.

static void ambMontarRegisto(const RegistoDoAmbiente& r, uint8_t* bytes) {
  ambEscrever16(bytes,     ambTemperaturaParaRegisto(r.temTemperaturaMedia, r.temperaturaMedia));
  ambEscrever16(bytes + 2, ambTemperaturaParaRegisto(r.temTemperaturaMinima, r.temperaturaMinima));
  ambEscrever16(bytes + 4, ambTemperaturaParaRegisto(r.temTemperaturaMaxima, r.temperaturaMaxima));
  bytes[6] = r.temHumidadeMedia  ? r.humidadeMedia  : REGISTO_SEM_VALOR_8;
  bytes[7] = r.temHumidadeMinima ? r.humidadeMinima : REGISTO_SEM_VALOR_8;
  bytes[8] = r.temHumidadeMaxima ? r.humidadeMaxima : REGISTO_SEM_VALOR_8;
}

//  Falso se o registo não tem valor nenhum.
static bool ambDescodificarRegisto(const uint8_t* bytes, int64_t utc, RegistoDoAmbiente& r) {
  r     = RegistoDoAmbiente();
  r.utc = utc;
  r.temTemperaturaMedia  = ambTemperaturaDoRegisto(ambLer16(bytes), r.temperaturaMedia);
  r.temTemperaturaMinima = ambTemperaturaDoRegisto(ambLer16(bytes + 2), r.temperaturaMinima);
  r.temTemperaturaMaxima = ambTemperaturaDoRegisto(ambLer16(bytes + 4), r.temperaturaMaxima);
  r.temHumidadeMedia  = bytes[6] != REGISTO_SEM_VALOR_8;
  r.temHumidadeMinima = bytes[7] != REGISTO_SEM_VALOR_8;
  r.temHumidadeMaxima = bytes[8] != REGISTO_SEM_VALOR_8;
  r.humidadeMedia  = bytes[6];
  r.humidadeMinima = bytes[7];
  r.humidadeMaxima = bytes[8];
  return r.temTemperaturaMedia || r.temTemperaturaMinima || r.temTemperaturaMaxima || r.temHumidadeMedia ||
         r.temHumidadeMinima || r.temHumidadeMaxima;
}

//  O registo de um quarto de hora a partir das leituras dele.
static bool ambRegistoDoQuarto(const QuartoDoAmbiente& q, RegistoDoAmbiente& r) {
  r     = RegistoDoAmbiente();
  r.utc = q.inicioUtc;
  if (q.inicioUtc <= 0 || q.leituras == 0) return false;
  r.temTemperaturaMedia  = true;
  r.temperaturaMedia     = (int16_t)ambDividir(q.somaDaTemperatura, (int64_t)q.leituras);
  r.temHumidadeMedia     = true;
  r.humidadeMedia        = (uint8_t)ambDividir(q.somaDaHumidade, (int64_t)q.leituras * 10LL);
  r.temTemperaturaMinima = q.temperaturaMinima.existe;
  r.temperaturaMinima    = q.temperaturaMinima.valor;
  r.temTemperaturaMaxima = q.temperaturaMaxima.existe;
  r.temperaturaMaxima    = q.temperaturaMaxima.valor;
  r.temHumidadeMinima    = q.humidadeMinima.existe;
  r.humidadeMinima       = (uint8_t)q.humidadeMinima.valor;
  r.temHumidadeMaxima    = q.humidadeMaxima.existe;
  r.humidadeMaxima       = (uint8_t)q.humidadeMaxima.valor;
  return true;
}

static void ambEntregar(const RegistoDoAmbiente& r) {
  uint8_t bytes[TAMANHO_DO_REGISTO_DE_AMBIENTE];
  ambMontarRegisto(r, bytes);
  if (armazenamentoGravarRegisto(FAMILIA_AMBIENTE, r.utc, bytes, TAMANHO_DO_REGISTO_DE_AMBIENTE)) {
    ambRegistosEntregues++;
  } else {
    ambRegistosRecusados++;
  }
}

// ---------------------------------------------------------------------------
//  Os resumos dos dias
// ---------------------------------------------------------------------------

//  Um quarto de hora fechado no dia dele: a média nas somas, os extremos com
//  a origem que trazem. Na reconstrução, a média entra também como extremo
//  adaptado, que preenche um registo sem extremos.
static void ambSomarAoDia(const RegistoDoAmbiente& r, const ExtremoDoAmbiente* extremos, bool comAdaptados,
                          DiaEmCursoDoAmbiente* emCurso) {
  DiaDoAmbiente* d = ambDiaDe(ambDataLegal(r.utc, emCurso));
  if (d == nullptr) return;
  if (r.temTemperaturaMedia && r.temHumidadeMedia) {
    d->somaDaTemperatura += r.temperaturaMedia;
    d->somaDaHumidade    += r.humidadeMedia;
    d->quartos++;
  }
  ambJuntarMinimo(d->temperaturaMinima, extremos[0]);
  ambJuntarMaximo(d->temperaturaMaxima, extremos[1]);
  ambJuntarMinimo(d->humidadeMinima, extremos[2]);
  ambJuntarMaximo(d->humidadeMaxima, extremos[3]);
  if (!comAdaptados) return;
  const ExtremoDoAmbiente t = ambExtremo(r.temTemperaturaMedia, r.temperaturaMedia, r.utc, VALOR_ADAPTADO);
  const ExtremoDoAmbiente h = ambExtremo(r.temHumidadeMedia, (int16_t)r.humidadeMedia, r.utc, VALOR_ADAPTADO);
  ambJuntarMinimo(d->temperaturaMinima, t);
  ambJuntarMaximo(d->temperaturaMaxima, t);
  ambJuntarMinimo(d->humidadeMinima, h);
  ambJuntarMaximo(d->humidadeMaxima, h);
}

//  Os extremos de um registo de ficheiro: o início do quarto como instante.
static void ambExtremosDoRegisto(const RegistoDoAmbiente& r, ExtremoDoAmbiente* destino) {
  destino[0] = ambExtremo(r.temTemperaturaMinima, r.temperaturaMinima, r.utc, VALOR_RECONSTRUIDO);
  destino[1] = ambExtremo(r.temTemperaturaMaxima, r.temperaturaMaxima, r.utc, VALOR_RECONSTRUIDO);
  destino[2] = ambExtremo(r.temHumidadeMinima, (int16_t)r.humidadeMinima, r.utc, VALOR_RECONSTRUIDO);
  destino[3] = ambExtremo(r.temHumidadeMaxima, (int16_t)r.humidadeMaxima, r.utc, VALOR_RECONSTRUIDO);
}

// ---------------------------------------------------------------------------
//  Os indicadores
// ---------------------------------------------------------------------------

static void ambDefinirOrigem(Dado<OrigemDoValor, false>* campo, const ExtremoDoAmbiente& e) {
  if (campo == nullptr) return;
  if (e.existe) campo->definir(e.origem);
  else          campo->semValor();
}

static void ambDefinirTemperatura(Dado<int16_t, true>* campo, const ExtremoDoAmbiente& e) {
  if (campo == nullptr) return;
  if (e.existe) campo->definir(e.valor, ambNascimento(e));
  else          campo->semValor();
}

static void ambDefinirHumidade(Dado<uint8_t, true>* campo, const ExtremoDoAmbiente& e) {
  if (campo == nullptr) return;
  if (e.existe) campo->definir((uint8_t)e.valor, ambNascimento(e));
  else          campo->semValor();
}

static void ambPublicarIndicadores(int64_t agoraUtc) {
  const LigacoesDoMotor datas = ambDatas();
  const int32_t         hoje  = motorDataLegal(datas, agoraUtc);
  //  A janela do tempo conhecido acaba no início do quarto aberto: só os
  //  quartos fechados contam.
  const int64_t fimDaJanela = agoraUtc - agoraUtc % AMB_QUARTO_S;

  for (uint8_t a = 0; a < NUMERO_DE_AMBITOS_ELETRICOS; a++) {
    ExtremoDoAmbiente tMin = {}, tMax = {}, hMin = {}, hMax = {};
    int64_t           somaT = 0, somaH = 0, quartos = 0, inicioUtc = 0;

    if (hoje != 0 && ambDias != nullptr) {
      const int32_t primeiro = motorDataMenosDias(hoje, (int32_t)DIAS_DOS_AMBITOS_ELETRICOS[a] - 1);
      inicioUtc              = motorMeiaNoite(datas, primeiro, agoraUtc);
      for (uint16_t i = 0; i < DIAS_DOS_AMBITOS_ELETRICOS[a]; i++) {
        const int32_t        data = motorDataMenosDias(hoje, i);
        const DiaDoAmbiente& d    = ambDias[ambLugarDoDia(data)];
        if (d.data != data) continue;
        ambJuntarMinimo(tMin, d.temperaturaMinima);
        ambJuntarMaximo(tMax, d.temperaturaMaxima);
        ambJuntarMinimo(hMin, d.humidadeMinima);
        ambJuntarMaximo(hMax, d.humidadeMaxima);
        somaT   += d.somaDaTemperatura;
        somaH   += d.somaDaHumidade;
        quartos += d.quartos;
      }
      //  O quarto aberto é sempre de hoje: começa depois da meia-noite.
      if (ambQuarto.inicioUtc >= inicioUtc && ambQuarto.inicioUtc > 0) {
        ambJuntarMinimo(tMin, ambQuarto.temperaturaMinima);
        ambJuntarMaximo(tMax, ambQuarto.temperaturaMaxima);
        ambJuntarMinimo(hMin, ambQuarto.humidadeMinima);
        ambJuntarMaximo(hMax, ambQuarto.humidadeMaxima);
      }
    }

    Dado<int64_t, false>& inicio = (a == AMBITO_ELETRICO_HOJE) ? ambTrabalho.hojeInicioEmUtc
                                                               : ambTrabalho.ultimos30DiasInicioEmUtc;
    if (inicioUtc > 0) inicio.definir(inicioUtc);
    else               inicio.semValor();

    ambDefinirTemperatura(ambCampo<Dado<int16_t, true>>(a, INDICADOR_TEMPERATURA_MINIMA), tMin);
    ambDefinirOrigem(ambCampo<Dado<OrigemDoValor, false>>(a, INDICADOR_TEMPERATURA_MINIMA_ORIGEM), tMin);
    ambDefinirTemperatura(ambCampo<Dado<int16_t, true>>(a, INDICADOR_TEMPERATURA_MAXIMA), tMax);
    ambDefinirOrigem(ambCampo<Dado<OrigemDoValor, false>>(a, INDICADOR_TEMPERATURA_MAXIMA_ORIGEM), tMax);
    ambDefinirHumidade(ambCampo<Dado<uint8_t, true>>(a, INDICADOR_HUMIDADE_MINIMA), hMin);
    ambDefinirOrigem(ambCampo<Dado<OrigemDoValor, false>>(a, INDICADOR_HUMIDADE_MINIMA_ORIGEM), hMin);
    ambDefinirHumidade(ambCampo<Dado<uint8_t, true>>(a, INDICADOR_HUMIDADE_MAXIMA), hMax);
    ambDefinirOrigem(ambCampo<Dado<OrigemDoValor, false>>(a, INDICADOR_HUMIDADE_MAXIMA_ORIGEM), hMax);

    Dado<int16_t, false>*  mediaT     = ambCampo<Dado<int16_t, false>>(a, INDICADOR_TEMPERATURA_MEDIA);
    Dado<uint8_t, false>*  mediaH     = ambCampo<Dado<uint8_t, false>>(a, INDICADOR_HUMIDADE_MEDIA);
    Dado<uint16_t, false>* conhecido  = ambCampo<Dado<uint16_t, false>>(a, INDICADOR_TEMPO_CONHECIDO_DO_AMBIENTE);
    if (mediaT != nullptr) {
      if (quartos > 0) mediaT->definir((int16_t)ambDividir(somaT, quartos));
      else             mediaT->semValor();
    }
    if (mediaH != nullptr) {
      if (quartos > 0) mediaH->definir((uint8_t)ambDividir(somaH, quartos));
      else             mediaH->semValor();
    }
    if (conhecido != nullptr) {
      const int64_t janela = fimDaJanela - inicioUtc;
      if (inicioUtc > 0 && janela > 0) {
        int64_t decimas = ambDividir(quartos * AMB_QUARTO_S * 1000LL, janela);
        if (decimas > 1000) decimas = 1000;
        conhecido->definir((uint16_t)decimas);
      } else {
        conhecido->semValor();
      }
    }
  }
}

// ---------------------------------------------------------------------------
//  O quarto de hora
// ---------------------------------------------------------------------------

//  Fecha o quarto aberto: o registo para o ficheiro, as contas para o dia, e
//  o último quarto no estado. Sem leituras, não há registo.
static void ambFecharQuarto() {
  RegistoDoAmbiente r;
  if (ambRegistoDoQuarto(ambQuarto, r)) {
    ambEntregar(r);
    const ExtremoDoAmbiente extremos[4] = {ambQuarto.temperaturaMinima, ambQuarto.temperaturaMaxima,
                                           ambQuarto.humidadeMinima, ambQuarto.humidadeMaxima};
    ambSomarAoDia(r, extremos, false, nullptr);

    EstadoAmbiente& d = ambTrabalho;
    d.ultimoQuartoFechadoInicioEmUtc.definir(r.utc);
    d.ultimoQuartoFechadoFimEmUtc.definir(r.utc + AMB_QUARTO_S - 1);
    d.ultimoQuartoTemperaturaMedia.definir(r.temperaturaMedia);
    d.ultimoQuartoHumidadeMedia.definir(r.humidadeMedia);
    if (r.temTemperaturaMinima) d.ultimoQuartoTemperaturaMinima.definir(r.temperaturaMinima);
    else                        d.ultimoQuartoTemperaturaMinima.semValor();
    if (r.temTemperaturaMaxima) d.ultimoQuartoTemperaturaMaxima.definir(r.temperaturaMaxima);
    else                        d.ultimoQuartoTemperaturaMaxima.semValor();
    if (r.temHumidadeMinima) d.ultimoQuartoHumidadeMinima.definir(r.humidadeMinima);
    else                     d.ultimoQuartoHumidadeMinima.semValor();
    if (r.temHumidadeMaxima) d.ultimoQuartoHumidadeMaxima.definir(r.humidadeMaxima);
    else                     d.ultimoQuartoHumidadeMaxima.semValor();
  }
  ambQuarto = QuartoDoAmbiente();
}

static void ambAbrirQuarto(int64_t inicioUtc) {
  ambQuarto           = QuartoDoAmbiente();
  ambQuarto.inicioUtc = inicioUtc;
  ambParcialEntregue  = false;
}

//  Uma leitura corrigida no quarto do instante dela. A primeira de um quarto
//  novo fecha o anterior.
static void ambSomarLeitura(int64_t utc, int64_t instanteEmMs, int16_t temperatura, int16_t humidadeEmDecimas,
                            uint8_t humidade) {
  const int64_t quarto = utc - utc % AMB_QUARTO_S;
  if (ambQuarto.inicioUtc != quarto) {
    if (ambQuarto.inicioUtc > 0 && quarto < ambQuarto.inicioUtc) return;   // o relógio recuou: espera-se
    if (ambQuarto.inicioUtc > 0) ambFecharQuarto();
    ambAbrirQuarto(quarto);
  }
  ambQuarto.leituras++;
  ambQuarto.somaDaTemperatura += temperatura;
  ambQuarto.somaDaHumidade    += humidadeEmDecimas;

  ExtremoDoAmbiente t = ambExtremo(true, temperatura, utc, VALOR_MEDIDO);
  ExtremoDoAmbiente h = ambExtremo(true, (int16_t)humidade, utc, VALOR_MEDIDO);
  t.instanteEmMs = instanteEmMs;
  h.instanteEmMs = instanteEmMs;
  ambJuntarMinimo(ambQuarto.temperaturaMinima, t);
  ambJuntarMaximo(ambQuarto.temperaturaMaxima, t);
  ambJuntarMinimo(ambQuarto.humidadeMinima, h);
  ambJuntarMaximo(ambQuarto.humidadeMaxima, h);
}

//  Pelo relógio: um quarto cujo fim já passou fecha mesmo sem a leitura do
//  seguinte (um sensor que deixou de responder).
static void ambFecharPorTempo(int64_t agoraUtc) {
  if (ambQuarto.inicioUtc > 0 && agoraUtc >= ambQuarto.inicioUtc + AMB_QUARTO_S) ambFecharQuarto();
}

//  O registo parcial que ficou de um reinício anunciado, no quarto em curso:
//  as contas continuam dele, com o peso do tempo que cobria — do início do
//  quarto até perto deste arranque, porque um reinício dura segundos.
static void ambRetomarQuarto(const RegistoDoAmbiente& r, int64_t agoraUtc) {
  ambAbrirQuarto(r.utc);
  if (!r.temTemperaturaMedia || !r.temHumidadeMedia) return;
  int64_t peso = (agoraUtc - r.utc) / AMB_CADENCIA_S;
  if (peso < 1) peso = 1;
  ambQuarto.leituras          = (uint32_t)peso;
  ambQuarto.somaDaTemperatura = (int64_t)r.temperaturaMedia * peso;
  ambQuarto.somaDaHumidade    = (int64_t)r.humidadeMedia * 10LL * peso;
  ExtremoDoAmbiente extremos[4];
  ambExtremosDoRegisto(r, extremos);
  ambQuarto.temperaturaMinima = extremos[0];
  ambQuarto.temperaturaMaxima = extremos[1];
  ambQuarto.humidadeMinima    = extremos[2];
  ambQuarto.humidadeMaxima    = extremos[3];
}

//  Com o reinício anunciado, o quarto a meio vai para a posição dele, uma
//  vez. Se fechar antes do reinício, o registo final escreve por cima.
static void ambEntregarParcial() {
  if (ambParcialEntregue || !vaiReiniciar()) return;
  RegistoDoAmbiente r;
  if (ambRegistoDoQuarto(ambQuarto, r)) ambEntregar(r);
  ambParcialEntregue = true;
}

// ---------------------------------------------------------------------------
//  A reconstrução
// ---------------------------------------------------------------------------
//  Os resumos dos últimos 30 dias legais, do ficheiro do ambiente, e o último
//  registo gravado antes deste arranque.

static void ambReconstruir(int64_t agoraUtc) {
  EstadoAmbiente& d          = ambTrabalho;
  const int64_t   inicioEmMs = agoraEmMs();
  d.reconstrucaoIniciadaEmMs.definir(inicioEmMs);

  const LigacoesDoMotor datas = ambDatas();
  const int32_t         hoje  = motorDataLegal(datas, agoraUtc);
  const int64_t         desde =
      (hoje != 0) ? motorMeiaNoite(datas, motorDataMenosDias(hoje, AMB_DIAS_DOS_RESUMOS - 2), agoraUtc) : 0;
  const int64_t quartoEmCurso = agoraUtc - agoraUtc % AMB_QUARTO_S;

  int64_t           ultimoUtc = 0;
  bool              retomar   = false;
  RegistoDoAmbiente aRetomar  = {};

  const uint16_t cabem = (uint16_t)(ambTamanhoDoBloco / TAMANHO_DO_REGISTO_DE_AMBIENTE);
  if (!armazenamentoGuardaRegistos() || desde <= 0 || ambDias == nullptr || cabem == 0) {
    d.resultadoDaReconstrucao.definir(RECONSTRUCAO_DO_AMBIENTE_SEM_FICHEIROS);
  } else {
    d.reconstrucaoDesdeEmUtc.definir(desde);
    estadoDaTarefa.publicar(d);

    DiaEmCursoDoAmbiente emCurso = {};
    bool                 falhou  = false;
    uint32_t             lidos   = 0;
    int64_t              utc     = desde - desde % AMB_QUARTO_S;
    while (utc < agoraUtc) {
      uint16_t n = 0;
      if (!armazenamentoLerRegistos(FAMILIA_AMBIENTE, utc, cabem, ambBloco, ambTamanhoDoBloco, n)) {
        falhou = true;
        break;
      }
      if (n == 0) break;
      for (uint16_t i = 0; i < n; i++) {
        const int64_t     utcDoRegisto = utc + (int64_t)i * AMB_QUARTO_S;
        RegistoDoAmbiente r;
        if (!ambDescodificarRegisto(ambBloco + (size_t)i * TAMANHO_DO_REGISTO_DE_AMBIENTE, utcDoRegisto, r)) continue;
        ultimoUtc = utcDoRegisto;
        if (utcDoRegisto == quartoEmCurso) {
          aRetomar = r;
          retomar  = true;
          continue;
        }
        ExtremoDoAmbiente extremos[4];
        ambExtremosDoRegisto(r, extremos);
        ambSomarAoDia(r, extremos, true, &emCurso);
      }
      lidos += n;
      utc   += (int64_t)n * AMB_QUARTO_S;
      vTaskDelay(1);
      if (n < cabem) break;
    }
    d.registosLidosNaReconstrucao.definir(lidos);
    if (falhou) {
      d.resultadoDaReconstrucao.definir(RECONSTRUCAO_DO_AMBIENTE_LEITURA_FALHOU);
      registarLog(LOG_AVISO, LOG_RECONSTRUCAO_DO_AMBIENTE_FALHOU, 0);
    } else {
      d.resultadoDaReconstrucao.definir(RECONSTRUCAO_DO_AMBIENTE_CONCLUIDA);
    }
    registarLog(LOG_NOTA, LOG_RECONSTRUCAO_DO_AMBIENTE_CONCLUIDA, (int32_t)lidos);
  }

  //  O quarto a meio antes do reinício: as contas continuam daí. Sem ele, o
  //  quarto em curso começa vazio.
  if (retomar) ambRetomarQuarto(aRetomar, agoraUtc);
  else         ambAbrirQuarto(quartoEmCurso);

  if (ultimoUtc > 0) d.ultimoRegistoAntesDoArranqueEmUtc.definir(ultimoUtc);
  ambPublicarIndicadores(agoraUtc);
  d.reconstrucaoConcluidaEmMs.definir(agoraEmMs());
  d.duracaoDaReconstrucaoMs.definir(agoraEmMs() - inicioEmMs);
}

// ---------------------------------------------------------------------------
//  O I2C e o sensor
// ---------------------------------------------------------------------------

static void ambDesfazerBarramento() {
  if (ambSensor != nullptr) i2c_master_bus_rm_device(ambSensor);
  if (ambBarramento != nullptr) i2c_del_master_bus(ambBarramento);
  ambSensor     = nullptr;
  ambBarramento = nullptr;
}

//  O barramento e o sensor nele. Os pull-ups são os do shield.
static esp_err_t ambCriarBarramento() {
  i2c_master_bus_config_t barramento = {};
  barramento.i2c_port                = I2C_NUM_0;
  barramento.sda_io_num              = (gpio_num_t)PINO_DO_AMBIENTE_SDA;
  barramento.scl_io_num              = (gpio_num_t)PINO_DO_AMBIENTE_SCL;
  barramento.clk_source              = I2C_CLK_SRC_DEFAULT;
  barramento.glitch_ignore_cnt       = 7;
  barramento.flags.enable_internal_pullup = false;
  esp_err_t erro = i2c_new_master_bus(&barramento, &ambBarramento);
  if (erro != ESP_OK) {
    ambBarramento = nullptr;
    return erro;
  }
  i2c_device_config_t sensor = {};
  sensor.dev_addr_length     = I2C_ADDR_BIT_LEN_7;
  sensor.device_address      = ENDERECO_DO_SENSOR_DO_AMBIENTE;
  sensor.scl_speed_hz        = FREQUENCIA_DO_I2C_DO_AMBIENTE;
  erro                       = i2c_master_bus_add_device(ambBarramento, &sensor, &ambSensor);
  if (erro != ESP_OK) {
    ambSensor = nullptr;
    ambDesfazerBarramento();
  }
  return erro;
}

static esp_err_t ambComando(uint16_t comando) {
  if (ambSensor == nullptr) return ESP_ERR_INVALID_STATE;
  const uint8_t bytes[2] = {(uint8_t)(comando >> 8), (uint8_t)comando};
  return i2c_master_transmit(ambSensor, bytes, sizeof(bytes), AMB_PRAZO_DO_I2C_MS);
}

//  Palavras de 16 bits, cada uma com o CRC dela.
static esp_err_t ambReceberPalavras(uint16_t* palavras, uint8_t quantas) {
  if (ambSensor == nullptr) return ESP_ERR_INVALID_STATE;
  uint8_t         bytes[6];
  const size_t    tamanho = (size_t)quantas * 3;
  const esp_err_t erro    = i2c_master_receive(ambSensor, bytes, tamanho, AMB_PRAZO_DO_I2C_MS);
  if (erro != ESP_OK) return erro;
  for (uint8_t i = 0; i < quantas; i++) {
    if (ambCrc(bytes + 3 * i, 2) != bytes[3 * i + 2]) return ESP_ERR_INVALID_CRC;
    palavras[i] = ambLer16(bytes + 3 * i);
  }
  return ESP_OK;
}

//  O sensor no estado conhecido: reiniciado, com o estado limpo e o
//  aquecedor desligado. Os erros veem-se na leitura seguinte.
static void ambPrepararSensor() {
  ambComando(SHT_REINICIAR);
  vTaskDelay(pdMS_TO_TICKS(AMB_ESPERA_DO_REINICIO_MS));
  ambComando(SHT_LIMPAR_ESTADO);
  ambComando(SHT_DESLIGAR_AQUECEDOR);
}

static esp_err_t ambMedir(float& graus, float& humidade) {
  esp_err_t erro = ambComando(SHT_MEDIR_SEM_STRETCHING);
  if (erro != ESP_OK) return erro;
  vTaskDelay(pdMS_TO_TICKS(AMB_ESPERA_DA_MEDICAO_MS));
  uint16_t palavras[2] = {};
  erro                 = ambReceberPalavras(palavras, 2);
  if (erro != ESP_OK) return erro;
  graus    = -45.0f + 175.0f * (float)palavras[0] / 65535.0f;
  humidade = 100.0f * (float)palavras[1] / 65535.0f;
  return ESP_OK;
}

static esp_err_t ambLerEstadoDoSensor(uint16_t& estado) {
  const esp_err_t erro = ambComando(SHT_LER_ESTADO);
  if (erro != ESP_OK) return erro;
  vTaskDelay(1);
  return ambReceberPalavras(&estado, 1);
}

//  Um degrau da recuperação, pelo número das falhas seguidas. A escada só
//  tem os degraus que existem: sem o NRST, 1, 2, 4, e volta ao 1.
static void ambRecuperar() {
  if (ambFalhasSeguidas < AMB_FALHAS_ANTES_DA_RECUPERACAO) return;
  static const uint8_t COM_NRST[] = {1, 2, 3, 4};
  static const uint8_t SEM_NRST[] = {1, 2, 4};
  const bool           comNrst    = PINO_DO_AMBIENTE_NRST >= 0;
  const uint8_t*       escada     = comNrst ? COM_NRST : SEM_NRST;
  const uint32_t       degraus    = comNrst ? sizeof(COM_NRST) : sizeof(SEM_NRST);
  const uint32_t       volta      = ambFalhasSeguidas - AMB_FALHAS_ANTES_DA_RECUPERACAO;
  const uint8_t        degrau     = escada[volta % degraus];

  EstadoAmbiente& d = ambTrabalho;
  switch (degrau) {
    case 1:
      if (ambBarramento != nullptr) i2c_master_bus_reset(ambBarramento);
      d.recuperacoesDoBarramento.definir(d.recuperacoesDoBarramento.valor + 1);
      break;
    case 2:
      ambComando(SHT_REINICIAR);
      vTaskDelay(pdMS_TO_TICKS(AMB_ESPERA_DO_REINICIO_MS));
      ambComando(SHT_LIMPAR_ESTADO);
      d.reiniciosDoSensorPorSoftware.definir(d.reiniciosDoSensorPorSoftware.valor + 1);
      break;
    case 3:
      //  O NRST tem pull-up no shield: puxa-se a zero e solta-se.
      pinMode(PINO_DO_AMBIENTE_NRST, OUTPUT);
      digitalWrite(PINO_DO_AMBIENTE_NRST, LOW);
      delayMicroseconds(10);
      pinMode(PINO_DO_AMBIENTE_NRST, INPUT);
      vTaskDelay(pdMS_TO_TICKS(AMB_ESPERA_DO_REINICIO_MS));
      ambComando(SHT_LIMPAR_ESTADO);
      d.reiniciosDoSensorPorHardware.definir(d.reiniciosDoSensorPorHardware.valor + 1);
      break;
    default: {
      ambDesfazerBarramento();
      const esp_err_t erro = ambCriarBarramento();
      if (erro != ESP_OK) {
        if (!ambBarramentoFalhouDito) registarLog(LOG_FALHA, LOG_BARRAMENTO_DO_SENSOR_FALHOU, (int32_t)erro);
        ambBarramentoFalhouDito = true;
      } else {
        ambBarramentoFalhouDito = false;
        ambPrepararSensor();
      }
      d.recriacoesDoDriver.definir(d.recriacoesDoDriver.valor + 1);
      break;
    }
  }
  //  Só na primeira volta de cada episódio; as seguintes contam-se.
  if (volta < degraus) registarLog(LOG_NOTA, LOG_RECUPERACAO_DO_SENSOR, (int32_t)degrau);
}

static void ambMudarSituacaoDoSensor(SituacaoDoSensor nova) {
  EstadoAmbiente& d = ambTrabalho;
  if (d.situacaoDoSensor.valorJaExisteFuncao() && d.situacaoDoSensor.valor == nova) return;
  d.situacaoDoSensor.definir(nova);
  d.situacaoDoSensorMudouEmMs.definir(agoraEmMs());
}

//  O registo de estado, de minuto a minuto: o aquecedor e um reinício que o
//  sensor viu e não fomos nós.
static void ambVigiarEstado() {
  if (++ambLeiturasAteAoEstado < AMB_LEITURAS_ENTRE_ESTADOS) return;
  ambLeiturasAteAoEstado = 0;
  uint16_t estado = 0;
  if (ambLerEstadoDoSensor(estado) != ESP_OK) return;

  EstadoAmbiente& d     = ambTrabalho;
  const int64_t   agora = agoraEmMs();
  d.registoDeEstadoDoSensor.definir(estado);

  const bool estavaLigado = d.aquecedorLigado.valorJaExisteFuncao() && d.aquecedorLigado.valor;
  const bool ligado       = (estado & SHT_BIT_DO_AQUECEDOR) != 0;
  if (estavaLigado && ambEstadoLidoEmMs > 0) {
    d.tempoDoAquecedorLigadoMs.definir(d.tempoDoAquecedorLigadoMs.valor + (agora - ambEstadoLidoEmMs));
  }
  if (!d.aquecedorLigado.valorJaExisteFuncao() || ligado != estavaLigado) {
    if (d.aquecedorLigado.valorJaExisteFuncao()) d.aquecedorMudouEmMs.definir(agora);
    d.aquecedorLigado.definir(ligado);
  }
  if (ligado) {
    registarLog(LOG_AVISO, LOG_AQUECEDOR_DO_SENSOR_LIGADO, 0);
    ambComando(SHT_DESLIGAR_AQUECEDOR);
  }
  if ((estado & SHT_BIT_DO_REINICIO) != 0) {
    registarLog(LOG_AVISO, LOG_SENSOR_REINICIOU_SOZINHO, 0);
    ambComando(SHT_LIMPAR_ESTADO);
    ambComando(SHT_DESLIGAR_AQUECEDOR);
  }
  ambEstadoLidoEmMs = agora;
}

static void ambSemValorAtual() {
  EstadoAmbiente& d = ambTrabalho;
  d.temperaturaLida.semValor();
  d.humidadeLida.semValor();
  d.temperaturaCorrigida.semValor();
  d.fatorDoOrvalho.semValor();
  d.humidadeCorrigida.semValor();
  d.pontoDeOrvalho.semValor();
}

//  Uma leitura: medir, corrigir, publicar o atual e, em regime, juntá-la ao
//  quarto. Uma falha conta, e sobe um degrau da recuperação.
static void ambLer(bool emRegime) {
  EstadoAmbiente& d     = ambTrabalho;
  float           graus = 0.0f, humidade = 0.0f;
  const esp_err_t erro  = ambMedir(graus, humidade);
  const int64_t   agora = agoraEmMs();

  if (erro != ESP_OK) {
    //  O erro que abriu o episódio: os seguintes já são efeito da
    //  recuperação (um barramento desfeito dá ESP_ERR_INVALID_STATE).
    if (ambFalhasSeguidas == 0) ambErroDoEpisodio = erro;
    if (ambFalhasSeguidas < UINT32_MAX) ambFalhasSeguidas++;
    d.leiturasFalhadas.definir(d.leiturasFalhadas.valor + 1);
    ambRecuperar();
  } else {
    if (d.situacaoDoSensor.valor == SENSOR_SEM_RESPOSTA) {
      registarLog(LOG_NOTA, LOG_SENSOR_VOLTOU, (int32_t)ambFalhasSeguidas);
    }
    ambFalhasSeguidas = 0;
    ambMudarSituacaoDoSensor(SENSOR_A_FUNCIONAR);

    //  A correção, pelos passos.
    const float tc    = (float)d.decliveDaTemperatura.valor / 1000.0f * graus + (float)d.desvioDaTemperatura.valor / 10.0f;
    const float fator = d.correcaoDaHumidadePeloOrvalho.valor ? ambPressaoDeSaturacao(graus) / ambPressaoDeSaturacao(tc)
                                                              : 1.0f;
    float hc = (float)d.decliveDaHumidade.valor / 1000.0f * (humidade * fator) + (float)d.desvioDaHumidade.valor / 10.0f;
    if (!(hc > 0.0f)) hc = 0.0f;
    if (hc > 100.0f) hc = 100.0f;

    const int16_t temperatura = ambParaInt16(tc * 10.0f);
    d.temperaturaLida.definir(ambParaInt16(graus * 10.0f));
    d.humidadeLida.definir(ambPercentagem(humidade));
    d.temperaturaCorrigida.definir(temperatura);
    d.fatorDoOrvalho.definir((uint16_t)lroundf(fator * 1000.0f));
    d.humidadeCorrigida.definir(ambPercentagem(hc));
    if (hc > 0.0f) {
      const float gama = logf(hc / 100.0f) + MAGNUS_B * tc / (MAGNUS_C + tc);
      d.pontoDeOrvalho.definir(ambParaInt16(MAGNUS_C * gama / (MAGNUS_B - gama) * 10.0f));
    } else {
      d.pontoDeOrvalho.semValor();
    }
    d.ultimaLeituraAceiteEmMs.definir(agora);

    int64_t utc = 0;
    if (emRegime && relogioUtcDe(agora, utc)) {
      ambSomarLeitura(utc, agora, temperatura, ambParaInt16(hc * 10.0f), ambPercentagem(hc));
    }
    ambVigiarEstado();
  }

  //  A validade: sem uma leitura aceite há 60 s (ou desde o arranque), sem
  //  valor e sem resposta, dito uma vez.
  const int64_t ultima = d.ultimaLeituraAceiteEmMs.valorJaExisteFuncao() ? d.ultimaLeituraAceiteEmMs.valor
                                                                           : ambArranqueEmMs;
  if (agora - ultima >= AMB_VALIDADE_MS) {
    ambSemValorAtual();
    if (d.situacaoDoSensor.valor != SENSOR_SEM_RESPOSTA) {
      registarLog(LOG_AVISO, LOG_SENSOR_SEM_RESPOSTA, (int32_t)ambErroDoEpisodio);
      ambMudarSituacaoDoSensor(SENSOR_SEM_RESPOSTA);
    }
  }
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

//  A espera até à próxima leitura: o próximo segundo múltiplo de 15 do UTC,
//  ou do relógio interno sem hora, com uma folga para cair dentro dele.
static int64_t ambEsperaAteAProxima() {
  const int64_t agora = agoraEmMs();
  int64_t       utc   = 0;
  if (relogioAgora(utc)) {
    const int64_t proximo  = utc - utc % AMB_CADENCIA_S + AMB_CADENCIA_S;
    int64_t       instante = 0;
    if (relogioInstanteDe(proximo, instante)) {
      const int64_t espera = instante + AMB_FOLGA_DO_ALINHAMENTO_MS - agora;
      if (espera > 0 && espera <= AMB_CADENCIA_MS + AMB_FOLGA_DO_ALINHAMENTO_MS) return espera;
    }
  }
  return AMB_CADENCIA_MS - agora % AMB_CADENCIA_MS + AMB_FOLGA_DO_ALINHAMENTO_MS;
}

static void ambPublicar(SituacaoDoAmbiente situacao, int64_t cadenciaMs);

//  A espera entre leituras, aos bocados: um reinício anunciado não pode
//  esperar pela leitura seguinte, porque o sistema só dá 15 s a quem salva.
static void ambDormir(int64_t esperaMs) {
  const int64_t ate = agoraEmMs() + esperaMs;
  for (;;) {
    const int64_t falta = ate - agoraEmMs();
    if (falta <= 0) return;
    vTaskDelay(pdMS_TO_TICKS(falta < AMB_VIGIA_DO_REINICIO_MS ? falta : AMB_VIGIA_DO_REINICIO_MS));
    if (ambEmRegime && !ambParcialEntregue && vaiReiniciar()) {
      ambEntregarParcial();
      ambPublicar(AMBIENTE_EM_REGIME, esperaMs);
    }
  }
}

static void ambPublicar(SituacaoDoAmbiente situacao, int64_t cadenciaMs) {
  EstadoAmbiente& d = ambTrabalho;
  d.situacao.definir(situacao);
  d.registosEntregues.definir(ambRegistosEntregues);
  d.registosRecusados.definir(ambRegistosRecusados);
  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DO_AMBIENTE);
  d.cadenciaMs.definir(cadenciaMs);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());
  estadoDaTarefa.publicar(d);
}

//  Do que se está à espera, pela ordem. Sem espera, a de reconstruir.
static SituacaoDoAmbiente ambAEsperaDe(int64_t& agoraUtc) {
  if (!armazenamentoMontagemDecidida()) return AMBIENTE_A_ESPERA_DA_FLASH;
  if (!relogioAgora(agoraUtc)) return AMBIENTE_A_ESPERA_DA_HORA;
  return AMBIENTE_A_RECONSTRUIR;
}

static void ambienteTarefa(void* /*parametro*/) {
  //  Os parâmetros gravados, antes de qualquer conta.
  configuracaoCarregar(REGISTO_DA_TAREFA, &ambTrabalho);
  ambArranqueEmMs = agoraEmMs();

  const esp_err_t erro = ambCriarBarramento();
  if (erro != ESP_OK) {
    registarLog(LOG_FALHA, LOG_BARRAMENTO_DO_SENSOR_FALHOU, (int32_t)erro);
    ambBarramentoFalhouDito = true;
  } else {
    ambPrepararSensor();
  }
  ambMudarSituacaoDoSensor(SENSOR_A_INICIAR);

  SituacaoDoAmbiente situacao = AMBIENTE_A_ESPERA_DA_FLASH;
  for (;;) {
    if (situacao != AMBIENTE_EM_REGIME) {
      int64_t agoraUtc = 0;
      situacao         = ambAEsperaDe(agoraUtc);
      if (situacao == AMBIENTE_A_RECONSTRUIR) {
        ambPublicar(situacao, AMB_CADENCIA_MS);
        ambReconstruir(agoraUtc);
        situacao    = AMBIENTE_EM_REGIME;
        ambEmRegime = true;
      }
    }

    ambLer(situacao == AMBIENTE_EM_REGIME);

    int64_t agoraUtc = 0;
    if (situacao == AMBIENTE_EM_REGIME && relogioAgora(agoraUtc)) {
      ambFecharPorTempo(agoraUtc);
      if (ambQuarto.inicioUtc <= 0) ambAbrirQuarto(agoraUtc - agoraUtc % AMB_QUARTO_S);
      ambEntregarParcial();
      ambTrabalho.quartoAbertoInicioEmUtc.definir(ambQuarto.inicioUtc);
      ambTrabalho.quartoAbertoFimEmUtc.definir(ambQuarto.inicioUtc + AMB_QUARTO_S - 1);
      ambPublicarIndicadores(agoraUtc);
    }

    const int64_t espera = ambEsperaAteAProxima();
    ambPublicar(situacao, espera);
    ambDormir(espera);
  }
}

// ---------------------------------------------------------------------------
//  O contrato
// ---------------------------------------------------------------------------

void ambienteLer(EstadoAmbiente& destino) { estadoDaTarefa.ler(destino); }

bool ambienteJaSalvou() { return !ambEmRegime || ambParcialEntregue; }

void ambienteConsultar(void (*funcao)(const EstadoAmbiente& estado, void* contexto), void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoAmbiente& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor, sem estados nem trancas.

static void ambTraduzirErro(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s (0x%lX)", esp_err_to_name((esp_err_t)valor), (unsigned long)valor);
}

static void ambTraduzirFalhadas(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld leituras falhadas seguidas", (long)valor);
}

static void ambTraduzirDegrau(int32_t valor, char* destino, size_t tamanho) {
  static const char* const DEGRAUS[AMB_DEGRAUS] = {"soltar o barramento", "reinício por software",
                                                   "reinício pelo NRST", "driver do I2C criado de novo"};
  if (valor >= 1 && valor <= AMB_DEGRAUS) snprintf(destino, tamanho, "%ld, %s", (long)valor, DEGRAUS[valor - 1]);
  else                                    snprintf(destino, tamanho, "degrau %ld", (long)valor);
}

static void ambTraduzirConcluida(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld registos lidos", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void ambienteIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&ambTrabalho);
  ambLigarCampos();

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DO_AMBIENTE);
  }

  //  Os resumos dos dias e o bloco da reconstrução vivem na PSRAM; sem ela,
  //  na interna. Sem nenhuma, não há indicadores nem reconstrução.
  const size_t bytesDosDias = sizeof(DiaDoAmbiente) * AMB_DIAS_DOS_RESUMOS;
  ambDias = static_cast<DiaDoAmbiente*>(heap_caps_calloc(1, bytesDosDias, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (ambDias == nullptr) ambDias = static_cast<DiaDoAmbiente*>(heap_caps_calloc(1, bytesDosDias, MALLOC_CAP_8BIT));

  ambTamanhoDoBloco = (size_t)AMB_REGISTOS_POR_BLOCO * TAMANHO_DO_REGISTO_DE_AMBIENTE;
  ambBloco = static_cast<uint8_t*>(heap_caps_malloc(ambTamanhoDoBloco, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (ambBloco == nullptr) ambBloco = static_cast<uint8_t*>(heap_caps_malloc(ambTamanhoDoBloco, MALLOC_CAP_8BIT));
  if (ambBloco == nullptr) ambTamanhoDoBloco = 0;

  LOGS_REGISTAR_TRADUTOR(LOG_SENSOR_SEM_RESPOSTA,                ambTraduzirErro);
  LOGS_REGISTAR_TRADUTOR(LOG_BARRAMENTO_DO_SENSOR_FALHOU,        ambTraduzirErro);
  LOGS_REGISTAR_TRADUTOR(LOG_SENSOR_VOLTOU,                      ambTraduzirFalhadas);
  LOGS_REGISTAR_TRADUTOR(LOG_RECUPERACAO_DO_SENSOR,              ambTraduzirDegrau);
  LOGS_REGISTAR_TRADUTOR(LOG_RECONSTRUCAO_DO_AMBIENTE_CONCLUIDA, ambTraduzirConcluida);

  estadoDaTarefa.publicar(ambTrabalho);

  if (xTaskCreatePinnedToCore(ambienteTarefa, "ambiente", PILHA_DO_AMBIENTE, nullptr, PRIORIDADE_DO_AMBIENTE,
                              &ambienteHandle, NUCLEO_DO_AMBIENTE) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DO_AMBIENTE);
  }
}
