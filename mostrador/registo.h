// ============================================================================
//  registo.h — O registo das tabelas das tarefas
//
//  Módulo genérico: não conhece tarefa nenhuma. Cada tarefa entrega aqui o seu
//  RegistoDeTarefa (gerado pelo gerar_tabela.h) no seu Iniciar(), e a partir
//  daí qualquer módulo genérico chega a qualquer dado:
//    - pela tarefa e pelo nome, que é o que a consola escreve;
//    - pelo número, que é o que tudo o resto fora do firmware usa. A tarefa
//      dona acha-se pelo bloco do número.
//
//  O REGISTO FAZ-SE NO setup(), antes de qualquer tarefa correr, e não muda
//  depois. Por isso quem o consulta não precisa de tranca.
// ============================================================================

#pragma once

#include "comum.h"

//  Falso se o registo estiver cheio, ou se o bloco já for de outra tarefa.
bool registoRegistar(const RegistoDeTarefa& tarefa);

uint8_t                registoQuantas();
const RegistoDeTarefa* registoPorIndice(uint8_t indice);
const RegistoDeTarefa* registoPorNome(const char* nome);
const RegistoDeTarefa* registoPorNumero(uint16_t numero);   // pelo bloco

const LinhaDado* registoLinhaPorNumero(const RegistoDeTarefa& tarefa, uint16_t numero);
const LinhaDado* registoLinhaPorNome(const RegistoDeTarefa& tarefa, const char* nome);

//  Os valores iniciais de todas as linhas, num estado de trabalho. Uma linha
//  com SEM_VALOR arranca sem valor, e um texto derivado também: se o ficheiro
//  não o trouxer, é a dona que o calcula.
void registoAplicarIniciais(const LinhaDado* tabela, uint16_t numero, void* estado);

//  Se o valor de um dado já existe, se o dado existe no contador em vigor, e
//  o nascimento dele (0 = sem nascimento), tirados de uma fotografia ou de
//  uma leitura parcial.
bool    registoValorJaExiste(const LinhaDado& linha, const void* estado);
bool    registoExisteNoContador(const LinhaDado& linha, const void* estado);
int64_t registoNascimento(const LinhaDado& linha, const void* estado);

//  A leitura parcial de um dado pelo número: o valor, se já existe, e o
//  nascimento vêm juntos, da mesma publicação, debaixo de uma só tranca.
struct LeituraDeDado {
  const RegistoDeTarefa* tarefa;
  const LinhaDado*       linha;
  uint8_t                valor[TAMANHO_MAXIMO_DO_VALOR];
  bool                   valorJaExiste;
  bool                   existeNoContador;   // falso: o contador em vigor não o tem
  int64_t                nascimento;         // 0 = sem nascimento
};

//  Falso se o número não existir, ou se o dado for maior do que o buffer.
bool registoLerDado(uint16_t numero, LeituraDeDado& destino);
