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

// ============================================================================
//  Os registos das agregações
// ============================================================================
//  Ficheiros de registos de tamanho fixo, um por intervalo, por família e
//  pelo UTC. Os valores vão em big-endian, como o contador os dá, e o que não
//  existe vai a REGISTO_SEM_VALOR.
//
//  >>> AQUI hoje o armazenamento ainda não guarda registos: o
//  armazenamentoGuardaRegistos() diz que não, a gravação recusa e a leitura
//  falha. A agregacao_energia já os entrega e já os pede, e passa a usá-los
//  sem mudar quando o armazenamento migrar.
enum FamiliaDeRegisto : uint8_t {
  FAMILIA_ENERGIA     = 0,   // 5 min: o A+ e o A− agregados, 8 B
  FAMILIA_TRI_ENERGIA = 1    // 5 min: o A+ das fases 1 a 3 e o A− das fases 1 a 3, 24 B
};

static const uint8_t  TAMANHO_DO_REGISTO_DE_ENERGIA     = 8;
static const uint8_t  TAMANHO_DO_REGISTO_DE_TRI_ENERGIA = 24;
static const int64_t  INTERVALO_DOS_REGISTOS_DE_ENERGIA_S = 300LL;
static const uint32_t REGISTO_SEM_VALOR                 = 0xFFFFFFFFUL;

//  Se há ficheiros de registos para ler e gravar.
bool armazenamentoGuardaRegistos();

//  Entrega o registo do intervalo que começa neste UTC. Não espera pela flash:
//  o registo vai para a fila de gravação. Falso se for recusado.
bool armazenamentoGravarRegisto(FamiliaDeRegisto familia, int64_t utc, const uint8_t* bytes,
                                uint8_t tamanho);

//  Registos seguidos, a partir do intervalo deste UTC, sem cabeçalho; o que
//  não existe vem a REGISTO_SEM_VALOR. Para no instante atual e na
//  capacidade. Falso sem ficheiros, sem hora ou com erro de leitura.
bool armazenamentoLerRegistos(FamiliaDeRegisto familia, int64_t desdeUtc, uint16_t quantos,
                              uint8_t* destino, size_t capacidade, uint16_t& lidos);
