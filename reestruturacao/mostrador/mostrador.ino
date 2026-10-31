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

void setup() {
  Serial.begin(115200);

  for (uint8_t i = 0; i < NUMERO_DE_TAREFAS; i++) TAREFAS[i].iniciar();

  registarLog(LOG_NOTA, LOG_ARRANQUE, (int32_t)esp_reset_reason());
}

void loop() {
  //  Vazio por desenho. Cada tarefa tem execução própria e dorme na sua
  //  condição. Manter assim.
  vTaskDelay(portMAX_DELAY);
}
