// ============================================================================
//  reiniciar.cpp — O reinício, na forma mínima que cumpre o contrato
//
//  Hoje regista o pedido e reinicia passado o prazo de cortesia. Quando a
//  tarefa reiniciar entrar no projeto — a marca na memória RTC, a vida do
//  arranque anterior, a saúde do produto — é este ficheiro que é substituído.
//  O reiniciar.h fica.
// ============================================================================

#include "reiniciar.h"
#include "logs.h"

//  O tempo para a resposta de quem pediu sair pela porta de onde veio.
static const int64_t REINICIAR_PRAZO_DE_CORTESIA_MS = 1500;

//  A posição na tabela É o número do motivo.
static const char* const REINICIAR_NOMES_DOS_MOTIVOS[] = {
    "configuração",   // REINICIO_POR_CONFIGURACAO
    "ota",            // REINICIO_POR_OTA
    "consola",        // REINICIO_POR_CONSOLA
    "rota",           // REINICIO_POR_ROTA
    "mundo",          // REINICIO_POR_MUNDO
    "hora"};          // REINICIO_POR_HORA

static const uint8_t REINICIAR_NUMERO_DE_MOTIVOS =
    sizeof(REINICIAR_NOMES_DOS_MOTIVOS) / sizeof(REINICIAR_NOMES_DOS_MOTIVOS[0]);

static_assert(REINICIAR_NUMERO_DE_MOTIVOS == REINICIO_POR_HORA + 1,
              "a tabela dos nomes dos motivos de reinício não bate com o enum MotivoDoReinicio");

static esp_timer_handle_t reiniciarTemporizador = nullptr;

const char* reiniciarNomeDoMotivo(uint8_t motivo) {
  return (motivo < REINICIAR_NUMERO_DE_MOTIVOS) ? REINICIAR_NOMES_DOS_MOTIVOS[motivo] : "?";
}

static void reiniciarAgora(void* /*contexto*/) { esp_restart(); }

static void reiniciarTraduzirMotivo(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s", reiniciarNomeDoMotivo((uint8_t)valor));
}

void reiniciarIniciar() {
  logsRegistarTradutor(LOG_REINICIO_PEDIDO, reiniciarTraduzirMotivo);

  esp_timer_create_args_t argumentos = {};
  argumentos.callback = reiniciarAgora;
  argumentos.name     = "reiniciar";
  esp_timer_create(&argumentos, &reiniciarTemporizador);
}

void pedirReinicio(MotivoDoReinicio motivo) {
  registarLog(LOG_NOTA, LOG_REINICIO_PEDIDO, (int32_t)motivo);

  //  Um segundo pedido não adia o primeiro: o que já está marcado mantém-se.
  if (reiniciarTemporizador == nullptr) {
    esp_restart();
    return;
  }
  if (!esp_timer_is_active(reiniciarTemporizador)) {
    esp_timer_start_once(reiniciarTemporizador,
                         (uint64_t)(REINICIAR_PRAZO_DE_CORTESIA_MS * 1000LL));
  }
}

void pedirReinicioComLog(MotivoDoReinicio motivo, uint16_t codigo, int32_t valor) {
  registarLog(LOG_NOTA, codigo, valor);
  pedirReinicio(motivo);
}

bool vaiReiniciar() {
  return reiniciarTemporizador != nullptr && esp_timer_is_active(reiniciarTemporizador);
}
