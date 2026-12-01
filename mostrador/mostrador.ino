// ============================================================================
//  mostrador.ino — Arranque
//  Contador Inteligente · Mostrador ESP32-S3-WROOM-1-N16R8
//
//  Tem duas coisas e mais nenhuma: a tabela de iniciação das tarefas e o
//  setup que a percorre. O loop() apaga a própria tarefa por desenho — não há
//  rotina central. As tarefas nascem todas aqui e cada uma dorme até a sua
//  condição se verificar.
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
#include "sistema.h"
#include "rede.h"
#include "base.h"
#include "sondagem_mundo.h"
#include "codec_mundo.h"
#include "relogio.h"
#include "erse.h"
#include "agregacao_energia.h"
#include "agregacao_eletrica.h"
#include "consola.h"
#include "ligacao_local.h"
#include "ota.h"
#include "ligacao_remota.h"
#include "ecra.h"
#include "ambiente.h"
#include "dinheiro.h"
#include "registo.h"
#include <esp_heap_caps.h>

extern TaskHandle_t loopTaskHandle;   // do core: a tarefa que corre o setup e o loop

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
    {"sistema",        sistemaIniciar},
    {"rede",           redeIniciar},
    {"base",           baseIniciar},
    {"sondagem_mundo", sondagemMundoIniciar},
    {"codec_mundo",    codecMundoIniciar},
    {"relogio",        relogioIniciar},
    {"erse",           erseIniciar},
    {"agregacao_energia", agregacaoEnergiaIniciar},
    {"agregacao_eletrica", agregacaoEletricaIniciar},
    {"consola",        consolaIniciar},
    {"ota",            otaIniciar},
    {"ligacao_remota", ligacaoRemotaIniciar},
    {"ecra",           ecraIniciar},
    {"ambiente",       ambienteIniciar},
    {"dinheiro",       dinheiroIniciar},
    {"ligacao_local",  ligacaoLocalIniciar}};   // a última: as rotas das outras já estão registadas

static const uint8_t NUMERO_DE_TAREFAS = sizeof(TAREFAS) / sizeof(TAREFAS[0]);

// ---------------------------------------------------------------------------
//  Tradutores dos logs do arranque
// ---------------------------------------------------------------------------
//  São puros: só o valor e as tabelas em flash.

//  A razão do reset, nos números do ESP-IDF (esp_reset_reason_t). Os rótulos
//  são os da lista do sistema, pedidos ao registo pela linha que a usa.
static void arranqueTraduzirRazao(int32_t valor, char* destino, size_t tamanho) {
  const RegistoDeTarefa* sistema = registoPorNumero(NUMERO_DA_RAZAO_DO_RESET);
  const LinhaDado*       linha   = (sistema != nullptr)
                                       ? registoLinhaPorNumero(*sistema, NUMERO_DA_RAZAO_DO_RESET)
                                       : nullptr;
  const Opcao* opcao = (linha != nullptr) ? opcaoDoValor(linha->opcoes, valor) : nullptr;
  if (opcao != nullptr) snprintf(destino, tamanho, "%s (%ld)", opcao->rotulo, (long)valor);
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
  //  Antes de qualquer reserva: o que passar de LIMIAR_DA_PSRAM vai à PSRAM
  //  primeiro. Os buffers do Wi-Fi e do TCP cabem na regra do core, e
  //  esgotavam a RAM interna sob carga (documentação geral, 65).
  heap_caps_malloc_extmem_enable(LIMIAR_DA_PSRAM);

  Serial.begin(115200);

  for (uint8_t i = 0; i < NUMERO_DE_TAREFAS; i++) TAREFAS[i].iniciar();
  LOGS_REGISTAR_TRADUTOR(LOG_ARRANQUE,             arranqueTraduzirRazao);
  LOGS_REGISTAR_TRADUTOR(LOG_TAREFA_NAO_CRIADA,    arranqueTraduzirTarefa);
  LOGS_REGISTAR_TRADUTOR(LOG_TAREFA_NAO_REGISTADA, arranqueTraduzirTarefa);

  registarLog(LOG_NOTA, LOG_ARRANQUE, (int32_t)esp_reset_reason());
}

void loop() {
  //  Cada tarefa tem execução própria e dorme na sua condição. Esta já acabou o
  //  trabalho no setup: apaga-se, e devolve os 8 KB da pilha à RAM interna. O
  //  core só usa o loopTaskHandle se não for nulo.
  loopTaskHandle = nullptr;
  vTaskDelete(nullptr);
}
