// ============================================================================
//  armazenamento.h — O contrato da tarefa armazenamento
//
//  O armazenamento é o ÚNICO dono da flash: monta o LittleFS, formata, grava
//  os registos que as agregações entregam, vigia o espaço, e é por ele que
//  toda a gente lê e grava ficheiros.
//
//  A MONTAGEM CORRE NA TAREFA, e não no setup(): uma formatação pode demorar
//  segundos, e enquanto ela corre o ecrã tem de poder dizer "a formatar".
//  Quem precisa da flash espera pela armazenamentoEsperarMontagem(), ou
//  pergunta pela armazenamentoMontagemDecidida() sem esperar.
//
//  AS FUNÇÕES DE FICHEIRO CORREM NA TAREFA DE QUEM CHAMA. Antes da montagem,
//  ou com ela falhada, falham todas sem tocar em nada.
// ============================================================================

#pragma once

#include "comum.h"

//  A MontagemDaFlash, a SituacaoDoArmazenamento, a FamiliaDeRegisto e a
//  EtapaDaEscrita vêm da lista (armazenamento_dados.h).
#define LISTA_DADOS "armazenamento_dados.h"
#define ESTADO      EstadoArmazenamento
#include "gerar_estado.h"

//  Inicia o estado, a fila e a tranca dos ficheiros, e cria a tarefa, que
//  monta a flash. Corre no setup(), depois do configuracaoIniciar(): é a
//  configuracao que sabe se a reposição deste arranque pede a flash formatada.
void armazenamentoIniciar();

//  A fotografia: o estado inteiro, de uma publicação só.
void armazenamentoLer(EstadoArmazenamento& destino);

//  A leitura parcial: a função recebe o estado debaixo da tranca e copia o que
//  lhe interessa, e mais nada.
void armazenamentoConsultar(void (*funcao)(const EstadoArmazenamento& estado, void* contexto),
                            void* contexto);

// ============================================================================
//  A montagem
// ============================================================================

//  A fase de agora, sem esperar.
MontagemDaFlash armazenamentoMontagem();

//  Verdadeiro quando a montagem já tem resultado: montada, montada depois de
//  formatar, ou falhada.
bool armazenamentoMontagemDecidida();

//  Espera, SEM PRAZO, que a montagem tenha resultado, e devolve-o. A tarefa
//  chega sempre a um resultado, e um prazo cortava uma formatação lenta a meio
//  das contas de quem espera.
MontagemDaFlash armazenamentoEsperarMontagem();

//  Verdadeiro se este arranque tinha uma reposição total e a formatação falhou.
//  Só tem significado com a montagem decidida.
bool armazenamentoFormatacaoDaReposicaoFalhou();

//  O "já salvei" que o sistema pergunta antes de reiniciar: a fila de
//  gravação vazia e nenhum registo a meio da escrita. Cada registo escrito já
//  foi fechado, e um fecho é o que o põe a salvo.
bool armazenamentoJaSalvou();

// ============================================================================
//  As funções de ficheiro
// ============================================================================
//  Para ficheiros pequenos, lidos e escritos inteiros, de uma vez: a
//  configuração e a tabela da ERSE. Uma tranca serializa quem as usa.

//  Em bytes; -1 se o ficheiro não existir ou a flash não estiver montada.
int32_t armazenamentoTamanhoDoFicheiro(const char* nome);

//  Falso se não existir, não abrir, ou não couber inteiro na capacidade: meio
//  ficheiro não serve a ninguém.
bool armazenamentoLerFicheiro(const char* nome, uint8_t* destino, size_t capacidade,
                              size_t& lidos);

//  ATÓMICA: escreve num temporário e troca-o pelo ficheiro no fim. Um corte de
//  energia a meio deixa o ficheiro antigo inteiro, ou o novo inteiro.
bool armazenamentoGravarFicheiro(const char* nome, const uint8_t* dados, size_t tamanho);

//  Verdadeiro se, à saída, o ficheiro não existe.
bool armazenamentoApagarFicheiro(const char* nome);

//  Para ficheiros que crescem aos bocados, lidos aos pedaços: os da logs.

//  Acrescenta ao fim, e cria o ficheiro se não existir. Uma abertura, uma
//  escrita e um fecho: o LittleFS só dá os bytes novos como do ficheiro no
//  fecho, e por isso um corte de energia ou uma escrita falhada deixam o
//  ficheiro como estava — nunca meio acrescento.
bool armazenamentoAcrescentarAoFicheiro(const char* nome, const uint8_t* dados, size_t tamanho);

//  Até "capacidade" bytes a partir da posição; o lidos diz quantos vieram, e o
//  tamanho, quanto tem o ficheiro inteiro. Falso se não existir ou não abrir.
bool armazenamentoLerPedaco(const char* nome, uint32_t posicao, uint8_t* destino,
                            size_t capacidade, size_t& lidos, uint32_t& tamanhoDoFicheiro);

//  A pasta, medida agora: até "capacidade" ficheiros da raiz (o quantos diz
//  quantos vieram, o total quantos há) e o espaço. A percentagem livre é em
//  décimas, pela mesma conta do flashLivrePercentagem (7006). Falso sem flash.
struct FicheiroDaFlash {
  char     nome[48];
  uint32_t tamanho;
};

