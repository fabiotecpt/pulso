// ============================================================================
//  ota.ino — Atualização de firmware
//
//  PAPEL
//    Recebe uma imagem, por duas vias:
//      - descarga própria, quando há internet (pull diário de um URL fixo);
//      - upload pela ligacao_local, numa rota que NÃO aceita origem remota.
//
//    O upload é FLUXO: escreve-se à medida que chega, porque não cabe em RAM.
//    Valida, escreve na partição inativa e pede reinício.
//
//  ESCREVE   a partição inativa, e um ficheiro próprio com as versões falhadas
//  LÊ        estado_rede (sem STA não há descarga; em modo AP não existe)
//  MOSTRA    a versão a correr, a data da compilação e a partição em uso —
//            depois de uma OTA, a troca de partição é o que se quer confirmar
//
//  ---------------------------------------------------------------------------
//  DEPOIS DE ARRANCAR NA VERSÃO NOVA
//  ---------------------------------------------------------------------------
//  Declara-a boa segundo critério a definir; se não declarar, o gestor de
//  arranque volta à anterior no reinício seguinte. A própria tarefa pode fazer
//  de vigia.
//
//  Guarda num ficheiro próprio quantas vezes cada versão falhou, e desiste
//  dela ao fim de algumas tentativas ESPAÇADAS — nunca à primeira, para que
//  uma falha acidental não condene uma versão boa.
//
//  O UPLOAD MANUAL IGNORA ESSA LISTA, porque quem está fisicamente lá quer
//  mesmo.
//
//  ---------------------------------------------------------------------------
//  ROTAÇÃO DE FICHEIROS
//  ---------------------------------------------------------------------------
//  O ficheiro das versões falhadas ocupa espaço mas NUNCA é apagado para o
//  libertar. A rotação do armazenamento atua só sobre os ficheiros de dados.
//
//  PENDÊNCIA
//    O critério de "funciona bem" para declarar uma versão boa.
// ============================================================================

#include <esp_ota_ops.h>

#include "tipos.h"

static TaskHandle_t otaHandle = nullptr;

static const int64_t OTA_INTERVALO_DO_PULL_EM_MS = 24LL * 3600LL * 1000LL;
static const int64_t OTA_CADENCIA_EM_MS          = 60000LL;

// ---------------------------------------------------------------------------
//  Privado
// ---------------------------------------------------------------------------

static bool otaEmCurso           = false;
static bool otaVersaoJaDeclarada = false;

// ---------------------------------------------------------------------------
//  Contrato — upload em fluxo
// ---------------------------------------------------------------------------
//  Não é a caixa de pedidos: o upload chega aos pedaços pela ligacao_local e
//  escreve-se à medida que chega. Três chamadas, nesta ordem.

// >>> AQUI: abrir a partição inativa. <<<
bool otaComecar(size_t /*tamanhoEsperado*/) { return false; }

// >>> AQUI: escrever o pedaço. <<<
bool otaReceberPedaco(const uint8_t* /*dados*/, size_t /*n*/) { return false; }

// >>> AQUI: validar SHA256 e assinatura, fechar, e pedir reinício.
//     Firmware não assinado não arranca — a chave pública está em eFuse. <<<
bool otaConcluir() { return false; }

bool otaEstaEmCurso() { return otaEmCurso; }

// ---------------------------------------------------------------------------
//  Funções internas
// ---------------------------------------------------------------------------

// >>> AQUI: pull do ficheiro de versões num URL fixo. <<<
static bool otaHaVersaoNova(char* /*versao*/, size_t /*capacidade*/) { return false; }

// Cada produto converte o MAC em 0-99 por hash e atualiza se ficar abaixo da
// percentagem publicada. É APROXIMADO — em frotas pequenas o desvio é grande.
// >>> AQUI. <<<
static bool otaEstaNoLote(uint8_t /*percentagem*/) { return false; }

// >>> AQUI: ler e escrever o ficheiro das versões falhadas. <<<
static uint8_t otaFalhasDaVersao(const char* /*versao*/) { return 0; }
static void    otaRegistarFalha(const char* /*versao*/) {}

// >>> AQUI: o critério de "funciona bem". POR DEFINIR. <<<
static bool otaVersaoParecemBoa() { return false; }

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void otaTarefa(void* /*parametro*/) {
  for (;;) {
    // Vigia: declarar boa a versão em que estamos a correr, uma vez.
    if (!otaVersaoJaDeclarada && otaVersaoParecemBoa()) {
      // >>> AQUI: marcar como válida no gestor de arranque. <<<
      otaVersaoJaDeclarada = true;
      registarLog(LOG_NOTA, LOG_VERSAO_DECLARADA_BOA, 0);
    }

    EstadoRede rede;
    redeLer(rede);

    if (rede.staLigada && !otaEmCurso) {
      // >>> AQUI: pull, lote, lista de falhadas, descarga, validação,
      //     escrita na partição inativa, pedirReinicio(REINICIO_POR_OTA). <<<
    }

    vTaskDelay(pdMS_TO_TICKS(OTA_CADENCIA_EM_MS));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

//  A versão vai para a API: é por ela que se sabe de fora o que está a correr.
static constexpr DescritorDeCampo OTA_CAMPOS[] = {
    {"versao", "Versão do firmware", MOSTRAR_NA_API, FORMA_TEXTO, 0, ""}};

static_assert(nomesCabem(OTA_CAMPOS),
              "uma chave da ota passa do LARGURA_DO_NOME (vocabulario.h)");

void otaMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, otaHandle, PILHA_DA_OTA);

  mostrarCampo(e, OTA_CAMPOS[0], true, 0, VERSAO_DO_FIRMWARE, 0);
  escreverTexto(e, "compilado em", DATA_DA_COMPILACAO);

  //  Qual das duas partições de aplicação está a correr.
  const esp_partition_t* particao = esp_ota_get_running_partition();
  escreverTexto(e, "particao", particao != nullptr ? particao->label : "?");

  escreverBooleano(e, "upload em curso", otaEmCurso);
  escreverBooleano(e, "versao declarada boa", otaVersaoJaDeclarada);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void otaCriar() {
  xTaskCreatePinnedToCore(otaTarefa, "ota", PILHA_DA_OTA, nullptr, PRIORIDADE_DA_OTA,
                          &otaHandle, NUCLEO_DA_OTA);
}
