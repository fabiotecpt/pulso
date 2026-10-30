// ============================================================================
//  gerar_estado.h — Gera os enums das opções e a estrutura de estado
//
//  Incluído pelo <tarefa>.h de cada tarefa, uma vez por tarefa. Por isso NÃO
//  leva #pragma once. Antes de o incluir, a tarefa define:
//
//    #define LISTA_DADOS "rede_dados.h"     o ficheiro da lista
//    #define ESTADO      EstadoRede         o nome da estrutura
//
//  e no fim os dois ficam por definir, para a tarefa seguinte.
//
//  Duas passagens pela lista:
//    1. as OPCOES_LISTA dão os enums, que a estrutura usa como tipos;
//    2. as linhas DADO dão os campos da estrutura, pela ordem da lista.
// ============================================================================

#ifndef LISTA_DADOS
#error "defina LISTA_DADOS antes de incluir o gerar_estado.h"
#endif
#ifndef ESTADO
#error "defina ESTADO antes de incluir o gerar_estado.h"
#endif

// --- 1. os enums -------------------------------------------------------------
#define OPCAO(nome, texto, rotulo)                  nome
#define OPCAO_COM_VALOR(nome, valor, texto, rotulo) nome = (valor)
//  int16_t e não uint8_t: há opções com códigos negativos ou acima de 255 (os
//  códigos HTTP da base). Nos ficheiros vai o texto, e o tamanho não conta.
#define OPCOES_LISTA(tipo, ...)                     enum tipo : int16_t { __VA_ARGS__ };
#define DADO(tipo, nome, numero, elementos, inicial, ...)
#include LISTA_DADOS
#undef DADO
#undef OPCOES_LISTA
#undef OPCAO_COM_VALOR
#undef OPCAO

// --- 2. a estrutura ----------------------------------------------------------
//  As propriedades leem-se aqui só para saber se o Dado leva o instante
//  próprio. O CAMPO() do .instante ainda não tem estrutura para onde apontar,
//  e por isso vale SEM_CAMPO nesta passagem: quem o confere é o gerar_tabela.h.
#define CAMPO(nome) SEM_CAMPO
#define OPCOES_LISTA(tipo, ...)
#define DADO(tipo, nome, numero, elementos, inicial, ...) \
  Dado<typename Celula<tipo, (elementos)>::t, Propriedades{__VA_ARGS__}.instanteProprio> nome;
struct ESTADO {
#include LISTA_DADOS
};
#undef DADO
#undef OPCOES_LISTA
#undef CAMPO

#undef LISTA_DADOS
#undef ESTADO
