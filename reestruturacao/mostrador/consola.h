// ============================================================================
//  consola.h — O contrato da tarefa consola
//
//  A porta série. Lê comandos, mostra os dados das tarefas registadas pelo
//  módulo genérico, e escreve pelo percurso genérico de escrita, com o canal
//  SERIE. Não conhece tarefa nenhuma.
//
//  O QUE SÓ UMA TAREFA SABE MOSTRAR — o que não é dado, como o anel da
//  agregacao_energia — entra por um comando que a tarefa regista aqui. A
//  função corre na tarefa da consola e escreve na série.
// ============================================================================

#pragma once

#include "comum.h"

void consolaIniciar();

//  Os argumentos vêm já partidos, sem o nome do comando.
typedef void (*FuncaoDeComandoDeTarefa)(char** argumentos, uint8_t quantos);

//  No Iniciar() da tarefa, antes de as tarefas correrem. Falso se o nome já
//  existir ou não houver lugar. A ajuda escreve-se como a dos comandos da
//  consola: a primeira linha diz o que é, e cada "\n" abre uma linha recuada
//  para uma forma ou um argumento, com a explicação numa segunda coluna.
bool consolaRegistarComando(const char* nome, FuncaoDeComandoDeTarefa funcao, const char* ajuda);

//  O valor de um parâmetro nome=valor dos argumentos, ou nullptr.
const char* consolaParametro(char** argumentos, uint8_t quantos, const char* nome);
