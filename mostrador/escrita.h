// ============================================================================
//  escrita.h — O percurso de uma escrita, igual em todos os canais
//
//  Módulo genérico. Uma escrita chega sempre como um LOTE — um ou mais pares
//  dado → valor —, seja qual for o canal. Para cada par:
//    1. procura-se o dado: pela tarefa e pelo nome, ou pelo número;
//    2. confere-se que o canal de origem está na escrita do dado;
//    3. lê-se o valor e valida-se contra o tipo e a restrição.
//
//  SE QUALQUER PAR FALHAR, O LOTE INTEIRO É REJEITADO, e o erro diz qual foi.
//  Nada é aplicado.
//
//  Os dados com ficheiro gravam-se, e o produto reinicia para os aplicar. O
//  canal só muda o que se confere no passo 2. A exceção são os dados com
//  .semReinicio: os que só a dona escreve (INTERNO) já estão no estado dela,
//  e os de fora chegam-lhe pelo aviso da configuracao (configuracaoAplicarNovos).
//  Um lote só com eles grava sem reiniciar; basta um dos outros para reiniciar.
// ============================================================================

#pragma once

#include "comum.h"

//  Uma gravação inteira cabe num lote, porque um lote aplicado pode reiniciar
//  o produto: partir uma gravação em dois perdia o segundo. Com os do ecrã há
//  perto de 35 parâmetros; cada item custa 136 B (6,5 KB o lote), e o lote
//  vive na PSRAM (escritaNovoLote). Revê-se quando entrarem os do dinheiro.
static const uint8_t NUMERO_MAXIMO_DE_ITENS_POR_LOTE = 48;

struct ItemDeEscrita {
  const RegistoDeTarefa* tarefa;
  const LinhaDado*       linha;
  uint8_t                valor[TAMANHO_MAXIMO_DO_VALOR];
  bool                   semValor;   // sai do ficheiro: volta o valor de fábrica
};

struct LoteDeEscrita {
  ItemDeEscrita itens[NUMERO_MAXIMO_DE_ITENS_POR_LOTE];
  uint8_t       numero;
};

void escritaComecar(LoteDeEscrita& lote);

//  Um lote vazio na PSRAM (na interna, sem PSRAM), já começado. São 6,5 KB:
//  não vai para a pilha de ninguém. nullptr sem memória.
LoteDeEscrita* escritaNovoLote();
void           escritaLibertarLote(LoteDeEscrita* lote);

//  Acrescenta um par ao lote, já identificado, conferido e validado.
//
//  A chave é o número do dado ("4009") ou o nome dele ("nomeDaRede"). O nome
//  só é único dentro da tarefa, e por isso com o nome a tarefa é obrigatória;
//  com o número, se vier, tem de ser a dona.
//
//  O mesmo dado duas vezes no lote fica com o último valor.
bool escritaAcrescentar(LoteDeEscrita& lote, uint8_t canal, const char* tarefa,
                        const char* chave, const char* texto, char* erro, size_t tamanhoDoErro);

//  O mesmo, com o valor em JSON, na forma dos ficheiros e da API: os números
//  na escala do campo (235 num dado com 1 casa é 23.5), e as opções pelo
//  texto. A chave é o número do dado.
//
//  O TEXTO_OFUSCADO num dado que o canal ofusca quer dizer "mantém o que está
//  gravado": não entra no lote, e devolve verdadeiro. Assim o que se leu pela
//  API, ou de um ficheiro descarregado, pode voltar sem trocar uma
//  palavra-passe por oito asteriscos.
bool escritaAcrescentarJson(LoteDeEscrita& lote, uint8_t canal, const char* chave,
                            JsonVariantConst valor, char* erro, size_t tamanhoDoErro);

//  O dado sai do ficheiro: no arranque seguinte fica com o valor inicial da
//  linha (o de fábrica, ou sem valor). A mesma identificação e o mesmo canal
//  que o escritaAcrescentar.
bool escritaAcrescentarSemValor(LoteDeEscrita& lote, uint8_t canal, const char* tarefa,
                                const char* chave, char* erro, size_t tamanhoDoErro);

//  Aplica o lote inteiro. Verdadeiro: gravado, e o reinício está pedido; num
//  lote só com dados .semReinicio (e donas avisadas), gravado e sem reinício.
//  Em reinicia, se não é nulo, diz qual dos dois.
bool escritaAplicar(const LoteDeEscrita& lote, char* erro, size_t tamanhoDoErro,
                    bool* reinicia = nullptr);
