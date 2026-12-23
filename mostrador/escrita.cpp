// ============================================================================
//  escrita.cpp — O percurso de uma escrita
// ============================================================================

#include "escrita.h"
#include "registo.h"
#include "valores.h"
#include "configuracao.h"
#include "sistema.h"

#include <esp_heap_caps.h>
#include <string.h>
#include <stdlib.h>

void escritaComecar(LoteDeEscrita& lote) { lote.numero = 0; }

static bool escritaSoAlgarismos(const char* texto) {
  if (texto == nullptr || texto[0] == '\0') return false;
  for (size_t i = 0; texto[i] != '\0'; i++) {
    if (texto[i] < '0' || texto[i] > '9') return false;
  }
  return true;
}

//  Os passos 1 e 2: o dado, e se o canal o pode escrever.
static bool escritaIdentificar(uint8_t canal, const char* tarefa, const char* chave,
                               const RegistoDeTarefa*& dona, const LinhaDado*& linha, char* erro,
                               size_t tamanhoDoErro) {
  dona  = nullptr;
  linha = nullptr;

  if (escritaSoAlgarismos(chave)) {
    const unsigned long numero = strtoul(chave, nullptr, 10);
    if (numero <= 0xFFFF) {
      dona = registoPorNumero((uint16_t)numero);
      if (dona != nullptr) linha = registoLinhaPorNumero(*dona, (uint16_t)numero);
    }
    if (linha != nullptr && tarefa != nullptr && strcmp(tarefa, dona->nome) != 0) {
      snprintf(erro, tamanhoDoErro, "%s não é da tarefa %s, é da %s", chave, tarefa, dona->nome);
      return false;
    }
  } else {
    if (tarefa == nullptr) {
      snprintf(erro, tamanhoDoErro, "%s: pelo nome, diga a tarefa (ou use o número)", chave);
      return false;
    }
    dona = registoPorNome(tarefa);
    if (dona == nullptr) {
      snprintf(erro, tamanhoDoErro, "tarefa desconhecida: %s", tarefa);
      return false;
    }
    linha = registoLinhaPorNome(*dona, chave);
  }

  if (linha == nullptr) {
    snprintf(erro, tamanhoDoErro, "dado desconhecido: %s", chave);
    return false;
  }

  //  A propriedade de escrita manda sempre: nenhum canal altera um dado fora
  //  do que ela permite.
  if ((linha->p.escrita & canal) == 0) {
    snprintf(erro, tamanhoDoErro, "%s não se pode alterar por aqui", linha->nome);
    return false;
  }
  return true;
}

//  O lugar do dado no lote: o que já tem, ou um novo. nullptr com o lote cheio.
static ItemDeEscrita* escritaLugar(LoteDeEscrita& lote, const LinhaDado* linha, char* erro,
                                   size_t tamanhoDoErro) {
  for (uint8_t i = 0; i < lote.numero; i++) {
    if (lote.itens[i].linha == linha) return &lote.itens[i];
  }
  if (lote.numero >= NUMERO_MAXIMO_DE_ITENS_POR_LOTE) {
    snprintf(erro, tamanhoDoErro, "no máximo %u dados de cada vez",
             (unsigned)NUMERO_MAXIMO_DE_ITENS_POR_LOTE);
    return nullptr;
  }
  return &lote.itens[lote.numero];
}

static void escritaGuardar(LoteDeEscrita& lote, ItemDeEscrita* item, const RegistoDeTarefa* dona,
                           const LinhaDado* linha, const uint8_t* valor) {
  item->tarefa = dona;
  item->linha  = linha;
  item->semValor = (valor == nullptr);
  if (valor != nullptr) memcpy(item->valor, valor, TAMANHO_MAXIMO_DO_VALOR);
  else                  memset(item->valor, 0, TAMANHO_MAXIMO_DO_VALOR);
  if (item == &lote.itens[lote.numero]) lote.numero++;
}

bool escritaAcrescentarSemValor(LoteDeEscrita& lote, uint8_t canal, const char* tarefa,
                                const char* chave, char* erro, size_t tamanhoDoErro) {
  const RegistoDeTarefa* dona  = nullptr;
  const LinhaDado*       linha = nullptr;
  if (!escritaIdentificar(canal, tarefa, chave, dona, linha, erro, tamanhoDoErro)) return false;
  ItemDeEscrita* item = escritaLugar(lote, linha, erro, tamanhoDoErro);
  if (item == nullptr) return false;
  escritaGuardar(lote, item, dona, linha, nullptr);
  return true;
}

