// ============================================================================
//  mostrador.ino — Arranque
//  Contador Inteligente · Mostrador ESP32-S3-WROOM-1-N16R8
//
//  Tem duas coisas e mais nenhuma: a tabela de iniciação das tarefas e o
//  setup que a percorre. O loop() fica vazio por desenho — não há rotina
//  central. As tarefas nascem todas aqui e cada uma dorme até a sua condição
//  se verificar.
//
//  Cada Iniciar() faz, por esta ordem: inicia o estado e as caixas da tarefa,
//  regista a tabela e os tradutores dos logs, e só depois cria a tarefa. A
//  iniciação é síncrona e corre toda aqui, antes de qualquer tarefa começar a
//  trabalhar — e por isso o registo das tabelas está completo antes de alguém
//  o consultar.
//
//  UMA TAREFA NOVA entra em quatro sítios: os ficheiros dela (<tarefa>.h,
//  <tarefa>.cpp, <tarefa>_dados.h), esta tabela, o dados.h, e o vocabulario.h,
//  com o bloco, a pilha, a prioridade e o núcleo.
// ============================================================================

#include "comum.h"
#include "logs.h"
#include "configuracao.h"
#include "armazenamento.h"
#include "reiniciar.h"
#include "rede.h"
#include "base.h"
#include "sondagem_mundo.h"
#include "codec_mundo.h"
#include "relogio.h"
#include "erse.h"
#include "consola.h"
#include "registo.h"

struct DescritorDeTarefa {
  const char* nome;
  void (*iniciar)();
};

//  A ordem é a da iniciação:
//    - os logs primeiro, para as primeiras mensagens terem para onde ir;
//    - a configuracao antes do armazenamento: é ela que colhe a marca da
//      reposição, e o armazenamento precisa dela para saber se formata;
//    - o resto é indiferente.
static const DescritorDeTarefa TAREFAS[] = {
    {"logs",           logsIniciar},            // primeira, sempre
    {"configuracao",   configuracaoIniciar},
    {"armazenamento",  armazenamentoIniciar},
    {"reiniciar",      reiniciarIniciar},
    {"rede",           redeIniciar},
    {"base",           baseIniciar},
    {"sondagem_mundo", sondagemMundoIniciar},
    {"codec_mundo",    codecMundoIniciar},
    {"relogio",        relogioIniciar},
    {"erse",           erseIniciar},
    {"consola",        consolaIniciar}};

static const uint8_t NUMERO_DE_TAREFAS = sizeof(TAREFAS) / sizeof(TAREFAS[0]);

// ---------------------------------------------------------------------------
//  Tradutores dos logs do arranque
// ---------------------------------------------------------------------------
//  São puros: só o valor e as tabelas em flash.

//  A razão do reset, nos números do ESP-IDF (esp_reset_reason_t).
static void arranqueTraduzirRazao(int32_t valor, char* destino, size_t tamanho) {
  const char* razao = nullptr;
  switch ((esp_reset_reason_t)valor) {
    case ESP_RST_POWERON:   razao = "ligado à corrente"; break;
    case ESP_RST_EXT:       razao = "pino de reset"; break;
    case ESP_RST_SW:        razao = "reinício por software"; break;
    case ESP_RST_PANIC:     razao = "exceção ou pânico"; break;
    case ESP_RST_INT_WDT:   razao = "watchdog das interrupções"; break;
    case ESP_RST_TASK_WDT:  razao = "watchdog das tarefas"; break;
    case ESP_RST_WDT:       razao = "outro watchdog"; break;
    case ESP_RST_DEEPSLEEP: razao = "saída do sono profundo"; break;
    case ESP_RST_BROWNOUT:  razao = "tensão baixa (brownout)"; break;
    case ESP_RST_SDIO:      razao = "reset pelo SDIO"; break;
    case ESP_RST_USB:       razao = "reset pelo USB"; break;
    case ESP_RST_JTAG:      razao = "reset pelo JTAG"; break;
    default:                break;
  }
  if (razao != nullptr) snprintf(destino, tamanho, "%s (%ld)", razao, (long)valor);
  else                  snprintf(destino, tamanho, "razão desconhecida (%ld)", (long)valor);
}

//  O bloco da tarefa: o nome dela, se estiver no registo das tabelas.
static void arranqueTraduzirTarefa(int32_t valor, char* destino, size_t tamanho) {
  const RegistoDeTarefa* tarefa = (valor >= 0 && valor <= 0xFFFF) ? registoPorNumero((uint16_t)valor)
                                                                   : nullptr;
  if (tarefa != nullptr) snprintf(destino, tamanho, "%s (bloco %ld)", tarefa->nome, (long)valor);
  else                   snprintf(destino, tamanho, "bloco %ld", (long)valor);
}

void setup() {
  Serial.begin(115200);

  for (uint8_t i = 0; i < NUMERO_DE_TAREFAS; i++) TAREFAS[i].iniciar();
  logsRegistarTradutor(LOG_ARRANQUE,             arranqueTraduzirRazao);
  logsRegistarTradutor(LOG_TAREFA_NAO_CRIADA,    arranqueTraduzirTarefa);
  logsRegistarTradutor(LOG_TAREFA_NAO_REGISTADA, arranqueTraduzirTarefa);

  registarLog(LOG_NOTA, LOG_ARRANQUE, (int32_t)esp_reset_reason());
}

void loop() {
  //  Vazio por desenho. Cada tarefa tem execução própria e dorme na sua
  //  condição. Manter assim.
  vTaskDelay(portMAX_DELAY);
}
