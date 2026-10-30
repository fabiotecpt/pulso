// ============================================================================
//  armazenamento.h — O contrato da tarefa armazenamento
//
//  O armazenamento é o ÚNICO dono da flash: monta o LittleFS, formata, e é
//  por ele que toda a gente lê e grava ficheiros.
// ============================================================================

#pragma once

#include "comum.h"

//  ZERO É "AINDA NÃO DECIDIU": quem espera pela flash espera por isto sair do
//  zero, e só depois toca em ficheiros.
enum MontagemDaFlash : uint8_t {
  MONTAGEM_POR_FAZER                = 0,
  MONTAGEM_FEITA                    = 1,
  MONTAGEM_FEITA_DEPOIS_DE_FORMATAR = 2,
  MONTAGEM_FALHOU                   = 3
};

//  Corre no setup(), depois do configuracaoIniciar(): é a configuracao que
//  sabe se a reposição deste arranque pede a flash formatada.
void armazenamentoIniciar();

MontagemDaFlash armazenamentoMontagem();

//  Verdadeiro se este arranque tinha uma reposição total e a formatação falhou.
bool armazenamentoFormatacaoDaReposicaoFalhou();

//  Em bytes; -1 se o ficheiro não existir ou a flash não estiver montada.
int32_t armazenamentoTamanhoDoFicheiro(const char* nome);

bool armazenamentoLerFicheiro(const char* nome, uint8_t* destino, size_t capacidade,
                              size_t& lidos);

//  ATÓMICA: escreve num temporário e troca-o pelo ficheiro no fim. Um corte de
//  energia a meio deixa o ficheiro antigo inteiro, ou o novo inteiro.
bool armazenamentoGravarFicheiro(const char* nome, const uint8_t* dados, size_t tamanho);

bool armazenamentoApagarFicheiro(const char* nome);
