// ============================================================================
//  configuracao.h — O contrato da tarefa configuracao
//
//  A configuracao é a PERSISTÊNCIA DOS PARÂMETROS. Não tem parâmetros seus:
//  cada parâmetro é um dado da tarefa dona, com .ficheiro na linha. É ela quem
//  lê e grava o ficheiro de configuração, e quem executa as reposições.
//
//  NO FICHEIRO, A CHAVE É O NÚMERO do dado: mudar o nome ou o rótulo não
//  estraga o que está gravado. Uma opção guarda-se pelo texto.
//
//      {"4009": "Casa", "4026": "pela_sta"}
// ============================================================================

#pragma once

#include "comum.h"
#include "rotas.h"

//  Colhe a marca da reposição deste arranque e cria a tarefa. Corre no
//  setup(), antes do armazenamentoIniciar(), cuja tarefa precisa de saber se
//  formata.
void configuracaoIniciar();

//  O âmbito da reposição colhido neste arranque. Não muda depois.
AmbitoDeReposicao configuracaoAmbitoDoArranque();

//  NA TAREFA DA DONA, no arranque dela: espera que o ficheiro esteja lido, e
//  escreve no estado de trabalho os valores gravados dos dados da tarefa com
//  .ficheiro = FICHEIRO_CONFIGURACAO. É a dona que escreve nos seus dados; a
//  configuracao só empresta o código.
//
//  Um valor que a restrição recusa fica com o valor inicial, e diz-se no log.
//  Devolve quantos foram recusados.
//
//  Uma dona não usa parâmetros gravados antes disto devolver.
uint16_t configuracaoCarregar(const RegistoDeTarefa& tarefa, void* estado);

//  NA TAREFA DA DONA, no ciclo dela: os parâmetros com .semReinicio que se
//  escrevem de fora e foram gravados desde a última chamada passam do
//  ficheiro (em memória) para o estado de trabalho, um gravado sem valor
//  volta ao valor inicial da linha. Verdadeiro quando aplicou alguma coisa: a
//  dona refaz o que depende deles. Sem gravações novas, custa uma comparação.
//
//  A primeira chamada inscreve a dona: daí em diante, uma escrita só com
//  esses parâmetros não reinicia o produto. Uma dona que nunca a chama
//  recebe-os pelo reinício, como os outros.
//
//  acordar: a dona dorme à espera de uma notificação (ulTaskNotifyTake), e
//  cada gravação dos parâmetros dela acorda-a com um xTaskNotifyGive. Só numa
//  dona cujas notificações querem dizer "acorda e olha"; as outras olham na
//  passagem seguinte da sua cadência.
bool configuracaoAplicarNovos(const RegistoDeTarefa& tarefa, void* estado, bool acordar = false);

//  Se a dona deste bloco já está inscrita na configuracaoAplicarNovos.
bool configuracaoDonaRecebeNovos(uint16_t bloco);

//  Um valor a gravar: a linha do dado e os bytes do campo, já validados.
struct ValorAGravar {
  const LinhaDado* linha;
  const uint8_t*   valor;   // nullptr: sai do ficheiro, e volta o valor de fábrica
};

//  Grava os valores no ficheiro, todos ou nenhum. NÃO reinicia: é quem pede
//  que o faz, depois de responder.
bool configuracaoGravar(const ValorAGravar* valores, uint8_t quantos, char* erro,
                        size_t tamanhoDoErro);

//  Marca a reposição e pede o reinício. A reposição executa-se no arranque
//  seguinte, antes de alguém usar os ficheiros.
void configuracaoRepor(AmbitoDeReposicao ambito);

//  O ficheiro de configuração com este nome (o /configuracao.json, ou um que
//  nasça dele), para o /api/descarregar: no mesmo formato, com os dados que o
//  canal ofusca a TEXTO_OFUSCADO, como os mostra a consola. Um ficheiro que não
//  se leia como JSON não se pode ofuscar, e não sai.
void configuracaoDescarregar(const char* nome, uint8_t canal, RespostaDaRota& resposta);

//  "rede", "configuracao", "total": os mesmos nomes que a consola aceita.
const char* configuracaoNomeDoAmbito(uint8_t ambito);
