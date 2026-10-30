// ============================================================================
//  ligacao_remota.ino — Túnel para o exterior
//
//  PAPEL
//    Abre e mantém o túnel, apresentando a chave que está no
//    estado_configuracao. SEM CHAVE, NÃO HÁ TÚNEL.
//
//    O produto liga-se PARA FORA, o que atravessa NAT sem abrir portas. O site
//    é carteiro: não aloja nem guarda dados.
//
//  LÊ        estado_rede — é a ÚNICA tarefa que se importa com as TRANSIÇÕES
//            da rede, para saber quando reabrir o túnel
//            estado_configuracao (a chave)
//  ESCREVE   nada
//
//  OS PEDIDOS QUE DESCEM SÃO TRATADOS COMO OS LOCAIS
//    Mesma tabela, mesmas funções, com ORIGEM REMOTA. Rotas que não aceitem
//    origem remota não chegam a ser chamadas.
//
//  MULTIPLEXAGEM
//    Cada pedido leva um ID e o produto responde com o mesmo ID. Obrigatório
//    desde a v1 do protocolo. Limite prático de poucos clientes.
//    O acesso local não multiplexa.
//
//  EM MODO AP NÃO HÁ TÚNEL
//    Sem STA não há caminho para fora. A tarefa nasce na mesma e dorme — o
//    vazio não é caso especial.
// ============================================================================

#include "tipos.h"

static TaskHandle_t ligacaoRemotaHandle = nullptr;

//  A dormir, sem chave ou sem STA; e com o túnel aberto, a atender.
static const int64_t LIGACAO_REMOTA_ESPERA_SEM_TUNEL_MS = 2000LL;
static const int64_t LIGACAO_REMOTA_CADENCIA_MS         = 50LL;

// ---------------------------------------------------------------------------
//  Funções internas
// ---------------------------------------------------------------------------

// >>> AQUI: abrir o túnel e apresentar a chave. <<<
static bool tunelAbrir(const EstadoConfiguracao& /*config*/) { return false; }

// >>> AQUI: manter vivo, e detetar a queda. <<<
static bool tunelEstaVivo() { return false; }

// >>> AQUI: o escritor de JSON para as respostas que sobem, com o ID do
//     pedido. É o mesmo formato da ligacao_local, mas o envio é outro. <<<
static void ligacaoRemotaMontarEscritor(Escritor& /*escritor*/, void* /*contexto*/) {}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void ligacaoRemotaTarefa(void* /*parametro*/) {
  for (;;) {
    EstadoConfiguracao config;
    EstadoRede         rede;
    configuracaoLer(config);
    redeLer(rede);

    // Duas condições: chave e STA. Sem qualquer uma delas, dorme.
    if (config.chaveDoTunel[0] == '\0' || !rede.staLigada) {
      vTaskDelay(pdMS_TO_TICKS(LIGACAO_REMOTA_ESPERA_SEM_TUNEL_MS));
      continue;
    }

    // >>> AQUI: abrir se estiver fechado, e atender o que descer.
    //     Cada pedido: montar o PedidoDeRota com ORIGEM_REMOTA, montar o
    //     escritor, rotaServir(), responder com o mesmo ID. <<<

    vTaskDelay(pdMS_TO_TICKS(LIGACAO_REMOTA_CADENCIA_MS));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

void ligacaoRemotaMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, ligacaoRemotaHandle, PILHA_DA_LIGACAO_REMOTA);
  escreverBooleano(e, "tunel aberto", tunelEstaVivo());
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void ligacaoRemotaCriar() {
  xTaskCreatePinnedToCore(ligacaoRemotaTarefa, "ligacao_remota",
                          PILHA_DA_LIGACAO_REMOTA, nullptr, PRIORIDADE_DA_LIGACAO_REMOTA,
                          &ligacaoRemotaHandle, NUCLEO_DA_LIGACAO_REMOTA);
}
