// ============================================================================
//  gerar_tabela.h — Gera a tabela descritiva, as listas de opções, o estado
//  e o registo de uma tarefa
//
//  Incluído pelo <tarefa>.cpp de cada tarefa, uma vez. NÃO leva #pragma once.
//  Antes de o incluir, a tarefa define:
//
//    #define LISTA_DADOS     "rede_dados.h"
//    #define ESTADO          EstadoRede
//    #define NOME_DA_TAREFA  "rede"
//    #define BLOCO_DA_TAREFA BLOCO_DA_REDE
//
//  e, só se tiver mais do que um bloco:
//
//    #define BLOCOS_DA_TAREFA BLOCOS_DO_CODEC_MUNDO
//
//  e, só se o estado for grande (arquitetura.md, ponto 9.1.1):
//
//    #define ESTADO_NA_PSRAM true
//
//  O QUE FICA DEFINIDO, tudo static, privado da tarefa:
//    estadoDaTarefa      o Estado<ESTADO> publicado
//    TABELA_DE_DADOS     a tabela descritiva, uma linha por dado, em flash
//    REGISTO_DA_TAREFA   o que a tarefa entrega à registoRegistar
//
//  A tabela é verificada em compilação (ver o comum.h): uma linha incoerente
//  não compila.
// ============================================================================

#ifndef LISTA_DADOS
#error "defina LISTA_DADOS antes de incluir o gerar_tabela.h"
#endif
#ifndef ESTADO
#error "defina ESTADO antes de incluir o gerar_tabela.h"
#endif
#ifndef NOME_DA_TAREFA
#error "defina NOME_DA_TAREFA antes de incluir o gerar_tabela.h"
#endif
#ifndef BLOCO_DA_TAREFA
#error "defina BLOCO_DA_TAREFA antes de incluir o gerar_tabela.h"
#endif
#ifndef BLOCOS_DA_TAREFA
#define BLOCOS_DA_TAREFA 1
#endif
#ifndef ESTADO_NA_PSRAM
#define ESTADO_NA_PSRAM false
#endif

#include "registo.h"

// --- 1. as listas de opções, e a ligação de cada enum à sua -----------------
#define OPCAO(nome, texto, rotulo)                  {(int32_t)(nome), texto, rotulo}
#define OPCAO_COM_VALOR(nome, valor, texto, rotulo) {(int32_t)(nome), texto, rotulo}
#define OPCOES_LISTA(tipo, ...)                                                     \
  static constexpr Opcao OPCOES_DE_##tipo[] = {__VA_ARGS__};                        \
  static constexpr ListaDeOpcoes LISTA_DE_##tipo = {                                \
      OPCOES_DE_##tipo, (uint8_t)(sizeof(OPCOES_DE_##tipo) / sizeof(Opcao))};       \
  template <>                                                                       \
  struct OpcoesDe<tipo> {                                                           \
    static constexpr const ListaDeOpcoes* lista = &LISTA_DE_##tipo;                 \
  };
#define DADO(tipo, nome, numero, elementos, inicial, ...)
#include LISTA_DADOS
#undef DADO
#undef OPCOES_LISTA
#undef OPCAO_COM_VALOR
#undef OPCAO

// --- 2. a tabela -------------------------------------------------------------
#define OPCOES_LISTA(tipo, ...)
#define DADO(tipo, nome, numero, elementos, inicial, ...)                          \
  {(uint16_t)(numero),                                                             \
   #nome,                                                                          \
   tipoDoDado<tipo>(),                                                             \
   tamanhoDoElemento<tipo>(),                                                      \
   comSinal<tipo>(),                                                               \
   (uint16_t)(elementos),                                                          \
   (uint16_t)offsetof(ESTADO, nome.valor),                                         \
   (uint16_t)offsetof(ESTADO, nome.valorJaExiste),                                 \
   (uint16_t)offsetof(ESTADO, nome.naoExisteNoContador),                           \
   (uint16_t)offsetof(ESTADO, nome.nascimento),                                    \
   (uint16_t)sizeof(decltype(ESTADO::nome)::Tipo),                                 \
   OpcoesDe<tipo>::lista,                                                          \
   comValorInicial(inicial),                                                       \
   inteiroDe(inicial),                                                             \
   textoDe(inicial),                                                               \
   Propriedades{__VA_ARGS__}},
static constexpr LinhaDado TABELA_DE_DADOS[] = {
#include LISTA_DADOS
};
#undef DADO
#undef OPCOES_LISTA

static constexpr uint16_t NUMERO_DE_DADOS =
    (uint16_t)(sizeof(TABELA_DE_DADOS) / sizeof(TABELA_DE_DADOS[0]));

static_assert(sizeof(ESTADO) <= 0xFFFF, "o estado não cabe nas posições da tabela");

static_assert(DadosDaTarefa<primeiraLinhaDoente(TABELA_DE_DADOS, NUMERO_DE_DADOS,
                                                BLOCO_DA_TAREFA, BLOCOS_DA_TAREFA)>::coerentes,
              "linha DADO incoerente");

// --- 3. o estado e o registo -------------------------------------------------
static Estado<ESTADO, ESTADO_NA_PSRAM> estadoDaTarefa;

static void fotografarDaTarefa(void* destino) {
  estadoDaTarefa.ler(*static_cast<ESTADO*>(destino));
}

static void consultarDaTarefa(void (*funcao)(const void* estado, void* contexto),
                              void* contexto) {
  estadoDaTarefa.consultar([&](const ESTADO& estado) { funcao(&estado, contexto); });
}

static void aplicarIniciaisDaTarefa(void* estado) {
  registoAplicarIniciais(TABELA_DE_DADOS, NUMERO_DE_DADOS, estado);
}

static const RegistoDeTarefa REGISTO_DA_TAREFA = {
    NOME_DA_TAREFA,       BLOCO_DA_TAREFA,   (uint8_t)(BLOCOS_DA_TAREFA),
    TABELA_DE_DADOS,      NUMERO_DE_DADOS,   (uint16_t)sizeof(ESTADO),
    fotografarDaTarefa,   consultarDaTarefa, aplicarIniciaisDaTarefa};

#undef LISTA_DADOS
#undef ESTADO
#undef NOME_DA_TAREFA
#undef BLOCO_DA_TAREFA
#undef BLOCOS_DA_TAREFA
#undef ESTADO_NA_PSRAM
