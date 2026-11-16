// ============================================================================
//  valores.h — Os valores dos dados: ler, validar, escrever e formatar
//
//  Módulo genérico: trabalha só sobre a linha da tabela descritiva e sobre os
//  bytes do campo. Não conhece tarefa nenhuma.
//
//  Um valor anda em três formas:
//    no estado    os bytes do campo, tal como a estrutura os tem;
//    em texto     o que a consola escreve e lê ("Casa", "Sim", "-59");
//    em JSON      o que os ficheiros guardam e a API servirá.
//
//  FORMATAR NÃO É CALCULAR: a forma escrita de um valor sai só da linha
//  (unidade, decimais, opções, hexadecimal). Nada se calcula ao mostrar.
// ============================================================================

#pragma once

#include "comum.h"

// --- formatação partilhada ---------------------------------------------------

//  UMA duração legível escreve-se de UMA maneira em todo o produto:
//      ±dddd:hh:mm:ss.mmm
//  O sinal sai sempre: um prazo pode já ter passado, e com o sinal as colunas
//  alinham. Recebe milissegundos; a medida do destino é LARGURA_DA_DURACAO.
void formatarDuracao(int64_t duracaoEmMs, char* destino, size_t tamanho);

//  Um valor de tempo na forma pedida (FormaDoTempo, no comum.h). Na IDADE, o
//  sinal decide: "há x" se o instante já passou, "daqui a x" se não chegou.
//  A medida do destino é TAMANHO_DO_TEXTO_DE_UM_VALOR, e chega sempre.
void formatarTempo(FormaDoTempo forma, int64_t valor, char* destino, size_t tamanho);

//  Um inteiro com as casas decimais e a unidade: 2301, 1 casa e "V" escreve-se
//  "230.1 V". O sinal só sai quando é negativo; sem unidade, sem espaço.
void formatarValorEscalado(int64_t valor, uint8_t casas, const char* unidade,
                           char* destino, size_t tamanho);

//  Quantos carateres tem um texto em UTF-8 — não bytes: "ç" é um. É o que
//  conta para alinhar colunas.
size_t carateresDoTexto(const char* texto);

// --- os bytes do campo -------------------------------------------------------

int64_t valorLerInteiro(const LinhaDado& linha, const void* campo, uint16_t elemento);
void    valorEscreverInteiro(const LinhaDado& linha, void* campo, uint16_t elemento,
                             int64_t valor);

// --- validação ---------------------------------------------------------------

//  Confere um valor já no campo contra o tipo e a restrição da linha. Com a
//  recusa, escreve no erro a razão, com o nome do dado.
bool valorAceite(const LinhaDado& linha, const void* campo, char* erro, size_t tamanhoDoErro);

// --- de e para texto ---------------------------------------------------------

//  Lê o texto para o destino, que tem o tamanho do campo, e valida-o. Com a
//  recusa, o destino fica como estava e o erro diz porquê.
//
//    booleano   sim, não, nao, 1, 0, true, false
//    inteiro    com as casas da linha: "23.5" num dado com 1 casa é 235;
//               numa lista, os elementos separam-se por "," ou ":", e em
//               hexadecimal se a linha o pedir ("cc:ba:bd:83:c8:99")
//    texto      tal como vem
//    opção      o texto da opção ("pela_sta") ou o valor ("0")
bool valorDeTexto(const LinhaDado& linha, const char* texto, void* destino, char* erro,
                  size_t tamanhoDoErro);

// --- a porta única: o que sai em cada canal -----------------------------------
//
//  TUDO O QUE MOSTRA UM VALOR PARA FORA DO FIRMWARE PERGUNTA AQUI, e só aqui se
//  decide: um dado que o canal não lê não sai; um ofuscado sai a
//  TEXTO_OFUSCADO, em qualquer canal; o resto sai às claras. Por isso não há
//  função pública que dê o valor às claras sem um canal: o valor como texto só
//  existe por dentro do valorFormatarNoCanal, e o de JSON sem canal é só para
//  gravar o ficheiro (valorParaJsonDoFicheiro).
enum SaidaNoCanal : uint8_t { SAIDA_NENHUMA = 0, SAIDA_OFUSCADA = 1, SAIDA_AS_CLARAS = 2 };
SaidaNoCanal valorSaidaNoCanal(const LinhaDado& linha, uint8_t canal);

//  O valor como se lê, sem o "—" da ausência, que é de quem mostra, pela
//  porta: ofuscado sai TEXTO_OFUSCADO (ou nada, num texto vazio, para se ver
//  que não está definido), e num canal que não o lê sai vazio.
void valorFormatarNoCanal(const LinhaDado& linha, const void* campo, uint8_t canal, char* destino,
                          size_t tamanho);

// --- de e para JSON ----------------------------------------------------------

//  Como o de texto, a partir de um valor JSON: booleano, número, texto, ou uma
//  lista para os dados com mais do que um elemento.
bool valorDeJson(const LinhaDado& linha, JsonVariantConst valor, void* destino, char* erro,
                 size_t tamanhoDoErro);

//  O valor como se guarda NO FICHEIRO, às claras: só para a gravação da
//  configuração. A opção vai pelo texto, para o ficheiro continuar válido se
//  as opções forem reordenadas. Para fora, o valorParaJsonNoCanal.
void valorParaJsonDoFicheiro(const LinhaDado& linha, const void* campo, JsonVariant destino);

//  O mesmo, pela porta, com a regra do valorFormatarNoCanal; num canal que
//  não o lê, sai null. É o que a API escreve.
void valorParaJsonNoCanal(const LinhaDado& linha, const void* campo, uint8_t canal, JsonVariant destino);
