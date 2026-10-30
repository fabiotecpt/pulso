// ============================================================================
//  escrita.h — O percurso de uma escrita, igual em todos os canais
//
//  Módulo genérico. Uma escrita chega sempre como um LOTE — um ou mais pares
//  dado → valor —, seja qual for o canal. Para cada par:
//    1. procura-se o dado: pela tarefa e pelo nome, ou pelo número;
//    2. confere-se que o canal de origem está na escrita do dado;
//    3. lê-se o valor e valida-se contra o tipo e a restrição.
//
//  SE QUALQUER PAR FALHAR, O LOTE INTEIRO É REJEITADO, e o erro diz qual foi.
//  Nada é aplicado.
//
//  Os dados com ficheiro gravam-se, e o produto reinicia para os aplicar. O
//  canal só muda o que se confere no passo 2.
// ============================================================================

#pragma once

#include "comum.h"

static const uint8_t NUMERO_MAXIMO_DE_ITENS_POR_LOTE = 8;

struct ItemDeEscrita {
  const RegistoDeTarefa* tarefa;
  const LinhaDado*       linha;
  uint8_t                valor[TAMANHO_MAXIMO_DO_VALOR];
};

struct LoteDeEscrita {
  ItemDeEscrita itens[NUMERO_MAXIMO_DE_ITENS_POR_LOTE];
  uint8_t       numero;
};

void escritaComecar(LoteDeEscrita& lote);

//  Acrescenta um par ao lote, já identificado, conferido e validado.
//
//  A chave é o número do dado ("4009") ou o nome dele ("nomeDaRede"). O nome
//  só é único dentro da tarefa, e por isso com o nome a tarefa é obrigatória;
//  com o número, se vier, tem de ser a dona.
//
//  O mesmo dado duas vezes no lote fica com o último valor.
bool escritaAcrescentar(LoteDeEscrita& lote, uint8_t canal, const char* tarefa,
                        const char* chave, const char* texto, char* erro, size_t tamanhoDoErro);

//  Aplica o lote inteiro. Verdadeiro: gravado, e o reinício está pedido.
bool escritaAplicar(const LoteDeEscrita& lote, char* erro, size_t tamanhoDoErro);