bool escritaAcrescentar(LoteDeEscrita& lote, uint8_t canal, const char* tarefa,
                        const char* chave, const char* texto, char* erro, size_t tamanhoDoErro) {
  const RegistoDeTarefa* dona  = nullptr;
  const LinhaDado*       linha = nullptr;
  if (!escritaIdentificar(canal, tarefa, chave, dona, linha, erro, tamanhoDoErro)) return false;

  ItemDeEscrita* item = escritaLugar(lote, linha, erro, tamanhoDoErro);
  if (item == nullptr) return false;

  // --- 3. o valor ---
  uint8_t valor[TAMANHO_MAXIMO_DO_VALOR];
  memset(valor, 0, sizeof(valor));
  if (!valorDeTexto(*linha, texto, valor, erro, tamanhoDoErro)) return false;

  escritaGuardar(lote, item, dona, linha, valor);
  return true;
}

bool escritaAcrescentarJson(LoteDeEscrita& lote, uint8_t canal, const char* chave,
                            JsonVariantConst valor, char* erro, size_t tamanhoDoErro) {
  const RegistoDeTarefa* dona  = nullptr;
  const LinhaDado*       linha = nullptr;
  if (!escritaIdentificar(canal, nullptr, chave, dona, linha, erro, tamanhoDoErro)) return false;

  //  O que este canal viu foi o TEXTO_OFUSCADO: devolvido tal e qual, não muda nada.
  if (valorSaidaNoCanal(*linha, canal) == SAIDA_OFUSCADA && valor.is<const char*>() &&
      strcmp(valor.as<const char*>(), TEXTO_OFUSCADO) == 0) {
    return true;   // mantém o que está gravado
  }

  ItemDeEscrita* item = escritaLugar(lote, linha, erro, tamanhoDoErro);
  if (item == nullptr) return false;

  // --- 3. o valor ---
  uint8_t novo[TAMANHO_MAXIMO_DO_VALOR];
  memset(novo, 0, sizeof(novo));
  if (!valorDeJson(*linha, valor, novo, erro, tamanhoDoErro)) return false;

  escritaGuardar(lote, item, dona, linha, novo);
  return true;
}

LoteDeEscrita* escritaNovoLote() {
  void* memoria = heap_caps_malloc(sizeof(LoteDeEscrita), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (memoria == nullptr) memoria = heap_caps_malloc(sizeof(LoteDeEscrita), MALLOC_CAP_8BIT);
  if (memoria == nullptr) return nullptr;
  LoteDeEscrita* lote = static_cast<LoteDeEscrita*>(memoria);
  escritaComecar(*lote);
  return lote;
}

void escritaLibertarLote(LoteDeEscrita* lote) {
  if (lote != nullptr) heap_caps_free(lote);
}

bool escritaAplicar(const LoteDeEscrita& lote, char* erro, size_t tamanhoDoErro, bool* reinicia) {
  if (reinicia != nullptr) *reinicia = false;
  if (lote.numero == 0) {
    snprintf(erro, tamanhoDoErro, "nada para gravar");
    return false;
  }

  ValorAGravar aGravar[NUMERO_MAXIMO_DE_ITENS_POR_LOTE];
  bool         reiniciar = false;
  for (uint8_t i = 0; i < lote.numero; i++) {
    const LinhaDado& linha = *lote.itens[i].linha;
    //  A escrita de um dado sem ficheiro ainda não existe: nenhum dado de hoje
    //  é assim (pendente, documentação geral, 65).
    if (linha.p.ficheiro != FICHEIRO_CONFIGURACAO) {
      snprintf(erro, tamanhoDoErro, "%s não se guarda, e a escrita direta ainda não existe",
               linha.nome);
      return false;
    }
    aGravar[i].linha = &linha;
    aGravar[i].valor = lote.itens[i].semValor ? nullptr : lote.itens[i].valor;
    //  Sem reinício: um dado que só a dona escreve, que já o tem no estado, ou
    //  um de fora cuja dona recebe o aviso (configuracaoAplicarNovos).
    if (!linha.p.semReinicio) reiniciar = true;
    else if (linha.p.escrita != INTERNO &&
             !configuracaoDonaRecebeNovos(lote.itens[i].tarefa->bloco)) {
      reiniciar = true;
    }
  }

  if (!configuracaoGravar(aGravar, lote.numero, erro, tamanhoDoErro)) return false;

  //  Devolve de imediato: o reinício acontece depois da espera mínima, e
  //  quem pediu tem tempo de responder. Sem ele, a dona já tem o valor, ou
  //  aplica-o na passagem seguinte.
  if (reiniciar) pedirReinicio(REINICIO_POR_CONFIGURACAO);
  if (reinicia != nullptr) *reinicia = reiniciar;
  return true;
}
