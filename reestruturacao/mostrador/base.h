// ============================================================================
//  base.h — O contrato da tarefa base
//
//  A base é TRANSPORTE PURO: recebe método, caminho e corpo, devolve código e
//  corpo. Não conhece rotas, não sabe o que é um cmd nem um res. Quem monta e
//  quem lê o JSON do contrato com a Base é o codec_mundo.
//
//  O que as outras tarefas podem usar: o EstadoBase, o enum CodigoDoPedido, as
//  formas do pedido e da resposta, e as funções de baixo. A lista dos dados é
//  o base_dados.h.
//
//  Serve UM pedido de cada vez, pela ordem de chegada.
// ============================================================================

#pragma once

#include "comum.h"

//  Os códigos de erro do HTTPClient, que a lista de opções CodigoDoPedido usa.
#include <HTTPClient.h>

#define LISTA_DADOS "base_dados.h"
#define ESTADO      EstadoBase
#include "gerar_estado.h"

enum MetodoHttp : uint8_t { METODO_GET = 0, METODO_POST = 1 };

//  POSSE DO CORPO E DO CAMINHO — LER ANTES DE FAZER UM PEDIDO
//  A caixa copia esta ESTRUTURA, não o texto para onde o corpo e o caminho
//  apontam. A base só lê esse texto mais tarde, quando a tarefa dela acordar.
//
//    QUEM FAZ UM POST TEM DE MANTER O BUFFER DO CORPO VIVO ATÉ baseColher()
//    OU baseLibertar(). Um JSON montado na pilha de quem chama, e largado a
//    seguir, envia lixo, e em silêncio.
//
//    O MESMO VALE PARA O CAMINHO QUANDO É MONTADO EM EXECUÇÃO, como na
//    injeção de um comando avulso. Os caminhos do vocabulario.h vivem toda a
//    execução e não têm este problema.
//
//  Na prática: pedir e colher na mesma função.
struct PedidoHttp {
  MetodoHttp  metodo;
  const char* caminho;          // começa por "/"; ver a nota acima
  const char* corpo;            // nullptr no GET; ver a nota acima
  size_t      tamanhoDoCorpo;
  int64_t     limiteEmMs;       // 0 ou negativo: o limite por omissão da base
};

//  O CORPO APONTA PARA MEMÓRIA DO LUGAR, em PSRAM, e não para uma cópia: no
//  pior caso do contrato um /api/data passa dos 27 KB. Quem colhe lê o corpo e
//  só depois chama baseLibertar().
//
//  O código é um CodigoDoPedido, ou o código HTTP com que a Base respondeu.
//  Um corpo só se entrega inteiro: com um código negativo não há corpo.
//
//  A chegada é o instante em que a resposta acabou de chegar, e não o instante
//  em que quem pediu a foi colher. É a ponta certa para datar as leituras.
struct RespostaHttp {
  int         codigo;
  const char* corpo;            // nullptr sem corpo
  size_t      tamanho;
  int64_t     duracaoEmMs;
  int64_t     chegadaEmMs;      // 0 quando nem se tentou
};

//  Inicia o estado e a caixa, reserva os buffers dos lugares, regista a tabela
//  e os tradutores dos logs, e cria a tarefa. Corre no setup().
void baseIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void baseLer(EstadoBase& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void baseConsultar(void (*funcao)(const EstadoBase& estado, void* contexto), void* contexto);

//  Entrega o pedido e devolve de imediato. BILHETE_RECUSADO: não havia lugar,
//  tenta-se depois.
Bilhete basePedir(const PedidoHttp& pedido);

//  Falso enquanto a resposta não existir; nunca bloqueia. NÃO liberta o lugar:
//  o corpo aponta para memória dele.
bool baseColher(Bilhete bilhete, RespostaHttp& destino);

//  Obrigatório depois de colher, e também para desistir de um pedido.
void baseLibertar(Bilhete bilhete);
