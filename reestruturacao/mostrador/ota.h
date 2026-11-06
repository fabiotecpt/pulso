// ============================================================================
//  ota.h — O contrato da tarefa ota
//
//  AS ATUALIZAÇÕES DO FIRMWARE, e as duas partições de aplicação, que são
//  dela: verifica uma vez por dia o manifesto, descarrega a versão nova para a
//  partição inativa, instala-a na hora marcada (ou por ordem), e confirma-a
//  depois do arranque, ou volta à anterior. O porquê de cada regra:
//  arquitetura.md, ponto 26.
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "ota_dados.h"
#define ESTADO      EstadoOta
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela, os tradutores, as rotas e o comando da
//  consola, e cria a tarefa. Corre no setup().
void otaIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void otaLer(EstadoOta& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void otaConsultar(void (*funcao)(const EstadoOta& estado, void* contexto), void* contexto);

//  O "já salvei" do sistema: com a imagem por confirmar, só depois de a ota
//  ter visto o reinício anunciado e decidido (arquitetura.md, ponto 26.4.8).
//  Corre na tarefa do sistema, e acorda a ota.
bool otaJaSalvou();
