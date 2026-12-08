// ============================================================================
//  opcoes_partilhadas.h — As listas de opções que servem mais de uma tarefa
//
//  Uma lista de OPCOES_LISTA vive no <tarefa>_dados.h e é privada da tarefa:
//  o gerar_tabela.h escreve-a static, no .cpp dela. Uma outra tarefa não pode
//  declarar um dado desse tipo, porque no .cpp dela o tipo não tem lista.
//
//  QUANDO UMA SEGUNDA TAREFA PRECISA DE UM DADO DO MESMO TIPO, a lista sai do
//  _dados.h e vem para aqui. Gera-se uma só vez — o enum, a lista e a ligação
//  OpcoesDe — e qualquer _dados.h usa o tipo sem o declarar. Para usar só os
//  valores do enum nas contas, não é preciso: basta incluir o .h da dona.
//
//  Escrevem-se sempre com o valor explícito: uma lista partilhada é um
//  contrato entre tarefas, e os valores não podem depender da ordem.
//
//  Incluído no fim do comum.h.
// ============================================================================

#pragma once

#define OPCAO_PARTILHADA_NO_ENUM(nome, valor, texto, rotulo)   nome = (valor),
#define OPCAO_PARTILHADA_NA_LISTA(nome, valor, texto, rotulo)  {(int32_t)(valor), texto, rotulo},

#define OPCOES_PARTILHADAS(tipo, LISTA)                                              \
  enum tipo : int16_t { LISTA(OPCAO_PARTILHADA_NO_ENUM) };                           \
  inline constexpr Opcao OPCOES_DE_##tipo[] = {LISTA(OPCAO_PARTILHADA_NA_LISTA)};    \
  inline constexpr ListaDeOpcoes LISTA_DE_##tipo = {                                 \
      OPCOES_DE_##tipo, (uint8_t)(sizeof(OPCOES_DE_##tipo) / sizeof(Opcao))};        \
  template <>                                                                        \
  struct OpcoesDe<tipo> {                                                            \
    static constexpr const ListaDeOpcoes* lista = &LISTA_DE_##tipo;                  \
  };

// ============================================================================
//  PeriodoHorario — o codec_mundo (o dado 11) e a erse
// ============================================================================
//  OS NÚMEROS SÃO OS DO CONTADOR: o registo do período dá 1 vazio, 2 ponta,
//  3 cheia. Com os mesmos números, comparar o que a ERSE diz com o que o
//  contador publica é uma igualdade. O contador admite até seis períodos: de 4
//  a 9 fica livre para eles. Os que só existem na opção do cliente ficam a
//  partir de 10, fora do caminho, e o contador nunca os manda.
#define LISTA_PERIODO_HORARIO(OPCAO)                                        \
  OPCAO(PERIODO_VAZIO,         1,  "vazio",         "Vazio")                \
  OPCAO(PERIODO_PONTA,         2,  "ponta",         "Ponta")                \
  OPCAO(PERIODO_CHEIA,         3,  "cheia",         "Cheia")                \
  OPCAO(PERIODO_FORA_DE_VAZIO, 10, "fora_de_vazio", "Fora de vazio")        \
  OPCAO(PERIODO_SIMPLES,       11, "simples",       "Simples")

OPCOES_PARTILHADAS(PeriodoHorario, LISTA_PERIODO_HORARIO)

// ============================================================================
//  CicloHorario — a sondagem_mundo (o ciclo do contador, 9006) e o dinheiro
// ============================================================================
//  Tirado do calendário ativo: CD é diário, CS é semanal. Desconhecido é um
//  calendário lido sem erro que não começa por nenhum dos dois: o produto só
//  trabalha com o diário e o semanal, e quem lê o ciclo trata o desconhecido
//  como inválido. O semanal e o diário são também os índices das folhas da
//  erse, e por isso ficam 0 e 1.
#define LISTA_CICLO_HORARIO(OPCAO)                                          \
  OPCAO(CICLO_SEMANAL,      0, "semanal",      "Semanal")                   \
  OPCAO(CICLO_DIARIO,       1, "diario",       "Diário")                    \
  OPCAO(CICLO_DESCONHECIDO, 2, "desconhecido", "Desconhecido")

OPCOES_PARTILHADAS(CicloHorario, LISTA_CICLO_HORARIO)

// ============================================================================
//  OrigemDoValor — a agregacao_eletrica e o ambiente
// ============================================================================
//  De onde veio um extremo dos indicadores:
//    medido        de uma leitura deste arranque, com o instante dela
//    reconstruído  dos ficheiros, na reconstrução: um extremo gravado, com o
//                  início do intervalo dele como instante (ou, na potência
//                  mínima, o valor do /fantasma.json, com o instante dele)
//    adaptado      dos ficheiros, mas de um valor indireto: uma média no lugar
//                  de um extremo (cada dona diz qual)
#define LISTA_ORIGEM_DO_VALOR(OPCAO)                                        \
  OPCAO(VALOR_MEDIDO,       0, "medido",       "Medido")                    \
  OPCAO(VALOR_RECONSTRUIDO, 1, "reconstruido", "Reconstruído")              \
  OPCAO(VALOR_ADAPTADO,     2, "adaptado",     "Reconstrução adaptada")

OPCOES_PARTILHADAS(OrigemDoValor, LISTA_ORIGEM_DO_VALOR)
