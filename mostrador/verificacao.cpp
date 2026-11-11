// ============================================================================
//  verificacao.cpp — Verificações que só se fazem vendo todas as listas
//
//  UM NÚMERO REPETIDO, EM QUALQUER TAREFA, NÃO COMPILA: cada linha DADO de
//  todas as listas vira um case do mesmo switch, e dois case iguais são um
//  erro ("duplicate case value"). O erro aponta para a linha da lista.
//
//  A função nunca é chamada. Existe só para o compilador a ler.
// ============================================================================

#include "comum.h"

#define OPCOES_LISTA(tipo, ...)
#define DADO(tipo, nome, numero, elementos, inicial, ...) case (numero):

[[maybe_unused]] static void verificarNumerosUnicos(uint16_t numero) {
  switch (numero) {
#include "dados.h"
      break;
    default:
      break;
  }
}

#undef DADO
#undef OPCOES_LISTA
