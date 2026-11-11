// ============================================================================
//  ligacao_remota.h — O contrato da tarefa ligacao_remota
//
//  A PORTA DE ENTRADA REMOTA: o Mostrador abre ele próprio um WebSocket para
//  o servidor (wss://, para fora, e assim atravessa o NAT sem abrir portas) e
//  mantém-no aberto. Os pedidos que descem servem-se pelo registo das rotas
//  (rotas.h), com a origem remota e os canais API_EXTERNA e CFG_REMOTA; não
//  sabe o que as rotas fazem. O servidor é carteiro: não guarda dados.
//
//  O porquê de cada regra: documentação da ligacao_remota, 18.
// ============================================================================

#pragma once

#include "comum.h"

#define LISTA_DADOS "ligacao_remota_dados.h"
#define ESTADO      EstadoLigacaoRemota
#include "gerar_estado.h"

//  Inicia o estado, regista a tabela, os tradutores e o comando "remota" da
//  consola, e cria a tarefa. Corre no setup().
void ligacaoRemotaIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void ligacaoRemotaLer(EstadoLigacaoRemota& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void ligacaoRemotaConsultar(void (*funcao)(const EstadoLigacaoRemota& estado, void* contexto),
                            void* contexto);