struct EspacoDaFlash {
  uint32_t total;
  uint32_t livre;
  uint16_t livrePercentagem;   // décimas de %
};

bool armazenamentoListarFicheiros(FicheiroDaFlash* destino, uint16_t capacidade, uint16_t& quantos,
                                  uint16_t& total, EspacoDaFlash& espaco);

//  Os ficheiros "/" + prefixo + "-NNNNNN.bin" da raiz: o menor e o maior
//  número, e quantos são. Falso sem flash; com zero ficheiros devolve
//  verdadeiro, com o quantos a zero.
bool armazenamentoProcurarNumerados(const char* prefixo, uint32_t& menor, uint32_t& maior,
                                    uint16_t& quantos);

// ============================================================================
//  Os registos das agregações
// ============================================================================
//  Ficheiros de registos de tamanho fixo, um por intervalo, por família e por
//  mês do UTC. Os valores vão em big-endian, como o contador os dá, e o que
//  não existe vai a REGISTO_SEM_VALOR: a ausência nos ficheiros é 0xFF.

static const uint8_t  NUMERO_DE_FAMILIAS_DE_REGISTO       = 7;
static const uint8_t  TAMANHO_DO_REGISTO_DE_ENERGIA       = 8;    // o A+ e o A− agregados
static const uint8_t  TAMANHO_DO_REGISTO_DE_TRI_ENERGIA   = 24;   // o A+ e o A− das fases 1 a 3
static const int64_t  INTERVALO_DOS_REGISTOS_DE_ENERGIA_S = 300LL;
static const uint32_t REGISTO_SEM_VALOR                   = 0xFFFFFFFFUL;

//  Os da agregacao_eletrica: a tensão em décimas de V, num uint16, como o
//  codec_mundo a dá, e a aparente em 4 B, com a importada, a exportada e a
//  parte do minuto a importar (o formato: motor_eletrico.h). A tensão sem
//  valor é 0xFFFF (REGISTO_SEM_VALOR_16); a aparente, REGISTO_SEM_VALOR.
//    mono-eletrico   1 min   V, S                                         6 B
//    tri-eletrico    1 min   V1, V2, V3, S1, S2, S3                      18 B
//    mono-extremos   5 min   Vmin, Vmax, Smax                             8 B
//    tri-extremos    5 min   Vmin1, Vmax1, Vmin2, Vmax2, Vmin3, Vmax3,
//                            Smax1, Smax2, Smax3, Smax agregado          28 B
static const uint8_t  TAMANHO_DO_REGISTO_MONO_ELETRICO    = 6;
static const uint8_t  TAMANHO_DO_REGISTO_TRI_ELETRICO     = 18;
static const uint8_t  TAMANHO_DO_REGISTO_MONO_EXTREMOS    = 8;
static const uint8_t  TAMANHO_DO_REGISTO_TRI_EXTREMOS     = 28;
static const int64_t  INTERVALO_DOS_REGISTOS_ELETRICOS_S  = 60LL;
static const int64_t  INTERVALO_DOS_REGISTOS_DE_EXTREMOS_S = 300LL;
static const uint16_t REGISTO_SEM_VALOR_16                = 0xFFFFU;

//  O do ambiente, de 15 em 15 min: a média, a mínima e a máxima das leituras
//  de cada quarto de hora. A temperatura vai em décimas de °C mais 32768, num
//  uint16, para o 0xFFFF (+3276,7 °C) nunca ser um valor; a humidade em %
//  inteiros, num uint8, sem valor a 0xFF (REGISTO_SEM_VALOR_8).
//    ambiente   15 min   Tmédia, Tmín, Tmáx, Hmédia, Hmín, Hmáx          9 B
static const uint8_t  TAMANHO_DO_REGISTO_DE_AMBIENTE      = 9;
static const int64_t  INTERVALO_DOS_REGISTOS_DE_AMBIENTE_S = 900LL;
static const uint16_t DESVIO_DA_TEMPERATURA_NO_REGISTO    = 32768U;
static const uint8_t  REGISTO_SEM_VALOR_8                 = 0xFFU;

//  Verdadeiro com a flash montada: há ficheiros de registos para ler e gravar.
//  Falso enquanto a montagem não estiver decidida.
bool armazenamentoGuardaRegistos();

//  Entrega o registo da posição deste UTC — os totalizadores no limite de
//  5 min, as médias do minuto, os extremos dos 5 min —, e não espera: vai
//  para a fila de gravação. Com a fila cheia, sai o registo mais antigo dela. Falso
//  se for recusado — família ou tamanho errados, sem hora, ou sem flash — e o
//  motivo vai para o log.
bool armazenamentoGravarRegisto(FamiliaDeRegisto familia, int64_t utc, const uint8_t* bytes,
                                uint8_t tamanho);

//  Registos seguidos, a partir do limite deste UTC (arredondado para baixo),
//  sem cabeçalho, mesmo que passem de um mês para o seguinte. O que
//  não existe vem a REGISTO_SEM_VALOR. Para no registo do instante atual e na
//  capacidade, e o lidos diz quantos saíram. Falso sem flash, sem hora ou com
//  erro de leitura; neste último, o lidos diz até onde se chegou.
bool armazenamentoLerRegistos(FamiliaDeRegisto familia, int64_t desdeUtc, uint16_t quantos,
                              uint8_t* destino, size_t capacidade, uint16_t& lidos);
