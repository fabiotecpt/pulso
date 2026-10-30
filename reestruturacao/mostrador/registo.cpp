// ============================================================================
//  registo.cpp — O registo das tabelas das tarefas
// ============================================================================

#include "registo.h"
#include "valores.h"

#include <string.h>

static const RegistoDeTarefa* registoTarefas[NUMERO_MAXIMO_DE_TAREFAS_REGISTADAS];
static uint8_t                registoNumero = 0;

bool registoRegistar(const RegistoDeTarefa& tarefa) {
  if (registoNumero >= NUMERO_MAXIMO_DE_TAREFAS_REGISTADAS) return false;
  //  Os blocos de uma tarefa não podem tocar nos de outra.
  const uint32_t inicio = tarefa.bloco;
  const uint32_t fim    = inicio + (uint32_t)tarefa.numeroDeBlocos * TAMANHO_DO_BLOCO;
  for (uint8_t i = 0; i < registoNumero; i++) {
    const uint32_t outroInicio = registoTarefas[i]->bloco;
    const uint32_t outroFim =
        outroInicio + (uint32_t)registoTarefas[i]->numeroDeBlocos * TAMANHO_DO_BLOCO;
    if (inicio < outroFim && outroInicio < fim) return false;
  }
  registoTarefas[registoNumero++] = &tarefa;
  return true;
}

uint8_t registoQuantas() { return registoNumero; }

const RegistoDeTarefa* registoPorIndice(uint8_t indice) {
  return (indice < registoNumero) ? registoTarefas[indice] : nullptr;
}

const RegistoDeTarefa* registoPorNome(const char* nome) {
  if (nome == nullptr) return nullptr;
  for (uint8_t i = 0; i < registoNumero; i++) {
    if (strcmp(registoTarefas[i]->nome, nome) == 0) return registoTarefas[i];
  }
  return nullptr;
}

const RegistoDeTarefa* registoPorNumero(uint16_t numero) {
  for (uint8_t i = 0; i < registoNumero; i++) {
    const uint32_t bloco = registoTarefas[i]->bloco;
    const uint32_t fim   = bloco + (uint32_t)registoTarefas[i]->numeroDeBlocos * TAMANHO_DO_BLOCO;
    if (numero >= bloco && numero < fim) return registoTarefas[i];
  }
  return nullptr;
}

const LinhaDado* registoLinhaPorNumero(const RegistoDeTarefa& tarefa, uint16_t numero) {
  for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
    if (tarefa.tabela[i].numero == numero) return &tarefa.tabela[i];
  }
  return nullptr;
}

const LinhaDado* registoLinhaPorNome(const RegistoDeTarefa& tarefa, const char* nome) {
  if (nome == nullptr) return nullptr;
  for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
    if (strcmp(tarefa.tabela[i].nome, nome) == 0) return &tarefa.tabela[i];
  }
  return nullptr;
}

const LinhaDado* registoLinhaPorPosicao(const RegistoDeTarefa& tarefa, int16_t posicao) {
  if (posicao == SEM_CAMPO) return nullptr;
  for (uint16_t i = 0; i < tarefa.numeroDeDados; i++) {
    if (tarefa.tabela[i].posicao == (uint16_t)posicao) return &tarefa.tabela[i];
  }
  return nullptr;
}

void registoAplicarIniciais(const LinhaDado* tabela, uint16_t numero, void* estado) {
  uint8_t* base = static_cast<uint8_t*>(estado);
  for (uint16_t i = 0; i < numero; i++) {
    const LinhaDado& l     = tabela[i];
    uint8_t*         campo = base + l.posicao;
    memset(campo, 0, l.tamanho);
    base[l.posicaoDoTem]       = l.inicialComValor ? 1 : 0;
    base[l.posicaoDoNaoExiste] = 0;
    if (l.p.instanteProprio) memset(base + l.posicaoDoInstante, 0, sizeof(int64_t));
    if (!l.inicialComValor) continue;

    if (l.tipo == TIPO_TEXTO) {
      //  O texto inicial já foi conferido em compilação: cabe no campo.
      const char* texto = (l.inicialTexto != nullptr) ? l.inicialTexto : "";
      strncpy((char*)campo, texto, l.tamanho - 1);
      continue;
    }
    for (uint16_t e = 0; e < l.elementos; e++) {
      valorEscreverInteiro(l, campo, e, l.inicialInteiro);
    }
  }
}

bool registoTemValor(const LinhaDado& linha, const void* estado) {
  return *(static_cast<const uint8_t*>(estado) + linha.posicaoDoTem) != 0;
}

bool registoExiste(const LinhaDado& linha, const void* estado) {
  return *(static_cast<const uint8_t*>(estado) + linha.posicaoDoNaoExiste) == 0;
}

//  Com .instanteProprio, o instante está dentro do próprio Dado, e só vale com
//  valor. Com .instante, aponta para o valor de um Dado<int64_t>; o "tem" dele
//  está logo a seguir, numa posição fixa.
int64_t registoInstante(const LinhaDado& linha, const void* estado) {
  if (linha.p.instanteProprio) {
    if (!registoTemValor(linha, estado)) return 0;
    int64_t instante = 0;
    memcpy(&instante, static_cast<const uint8_t*>(estado) + linha.posicaoDoInstante,
           sizeof(instante));
    return instante;
  }
  if (linha.p.instante == SEM_CAMPO) return 0;
  const uint8_t* dado = static_cast<const uint8_t*>(estado) + linha.p.instante;
  if (dado[POSICAO_DO_TEM_NUM_INSTANTE] == 0) return 0;
  int64_t instante = 0;
  memcpy(&instante, dado, sizeof(instante));
  return instante;
}

//  O contexto da leitura parcial: o que a função de cópia precisa, e onde
//  deixa o que copiou.
struct ContextoDaLeitura {
  const LinhaDado* linha;
  LeituraDeDado*   destino;
};

static void registoCopiarDado(const void* estado, void* contexto) {
  ContextoDaLeitura* c = static_cast<ContextoDaLeitura*>(contexto);
  memcpy(c->destino->valor, static_cast<const uint8_t*>(estado) + c->linha->posicao,
         c->linha->tamanho);
  c->destino->temValor = registoTemValor(*c->linha, estado);
  c->destino->existe   = registoExiste(*c->linha, estado);
  c->destino->instante = registoInstante(*c->linha, estado);
}

bool registoLerDado(uint16_t numero, LeituraDeDado& destino) {
  destino.tarefa   = registoPorNumero(numero);
  destino.linha    = nullptr;
  destino.temValor = false;
  destino.existe   = true;
  destino.instante = 0;
  if (destino.tarefa == nullptr) return false;

  destino.linha = registoLinhaPorNumero(*destino.tarefa, numero);
  if (destino.linha == nullptr || destino.linha->tamanho > sizeof(destino.valor)) return false;

  memset(destino.valor, 0, sizeof(destino.valor));
  ContextoDaLeitura contexto = {destino.linha, &destino};
  destino.tarefa->consultar(registoCopiarDado, &contexto);
  return true;
}
