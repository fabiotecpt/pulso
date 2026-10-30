// ============================================================================
//  ecra.ino — Apresentação local
//
//  PAPEL
//    Nasce no arranque e nunca acaba. É SEMPRE A MESMA TAREFA: primeiro mostra
//    o arranque, depois os dados, ou outros ecrãs, à medida que os estados vão
//    existindo. Não há transição nem passagem de testemunho — lê o que há e
//    desenha o que dá.
//
//  LÊ        estado_configuracao (as chaves que o cliente escolheu, em resumo)
//            as grandezas, pelas funções de mostrar das tarefas (os valores)
//            estado_rede, estado_base, estado_tempo (para o ecrã de arranque)
//  ESCREVE   nada
//
//  NÃO TEM LISTA PRÓPRIA DE GRANDEZAS: a escolha vem da configuração, as
//  escolhas possíveis são as que as tarefas marcam para o ecrã.
//
//  FALHAR NÃO BLOQUEIA NADA — o produto fica só sem apresentação local. Se
//  detetar falha resolúvel, faz reset ao painel; isso não reinicia o produto.
//
//  NÃO USA A API. Lê as estruturas em RAM diretamente.
//
//  DUAS ARMADILHAS
//    - LVGL não é reentrante: exige exclusão mútua se alguma vez for tocado de
//      outra tarefa. Por agora só esta tarefa lhe toca, e assim deve ficar.
//    - A escrita na flash PARA OS DOIS NÚCLEOS enquanto apaga um setor. Não se
//      resolve com escalonamento; contorna-se deste lado, tolerando a pausa.
//
//  CADÊNCIA
//    Interior. Verifica o painel na mesma passagem periódica.
// ============================================================================

#include "tipos.h"

static TaskHandle_t ecraHandle = nullptr;

static bool ecraPainelIniciado = false;

static const int64_t ECRA_CADENCIA_EM_MS = 50LL;

// ---------------------------------------------------------------------------
//  Funções internas
// ---------------------------------------------------------------------------

// >>> AQUI: GC9A01 240x240 e LVGL. <<<
static bool ecraIniciarPainel() { return false; }

// >>> AQUI: o ecrã que se vê enquanto os estados não existem — rede, Base,
//     hora, sondagem. Não é uma fase: é o que se desenha quando ainda não há
//     dados. <<<
static void ecraDesenharArranque() {}

// >>> AQUI: as grandezas escolhidas pelo cliente. Monta-se um escritor com o
//     filtro MOSTRAR_NO_ECRA e a função grandeza, e chamam-se as funções de
//     mostrar das tarefas; de cada campo que chega calcula-se o resumoDaChave
//     da chave e procura-se nas chavesDoEcra da configuração, cuja ordem é a
//     ordem no ecrã. O rótulo do descritor é o que se escreve. Uma grandeza
//     sem valor mostra-se VAZIA, nunca com o valor anterior; um resumo que não
//     corresponda a nenhuma chave deixa o lugar vazio. <<<
static void ecraDesenharDados() {}

// >>> AQUI: QR do acesso local, com o nome do AP ou o IP na rede do cliente. <<<
static void ecraDesenharQr() {}

// >>> AQUI: deteção de falha do painel e reset, que não reinicia o produto. <<<
static bool ecraPainelEstaSao() { return true; }

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void ecraTarefa(void* /*parametro*/) {
  ecraPainelIniciado = ecraIniciarPainel();
  if (!ecraPainelIniciado) {
    // Falhar não bloqueia nada. A tarefa fica viva a tentar recuperar.
    // >>> AQUI: registar e decidir a cadência de nova tentativa. <<<
  }

  for (;;) {
    // >>> AQUI: lê o que há e desenha o que dá. Sem máquina de estados: a
    //     escolha do que desenhar sai do que os estados já têm. <<<

    vTaskDelay(pdMS_TO_TICKS(ECRA_CADENCIA_EM_MS));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

//  Não publica estado. Só o que é dela.
void ecraMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, ecraHandle, PILHA_DO_ECRA);
  escreverBooleano(e, "painel iniciado", ecraPainelIniciado);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void ecraCriar() {
  xTaskCreatePinnedToCore(ecraTarefa, "ecra", PILHA_DO_ECRA, nullptr,
                          PRIORIDADE_DO_ECRA, &ecraHandle, NUCLEO_DO_ECRA);
}
