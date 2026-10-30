// ============================================================================
//  logs.ino — Registo de eventos
//
//  PAPEL
//    A primeira a nascer é a única que não pode esperar por condição nenhuma,
//    porque as falhas do arranque têm de ter para onde ir.
//
//  ENTRADA
//    Mensagens por entrega assíncrona SEM RETORNO: quem escreve entrega e
//    continua, sem bloquear e sem voltar lá. Não há resultado para ir colher,
//    portanto não há caixa de pedidos — é só uma fila.
//    Se a fila estiver cheia, a mensagem é descartada e conta-se o descarte.
//    Uma tarefa presa à espera de gravar um log é pior do que um log perdido.
//
//  SAÍDA
//    Não publica estado E NÃO ESCREVE NA SÉRIE. Guarda no anel, e do anel
//    passa aos ficheiros dos logs, na flash. Quem imprime é a rota dos logs,
//    quando alguém a pede — o utilizador é que decide quando quer ver, e a
//    porta série não é enchida sem se pedir. É também isto que garante que a
//    consola nunca apanha uma linha de log a cair no meio de uma tabela que
//    estava a escrever.
//
//  LÊ
//    estado_tempo, pela relogioUtcDe, para carimbar com UTC quando já for
//    fidedigno. Ao mostrar, a data passa a hora legal pelas funções de
//    formatação do relogio.
//    estado_armazenamento, só até a montagem da flash estar decidida.
//    o anúncio da reiniciar, para gravar antes de o produto cair.
//
//  TRADUÇÃO DOS VALORES
//    Não sabe o que nenhum valor significa. Cada dono regista no seu xxxCriar()
//    um tradutor por código, e esta tarefa só o guarda e o chama quando formata
//    a linha. O tradutor corre na tarefa de quem pede a lista, nunca nesta, e a
//    mensagem guardada continua a ser só o número: a fila, o anel e os
//    ficheiros guardam o número, e o texto faz-se ao ler.
//
//  FILTRAGEM
//    É INTERIOR. Repetições e insistências resolvem-se aqui, não em quem
//    escreve — uma tarefa a insistir contra uma Base em baixo não enche o
//    registo. É isto que mantém a tarefa rápida a processar.
//
//  CADÊNCIA
//    Dorme na fila. Com mensagens à espera, o xQueueReceive devolve de imediato
//    e a tarefa drena à velocidade máxima; só quando a fila esvazia é que
//    adormece até um segundo. Nunca há espera ativa e nunca se prende ninguém.
//
//  ---------------------------------------------------------------------------
//  OS FICHEIROS
//  ---------------------------------------------------------------------------
//  O anel vive em RAM e perde-se no reinício e no corte de energia. Por isso o
//  que entra nele passa depois aos ficheiros "/logs-NNNNNN.bin", pelas funções
//  de ficheiro do armazenamento, que é o dono da flash. O conteúdo e a rotação
//  são daqui.
//
//  RODAM SÓ POR TAMANHO. São dezasseis de dezasseis quilobytes, e quando nasce
//  o décimo sétimo sai o mais antigo: o espaço dos logs tem um teto, e nunca
//  rouba à energia nem à reserva. Não rodam por dia, porque sem hora não há
//  dia; nem por sessão, porque num ciclo de reinícios a rotação deitava fora a
//  sessão onde tudo começou. A sessão vai dentro de cada registo.
//
//  A SESSÃO é o número do arranque, contado nos próprios ficheiros: a do último
//  registo gravado, mais um. Sobrevive à falta de energia, que é o que o
//  contador de arranques da memória RTC não faz.
//
//  GRAVA-SE AOS LOTES, num acrescento só, porque o que gasta a flash é cada
//  fecho, e não os bytes que ele leva. A FALHA e o EVENTO gravam logo, levando
//  atrás tudo o que estava pendente — é nessas linhas de antes que costuma
//  estar a explicação. O resto grava-se de cinco em cinco minutos, e antes de
//  o produto reiniciar.
//
//  AS REPETIÇÕES colapsam no anel reescrevendo a última entrada, e num ficheiro
//  em que só se acrescenta não se reescreve. Uma entrada já gravada que ganhe
//  repetições volta a acrescentar-se, com a marca de atualização; quem lê de
//  trás para a frente salta a anterior a uma marcada, e vê o mesmo que o anel
//  mostrava.
//
//  O FORMATO, big-endian, à mão — nunca o memcpy da estrutura, que tem
//  enchimento e depende do compilador:
//
//    cabeçalho, 16 B   assinatura "LG" 2 · versão do formato 1 · tamanho do
//                      registo 1 · número do ficheiro 4 · reserva 8 a zero
//    registo, 32 B     millis 8 · utc 8 · valor 4 · código 2 · repetições 2 ·
//                      nível 1 · sessão 4 · marcas 1 · reserva 2 a zero
//
//  Um ficheiro cujo cabeçalho não bata não se lê nem se toca; a rotação leva-o.
// ============================================================================

#include <esp_heap_caps.h>

#include "tipos.h"

static TaskHandle_t logsHandle = nullptr;

//  A fila leva 64 e não 32: o que causa descartes não é a tarefa ser lenta, é
//  uma rajada trazer mais mensagens do que os lugares disponíveis antes de a
//  tarefa ser escalonada.
//
//  A mensagem ocupa 32 B: dois tempos de 64 bits e os campos curtos atrás. São
//  2 KB na fila e 4 KB no anel — mais do que era preciso, e é o preço de todo o
//  tempo do produto ter um tipo só.
static const uint8_t  LOGS_ENTRADAS_DA_FILA = 64;
static const uint16_t LOGS_ENTRADAS_DO_ANEL = 128;

//  Quanto tempo pode passar entre duas ocorrências iguais para ainda serem a
//  mesma coisa. Dez minutos, porque uma religação de rede que insista de minuto
//  a minuto tem de colapsar numa entrada só — com sessenta segundos nunca
//  juntava nada.
//
//  Passar isto a parâmetro de configuração é uma linha na tabela descritora do
//  configuracao.ino, no dia em que fizer falta mexer-lhe sem recompilar.
static const int64_t LOGS_JANELA_DE_COLAPSO_MS = 10LL * 60LL * 1000LL;

//  Quanto tempo se dorme quando a fila está vazia. É também a cadência com que
//  se verifica se houve descartes e se é altura de gravar.
static const int64_t LOGS_ESPERA_NA_FILA_MS = 1000;

//  A coluna da tradução tem largura fixa só quando há repetições a escrever à
//  direita dela; sem repetições a linha acaba no texto. O buffer é maior do que
//  a coluna: uma tradução comprida empurra o "(xN)", mas não se corta.
static const uint8_t LOGS_LARGURA_DA_TRADUCAO = 36;
static const uint8_t LOGS_TAMANHO_DA_TRADUCAO = 64;

// --- os ficheiros -----------------------------------------------------------

//  Dezasseis de dezasseis quilobytes: 256 KB ao todo, cerca de oito mil
//  entradas. Cada rotação perde um dezasseis avos do histórico de cada vez.
static const uint16_t LOGS_REGISTOS_POR_FICHEIRO = 512;
static const uint8_t  LOGS_NUMERO_DE_FICHEIROS   = 16;

static const uint8_t  LOGS_TAMANHO_DO_REGISTO    = 32;
static const uint8_t  LOGS_TAMANHO_DO_CABECALHO  = 16;
static const uint16_t LOGS_ASSINATURA            = 0x4C47;   // "LG"
static const uint8_t  LOGS_VERSAO_DO_FORMATO     = 1;

//  As marcas do registo. Uma só, hoje: este registo substitui o anterior.
static const uint8_t  LOGS_MARCA_ATUALIZACAO     = 0x01;

//  "/logs-000001.bin" são dezasseis caracteres.
static const uint8_t  LOGS_TAMANHO_DO_NOME       = 24;

//  A cadência normal das gravações. Com o pior caso dos imediatos à parte, dá
//  no máximo 288 fechos por dia — uma ordem de grandeza abaixo dos dados.
static const int64_t  LOGS_INTERVALO_NORMAL_MS   = 5LL * 60LL * 1000LL;

//  O mínimo entre duas gravações imediatas. Nenhum caso real chega lá; só
//  trava uma avalanche de FALHAs diferentes umas das outras.
static const int64_t  LOGS_INTERVALO_MINIMO_IMEDIATO_MS = 1000;

//  Uma FALHA costuma vir no meio de uma rajada, e as linhas que vêm logo a
//  seguir também interessam. Grava-se quando a fila esvazia, ou ao fim disto.
static const int64_t  LOGS_ESPERA_PELA_RAJADA_MS = 1000;

//  Quantos registos se leem de cada vez, de trás para a frente, ao percorrer o
//  histórico. Vivem na pilha de quem pede: 512 B.
static const uint8_t  LOGS_REGISTOS_POR_LEITURA  = 16;

static_assert(LOGS_TAMANHO_DO_REGISTO == 32, "o registo dos logs tem 32 B");
static_assert(LOGS_TAMANHO_DO_CABECALHO <= LOGS_TAMANHO_DO_REGISTO,
              "o cabeçalho tem de caber por cima de um registo já escrito");

// ---------------------------------------------------------------------------
//  Privado
// ---------------------------------------------------------------------------

static QueueHandle_t     logsFila   = nullptr;
static SemaphoreHandle_t logsTranca = nullptr;

static MensagemDeLog logsAnel[LOGS_ENTRADAS_DO_ANEL];
static uint16_t      logsProximaPosicao      = 0;
static uint32_t      logsTotalRegistado      = 0;
static uint32_t      logsTotalDescartado     = 0;
static uint32_t      logsDescartesJaAvisados = 0;

//  Um tradutor por código, indexado pelo próprio código. Zeros à partida, que é
//  "sem tradutor".
//
//  Escreve-se no setup(), pelos xxxCriar() dos donos, e lê-se na tarefa de quem
//  formata. Como a consola nasce antes de algumas tarefas, pode haver leitura e
//  escrita ao mesmo tempo: cada lugar é um ponteiro de 32 bits, lido e escrito
//  com as operações atómicas do compilador, e um leitor vê o tradutor ou não o
//  vê — nunca metade.
static TradutorDeValorDeLog logsTradutores[LIMITE_DOS_CODIGOS_DE_LOG];
static uint32_t             logsTradutoresRegistados = 0;
static uint32_t             logsTradutoresRecusados  = 0;

// --- o que liga o anel aos ficheiros ----------------------------------------
//  Escrito pela tarefa, lido por quem percorre o histórico e por quem mostra:
//  passa todo pela logsTranca, e lê-se sempre junto, num retrato só.
//
//  As entradas do anel contam-se pelo total: a entrada k vive em
//  logsAnel[k % LOGS_ENTRADAS_DO_ANEL] enquanto o total não passar dela mais
//  de LOGS_ENTRADAS_DO_ANEL. As que estão abaixo de logsGravadas já estão nos
//  ficheiros.
static uint32_t logsSessao                    = 0;   // 0 = ainda não se sabe
static uint32_t logsFicheiroAtual             = 0;   // 0 = nenhum
static uint16_t logsRegistosNoAtual           = 0;
static uint32_t logsMenorFicheiro             = 0;   // 0 = nenhum
static uint32_t logsGravadas                  = 0;
static uint16_t logsRepeticoesDaUltimaGravada = 0;
static int64_t  logsUltimaGravacaoEmMs        = 0;   // 0 = nenhuma

//  Escritos só pela tarefa. Lidos de fora sem tranca: são bool, e só passam de
//  falso a verdadeiro uma vez.
static volatile bool logsFlashDecidida = false;
static volatile bool logsComFlash      = false;

//  Só da tarefa.
static bool     logsGravacaoImediataPedida = false;
static int64_t  logsPedidoImediatoEmMs     = 0;
static int64_t  logsUltimaTentativaEmMs    = 0;
static int64_t  logsProximaGravacaoEmMs    = 0;
static bool     logsMudarDeFicheiro        = false;   // depois de uma falha

//  O lote: o cabeçalho, a atualização e o anel inteiro. Em PSRAM.
static uint8_t* logsLote = nullptr;
static const size_t LOGS_TAMANHO_DO_LOTE =
    LOGS_TAMANHO_DO_CABECALHO + (size_t)(LOGS_ENTRADAS_DO_ANEL + 1) * LOGS_TAMANHO_DO_REGISTO;

//  Contadores desde o arranque, lidos por quem mostra.
static uint32_t logsGravacoesFeitas     = 0;
static uint32_t logsGravacoesFalhadas   = 0;
static uint32_t logsEntradasNaoGravadas = 0;

// ---------------------------------------------------------------------------
//  Contrato assíncrono — entrega sem retorno
// ---------------------------------------------------------------------------

// Entrega e devolve de imediato. Nunca bloqueia, em circunstância nenhuma.
//
// Corre na tarefa de QUEM CHAMA, não nesta. É por isso que o contador de
// descartes é atómico: duas tarefas a descartar ao mesmo tempo fariam um
// ler-somar-escrever em cima uma da outra e perdia-se contagem.
void registarLog(NivelDeLog nivel, uint16_t codigo, int32_t valor) {
  if (logsFila == nullptr) return;

  MensagemDeLog mensagem;
  mensagem.millisDoEvento = agoraEmMs();
  mensagem.utcDoEvento    = 0;   // preenchido pela tarefa, que lê o estado_tempo
  mensagem.valor          = valor;
  mensagem.sessao         = 0;   // idem, quando a souber
  mensagem.codigo         = codigo;
  mensagem.repeticoes     = 0;
  mensagem.nivel          = nivel;

  if (xQueueSend(logsFila, &mensagem, 0) != pdTRUE) {
    __atomic_fetch_add(&logsTotalDescartado, 1u, __ATOMIC_RELAXED);
  }
}

// ---------------------------------------------------------------------------
//  Leitura do anel — para a rota dos logs e para a consola
// ---------------------------------------------------------------------------

// Posição 0 é a mais recente. Falso se estiver fora do que existe.
bool logsObterEntrada(uint16_t posicao, MensagemDeLog& destino) {
  bool obteve = false;
  if (logsTranca == nullptr) return false;
  if (xSemaphoreTake(logsTranca, portMAX_DELAY) != pdTRUE) return false;

  uint16_t disponiveis = (logsTotalRegistado < LOGS_ENTRADAS_DO_ANEL)
                             ? (uint16_t)logsTotalRegistado
                             : LOGS_ENTRADAS_DO_ANEL;
  if (posicao < disponiveis) {
    uint16_t indice = (uint16_t)((logsProximaPosicao + LOGS_ENTRADAS_DO_ANEL - 1 -
                                  posicao) % LOGS_ENTRADAS_DO_ANEL);
    destino = logsAnel[indice];
    obteve  = true;
  }
  xSemaphoreGive(logsTranca);
  return obteve;
}

uint16_t logsQuantasNoAnel() {
  uint32_t total = logsTotalRegistado;
  return (total < LOGS_ENTRADAS_DO_ANEL) ? (uint16_t)total : LOGS_ENTRADAS_DO_ANEL;
}

uint32_t logsTotalDeMensagens()    { return logsTotalRegistado; }
uint32_t logsTotalDeDescartes()    {
  return __atomic_load_n(&logsTotalDescartado, __ATOMIC_RELAXED);
}

// ---------------------------------------------------------------------------
//  Tradutores — o que a logs aceita dos donos dos códigos
// ---------------------------------------------------------------------------

//  Chama-se no xxxCriar() de quem regista o código, antes de criar a tarefa.
//  Falso quando não ficou: código fora do limite, tradutor nulo, ou o código
//  já tinha dono. Ganha o primeiro — um segundo dono para o mesmo código é
//  engano, e conta-se no diagnóstico para se ver.
bool logsRegistarTradutor(uint16_t codigo, TradutorDeValorDeLog tradutor) {
  if (codigo >= LIMITE_DOS_CODIGOS_DE_LOG || tradutor == nullptr) {
    __atomic_fetch_add(&logsTradutoresRecusados, 1u, __ATOMIC_RELAXED);
    return false;
  }

  TradutorDeValorDeLog esperado = nullptr;
  if (!__atomic_compare_exchange_n(&logsTradutores[codigo], &esperado, tradutor,
                                   false, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {
    __atomic_fetch_add(&logsTradutoresRecusados, 1u, __ATOMIC_RELAXED);
    return false;
  }
  __atomic_fetch_add(&logsTradutoresRegistados, 1u, __ATOMIC_RELAXED);
  return true;
}

static TradutorDeValorDeLog logsTradutorDe(uint16_t codigo) {
  if (codigo >= LIMITE_DOS_CODIGOS_DE_LOG) return nullptr;
  return __atomic_load_n(&logsTradutores[codigo], __ATOMIC_ACQUIRE);
}

// ---------------------------------------------------------------------------
//  Nomes
// ---------------------------------------------------------------------------
//  A tabela vive no vocabulario.h, ao lado dos números. Aqui só se procura.
//  Devolve nullptr quando o código não está na tabela — quem formata escreve o
//  número e a linha continua útil.

const char* logsNomeDoCodigo(uint16_t codigo) {
  for (uint8_t i = 0; i < NUMERO_DE_NOMES_DE_CODIGOS_DE_LOG; i++) {
    if (NOMES_DOS_CODIGOS_DE_LOG[i].codigo == codigo) {
      return NOMES_DOS_CODIGOS_DE_LOG[i].nome;
    }
  }
  return nullptr;
}

const char* logsNomeDoNivel(NivelDeLog nivel) {
  switch (nivel) {
    case LOG_DETALHE: return "DETALHE";
    case LOG_NOTA:    return "NOTA";
    case LOG_AVISO:   return "AVISO";
    case LOG_FALHA:   return "FALHA";
    case LOG_EVENTO:  return "EVENTO";
  }
  return "?";
}

// ---------------------------------------------------------------------------
//  Formatação da linha
// ---------------------------------------------------------------------------
//  Sai em DUAS PARTES porque o Escritor só sabe escrever pares nome->valor: os
//  tempos são o nome, o resto é o valor. Quem chama não precisa de saber disso;
//  entrega dois buffers e recebe as duas metades já alinhadas.
//
//  A DATA SAI EM HORA LEGAL, COM O DESVIO, pela relogioFormatarIsoLegal — a
//  conversão é do relogio, como todas. É a hora que quem lê a lista tem no
//  relógio da parede, e o desvio desambigua a hora repetida de outubro: a
//  primeira 01:30 sai com "+01:00", a segunda com "+00:00". Guarda-se sempre o
//  UTC; a hora legal faz-se ao mostrar, e vale para qualquer sessão antiga.
//
//  Sem a região ainda conhecida a conversão não se faz, e a data sai em UTC,
//  marcada com o "Z". Nunca sai uma hora sem dizer de que espécie é.
//
//  AS DUAS COLUNAS DE TEMPO TÊM LARGURA FIXA, exista ou não hora fidedigna. Sem
//  UTC a coluna sai vazia mas ocupa o mesmo, e a lista continua a ler-se por
//  colunas:
//
//    [2026-08-27T17:39:45+01:00] [+0000:00:00:12.345] NOTA    base encontrada         4164  varrimento da sub-rede, .164
//    [2026-08-27T16:39:40Z     ] [+0000:00:00:10.012] NOTA    rede ligada              -82  -82 dBm
//    [                         ] [+0000:00:00:09.102] NOTA    ap no ar                  11  canal 11                              (x4)
//
//  Os tempos ocupam LARGURA_DOS_TEMPOS_DO_LOG, e é com ela que a consola lhes
//  dá coluna. Quem chama dá aos tempos um buffer de TAMANHO_DOS_TEMPOS_DO_LOG
//  e ao texto um de TAMANHO_DO_TEXTO_DO_LOG, todos do vocabulario.h.
//
//  DEPOIS DO NÚMERO CRU VEM O VALOR TRADUZIDO, pelo tradutor que o dono do
//  código registou. O cru fica sempre: é o que se compara com o código, e é o
//  que sobra quando não há tradutor. A coluna da tradução só leva largura fixa
//  quando há repetições à direita; sem elas a linha acaba no texto.
//
//  O sinal da segunda coluna é escrito pelo formatarDuracao, como em todas as
//  durações do produto. Aqui é sempre "+": um evento acontece depois do
//  arranque. Um "-" nesta coluna é avaria, e é para isso que ele se vê.
//
//  A SESSÃO NÃO SE MOSTRA. No histórico, a mudança de sessão vê-se pela coluna
//  dos milissegundos, que recomeça perto de zero, e pela linha do arranque.
//
//  A coluna da data não leva milissegundos e isso é de propósito: o estado_tempo
//  guarda o UTC em SEGUNDOS, e o instante exato dentro do segundo a que o
//  carimbo corresponde não se sabe. Inventar três dígitos ali era dar precisão
//  que não existe. Os milissegundos verdadeiros estão na outra coluna.
void logsFormatarMensagem(const MensagemDeLog& mensagem,
                          char* tempos, size_t tamanhoDosTempos,
                          char* texto,  size_t tamanhoDoTexto) {
  if (tempos != nullptr && tamanhoDosTempos > 0) {
    //  A hora legal com o desvio tem LARGURA_DA_HORA_LEGAL caracteres; a UTC com
    //  o "Z" tem menos, e completa-se com espaços até à mesma largura.
    char data[TAMANHO_DO_TEXTO_DA_GRANDEZA];
    data[0] = '\0';
    if (mensagem.utcDoEvento != 0 &&
        !relogioFormatarIsoLegal(mensagem.utcDoEvento, data, sizeof(data))) {
      relogioFormatarIsoUtc(mensagem.utcDoEvento, data, sizeof(data));
    }

    char duracao[LARGURA_DA_DURACAO];
    formatarDuracao(mensagem.millisDoEvento, duracao, sizeof(duracao));

    snprintf(tempos, tamanhoDosTempos, "[%-*s] [%s]", (int)LARGURA_DA_HORA_LEGAL, data,
             duracao);
  }

  if (texto != nullptr && tamanhoDoTexto > 0) {
    const char* nome = logsNomeDoCodigo(mensagem.codigo);
    char        nomeOuNumero[LARGURA_DO_NOME_DO_CODIGO_DE_LOG + 1];
    if (nome == nullptr) {
      snprintf(nomeOuNumero, sizeof(nomeOuNumero), "codigo %u",
               (unsigned)mensagem.codigo);
      nome = nomeOuNumero;
    }

    // repeticoes conta as ocorrências ADICIONAIS: mostra-se o total.
    char vezes[12];
    if (mensagem.repeticoes > 0) {
      snprintf(vezes, sizeof(vezes), "  (x%u)",
               (unsigned)mensagem.repeticoes + 1u);
    } else {
      vezes[0] = '\0';
    }

    //  O tradutor é do dono do código e corre aqui, na tarefa de quem pediu a
    //  lista. Sem tradutor, ou com tradução vazia, sai só o número.
    char traducao[LOGS_TAMANHO_DA_TRADUCAO];
    traducao[0] = '\0';
    const TradutorDeValorDeLog tradutor = logsTradutorDe(mensagem.codigo);
    if (tradutor != nullptr) {
      tradutor(mensagem.valor, traducao, sizeof(traducao));
      traducao[sizeof(traducao) - 1] = '\0';   // um tradutor descuidado não rebenta isto
    }

    if (vezes[0] != '\0') {
      snprintf(texto, tamanhoDoTexto, "%-7s %-*s %11ld  %-*s%s",
               logsNomeDoNivel(mensagem.nivel),
               (int)LARGURA_DO_NOME_DO_CODIGO_DE_LOG, nome,
               (long)mensagem.valor,
               (int)LOGS_LARGURA_DA_TRADUCAO, traducao,
               vezes);
    } else if (traducao[0] != '\0') {
      snprintf(texto, tamanhoDoTexto, "%-7s %-*s %11ld  %s",
               logsNomeDoNivel(mensagem.nivel),
               (int)LARGURA_DO_NOME_DO_CODIGO_DE_LOG, nome,
               (long)mensagem.valor,
               traducao);
    } else {
      snprintf(texto, tamanhoDoTexto, "%-7s %-*s %11ld",
               logsNomeDoNivel(mensagem.nivel),
               (int)LARGURA_DO_NOME_DO_CODIGO_DE_LOG, nome,
               (long)mensagem.valor);
    }
  }
}

// ---------------------------------------------------------------------------
//  Funções internas
// ---------------------------------------------------------------------------

//  O UTC do momento em que o evento ACONTECEU, e não daquele em que a tarefa o
//  processou. O estado_tempo traz o millis a que o seu UTC corresponde, e é
//  isso que permite recuar a diferença. Sem relógio fidedigno fica a zero, e
//  fica a zero PARA SEMPRE — quando a hora chegar, não se volta atrás a
//  carimbar o que já lá está. Uma entrada antiga não sabe se aconteceu há três
//  segundos ou há três horas, e inventar uma hora é pior do que não ter nenhuma.
//
//  NÃO É static: a reiniciar carimba as marcas de água da memória por aqui, e
//  assim as duas dizem o mesmo da mesma maneira.
//
//  A CONTA É DA relogioUtcDe, que é quem faz todas as conversões de horas. Ela
//  divide por defeito — um evento anterior ao carimbo fica no segundo certo, e
//  não um segundo à frente como saía com a divisão do C — e protege-se sozinha
//  quando é chamada antes de o relogioCriar() existir: lê o estado com "= {}" e
//  devolve zero. Esta tarefa nasce primeiro, portanto isso acontece mesmo.
//
//  Fica aqui só a regra dos logs: um UTC que não seja positivo não é data.
int64_t logsUtcDoEvento(int64_t millisDoEvento) {
  const int64_t instante = relogioUtcDe(millisDoEvento);
  return (instante > 0) ? instante : 0;
}

//  Guarda no anel, colapsando repetições. É o ÚNICO sítio que escreve no anel,
//  e corre sempre na tarefa logs.
//
//  O colapso é entre mensagens CONSECUTIVAS, à maneira do syslog. Se entre duas
//  iguais entrar uma diferente, a série quebra e nasce entrada nova. Colapsar
//  contra entradas mais atrás obrigaria a mexer numa entrada já enterrada no
//  anel e a data dela ficava fora de ordem cronológica, o que é pior de ler do
//  que a repetição. Como as tarefas já só registam transições, o caso é raro.
//
//  A entrada fica com a data da ÚLTIMA ocorrência: o que se quer saber é se
//  aquilo ainda está a acontecer agora, não quando começou.
//
//  Uma FALHA ou um EVENTO pedem gravação imediata — mas só quando entram como
//  entrada NOVA. Uma repetição colapsada não pede: a primeira ocorrência já
//  ficou gravada, e uma FALHA a repetir-se de segundo a segundo fazia um fecho
//  por segundo.
static void logsGuardar(const MensagemDeLog& mensagem) {
  if (logsTranca == nullptr) return;
  if (xSemaphoreTake(logsTranca, portMAX_DELAY) != pdTRUE) return;

  if (logsTotalRegistado > 0) {
    uint16_t ultima = (uint16_t)((logsProximaPosicao + LOGS_ENTRADAS_DO_ANEL - 1) %
                                 LOGS_ENTRADAS_DO_ANEL);
    MensagemDeLog& anterior = logsAnel[ultima];

    bool eAMesmaCoisa = (anterior.codigo == mensagem.codigo) &&
                        (anterior.valor  == mensagem.valor)  &&
                        (anterior.nivel  == mensagem.nivel);

    //  As mensagens entram por ordem de chegada, portanto a anterior é sempre
    //  mais antiga e a diferença não fica negativa.
    const int64_t decorrido = mensagem.millisDoEvento - anterior.millisDoEvento;

    if (eAMesmaCoisa && decorrido <= LOGS_JANELA_DE_COLAPSO_MS) {
      if (anterior.repeticoes < 0xFFFF) anterior.repeticoes++;
      anterior.millisDoEvento = mensagem.millisDoEvento;
      anterior.utcDoEvento    = mensagem.utcDoEvento;
      xSemaphoreGive(logsTranca);
      return;
    }
  }

  logsAnel[logsProximaPosicao]        = mensagem;
  logsAnel[logsProximaPosicao].sessao = logsSessao;
  logsProximaPosicao = (uint16_t)((logsProximaPosicao + 1) % LOGS_ENTRADAS_DO_ANEL);
  logsTotalRegistado++;   // só cresce; o anel é que dá a volta

  xSemaphoreGive(logsTranca);

  if ((mensagem.nivel == LOG_FALHA || mensagem.nivel == LOG_EVENTO) &&
      !logsGravacaoImediataPedida) {
    logsGravacaoImediataPedida = true;
    logsPedidoImediatoEmMs     = agoraEmMs();
  }
}

//  Uma rajada que encha a fila deixa um buraco no anel, e quem olha para a
//  lista não tem como saber que ele existe. Escreve-se então a própria falta:
//  uma entrada a dizer quantas se perderam, no sítio onde se perderam.
//
//  Vai DIRETA ao anel e não pela fila — a fila é precisamente o que estava
//  cheio. Corre quando a fila esvazia, ou seja, no fim da rajada.
static void logsAvisarDescartes() {
  uint32_t descartados = __atomic_load_n(&logsTotalDescartado, __ATOMIC_RELAXED);
  if (descartados == logsDescartesJaAvisados) return;

  MensagemDeLog aviso;
  aviso.millisDoEvento = agoraEmMs();
  aviso.utcDoEvento    = logsUtcDoEvento(aviso.millisDoEvento);
  aviso.valor          = (int32_t)(descartados - logsDescartesJaAvisados);
  aviso.sessao         = 0;
  aviso.codigo         = LOG_MENSAGENS_DESCARTADAS;
  aviso.repeticoes     = 0;
  aviso.nivel          = LOG_AVISO;

  logsDescartesJaAvisados = descartados;
  logsGuardar(aviso);
}

// ---------------------------------------------------------------------------
//  Os ficheiros — nomes e formato
// ---------------------------------------------------------------------------

static void logsNomeDoFicheiro(char* destino, size_t capacidade, uint32_t numero) {
  snprintf(destino, capacidade, "/%s-%06lu.bin", PREFIXO_LOGS, (unsigned long)numero);
}

static void logsEscreverBigEndian(uint8_t* destino, uint64_t valor, uint8_t bytes) {
  for (uint8_t i = 0; i < bytes; i++) {
    destino[i] = (uint8_t)(valor >> (8 * (bytes - 1 - i)));
  }
}

static uint64_t logsLerBigEndian(const uint8_t* origem, uint8_t bytes) {
  uint64_t valor = 0;
  for (uint8_t i = 0; i < bytes; i++) valor = (valor << 8) | origem[i];
  return valor;
}

static void logsMontarCabecalho(uint8_t* destino, uint32_t numero) {
  memset(destino, 0, LOGS_TAMANHO_DO_CABECALHO);   // a reserva vai a zero
  logsEscreverBigEndian(destino, LOGS_ASSINATURA, 2);
  destino[2] = LOGS_VERSAO_DO_FORMATO;
  destino[3] = LOGS_TAMANHO_DO_REGISTO;
  logsEscreverBigEndian(destino + 4, numero, 4);
}

//  Confere-se tudo menos a reserva, como nos ficheiros de dados.
static bool logsCabecalhoBate(const uint8_t* lido, uint32_t numero) {
  uint8_t esperado[LOGS_TAMANHO_DO_CABECALHO];
  logsMontarCabecalho(esperado, numero);
  return memcmp(lido, esperado, 8) == 0;
}

static void logsSerializar(const MensagemDeLog& m, bool atualizacao, uint8_t* destino) {
  logsEscreverBigEndian(destino +  0, (uint64_t)m.millisDoEvento, 8);
  logsEscreverBigEndian(destino +  8, (uint64_t)m.utcDoEvento, 8);
  logsEscreverBigEndian(destino + 16, (uint32_t)m.valor, 4);
  logsEscreverBigEndian(destino + 20, m.codigo, 2);
  logsEscreverBigEndian(destino + 22, m.repeticoes, 2);
  destino[24] = (uint8_t)m.nivel;
  logsEscreverBigEndian(destino + 25, m.sessao, 4);
  destino[29] = atualizacao ? LOGS_MARCA_ATUALIZACAO : 0;
  destino[30] = 0;
  destino[31] = 0;
}

static void logsDesserializar(const uint8_t* origem, MensagemDeLog& m, bool& atualizacao) {
  m.millisDoEvento = (int64_t)logsLerBigEndian(origem + 0, 8);
  m.utcDoEvento    = (int64_t)logsLerBigEndian(origem + 8, 8);
  m.valor          = (int32_t)(uint32_t)logsLerBigEndian(origem + 16, 4);
  m.codigo         = (uint16_t)logsLerBigEndian(origem + 20, 2);
  m.repeticoes     = (uint16_t)logsLerBigEndian(origem + 22, 2);
  m.nivel          = (NivelDeLog)origem[24];
  m.sessao         = (uint32_t)logsLerBigEndian(origem + 25, 4);
  atualizacao      = (origem[29] & LOGS_MARCA_ATUALIZACAO) != 0;
}

//  O cabeçalho de um ficheiro, e quantos registos inteiros ele tem. Falso se
//  não existir, não se ler, ou o cabeçalho não bater.
static bool logsLerCabecalho(uint32_t numero, uint32_t& registos) {
  registos = 0;
  char nome[LOGS_TAMANHO_DO_NOME];
  logsNomeDoFicheiro(nome, sizeof(nome), numero);

  uint8_t  cabecalho[LOGS_TAMANHO_DO_CABECALHO];
  size_t   lidos   = 0;
  uint32_t tamanho = 0;
  if (!armazenamentoLerPedaco(nome, 0, cabecalho, sizeof(cabecalho), lidos, tamanho)) {
    return false;
  }
  if (lidos != LOGS_TAMANHO_DO_CABECALHO || !logsCabecalhoBate(cabecalho, numero)) return false;

  registos = (tamanho - LOGS_TAMANHO_DO_CABECALHO) / LOGS_TAMANHO_DO_REGISTO;
  return true;
}

//  A sessão do último registo de um ficheiro. Falso se ele não tiver nenhum.
static bool logsUltimaSessaoDe(uint32_t numero, uint32_t& sessao) {
  uint32_t registos = 0;
  if (!logsLerCabecalho(numero, registos) || registos == 0) return false;

  char nome[LOGS_TAMANHO_DO_NOME];
  logsNomeDoFicheiro(nome, sizeof(nome), numero);

  uint8_t  registo[LOGS_TAMANHO_DO_REGISTO];
  size_t   lidos   = 0;
  uint32_t tamanho = 0;
  const uint32_t deslocamento =
      LOGS_TAMANHO_DO_CABECALHO + (registos - 1) * LOGS_TAMANHO_DO_REGISTO;
  if (!armazenamentoLerPedaco(nome, deslocamento, registo, sizeof(registo), lidos, tamanho) ||
      lidos != sizeof(registo)) {
    return false;
  }
  sessao = (uint32_t)logsLerBigEndian(registo + 25, 4);
  return true;
}

// ---------------------------------------------------------------------------
//  Os ficheiros — a montagem
// ---------------------------------------------------------------------------
//  Corre uma vez, quando o armazenamento diz que a flash montou. Acha o
//  ficheiro em curso, conta a sessão, e dá a sessão às entradas que o anel já
//  tinha juntado desde o arranque.
//
//  O ficheiro em curso é o de número maior. Se o cabeçalho dele não bater, não
//  se lhe acrescenta nada: o lote seguinte abre outro.
static void logsPrepararFicheiros() {
  uint32_t menor   = 0;
  uint32_t maior   = 0;
  uint16_t quantos = 0;
  const bool procurou = armazenamentoProcurarNumerados(PREFIXO_LOGS, menor, maior, quantos);

  uint32_t atual           = 0;
  uint16_t registosNoAtual = 0;
  uint32_t sessaoAnterior  = 0;
  bool     mudar           = false;

  if (procurou && quantos > 0) {
    atual = maior;
    uint32_t registos = 0;
    if (logsLerCabecalho(maior, registos)) {
      registosNoAtual = (registos > LOGS_REGISTOS_POR_FICHEIRO) ? LOGS_REGISTOS_POR_FICHEIRO
                                                                : (uint16_t)registos;
    } else {
      mudar = true;
    }

    //  Do mais recente para trás, até achar um com registos. Mais do que os
    //  ficheiros que podem existir não se procura.
    uint32_t numero = maior;
    for (uint8_t tentativa = 0; tentativa < LOGS_NUMERO_DE_FICHEIROS * 2; tentativa++) {
      if (logsUltimaSessaoDe(numero, sessaoAnterior)) break;
      if (numero <= menor || numero == 0) break;
      numero--;
    }
  }

  uint32_t sessao = sessaoAnterior + 1;
  if (sessao == 0) sessao = 1;   // zero é "não se sabe"

  if (xSemaphoreTake(logsTranca, portMAX_DELAY) == pdTRUE) {
    logsSessao          = sessao;
    logsFicheiroAtual   = atual;
    logsRegistosNoAtual = registosNoAtual;
    logsMenorFicheiro   = (quantos > 0) ? menor : 0;

    //  As que chegaram antes da montagem não sabiam a sessão: é esta.
    const uint32_t total = logsTotalRegistado;
    const uint32_t desde =
        (total > LOGS_ENTRADAS_DO_ANEL) ? total - LOGS_ENTRADAS_DO_ANEL : 0;
    for (uint32_t k = desde; k < total; k++) {
      MensagemDeLog& m = logsAnel[k % LOGS_ENTRADAS_DO_ANEL];
      if (m.sessao == 0) m.sessao = sessao;
    }
    xSemaphoreGive(logsTranca);
  }

  logsMudarDeFicheiro = mudar;
  logsComFlash        = true;
}

//  Enquanto a montagem não estiver decidida, pergunta-se ao armazenamento.
//  Depois disto não se volta a ler o estado dele.
static void logsVigiarAFlash() {
  if (logsFlashDecidida) return;

  EstadoArmazenamento a = {};
  armazenamentoLer(a);
  if (a.montagem == MONTAGEM_POR_FAZER) return;

  if (a.montagem != MONTAGEM_FALHOU) {
    logsPrepararFicheiros();

    //  O que se juntou desde o arranque grava-se logo: é o arranque, e é o
    //  que mais interessa se o produto voltar a cair daqui a pouco.
    const int64_t agora        = agoraEmMs();
    logsGravacaoImediataPedida = true;
    logsPedidoImediatoEmMs     = agora;
    logsProximaGravacaoEmMs    = agora + LOGS_INTERVALO_NORMAL_MS;
  }
  logsFlashDecidida = true;
}

// ---------------------------------------------------------------------------
//  Os ficheiros — a gravação
// ---------------------------------------------------------------------------

//  Há alguma coisa no anel que os ficheiros ainda não têm? Chama-se com a
//  tranca na mão.
static bool logsHaPendentesComTranca() {
  const uint32_t total = logsTotalRegistado;
  if (total != logsGravadas) return true;
  if (logsGravadas == 0) return false;
  //  A última gravada ganhou repetições depois de gravada.
  return logsAnel[(logsGravadas - 1) % LOGS_ENTRADAS_DO_ANEL].repeticoes !=
         logsRepeticoesDaUltimaGravada;
}

//  Apaga os mais antigos até ficarem só LOGS_NUMERO_DE_FICHEIROS, contando com
//  o que acabou de nascer.
static void logsRodar(uint32_t numeroNovo) {
  uint32_t menor = 0;
  if (xSemaphoreTake(logsTranca, portMAX_DELAY) == pdTRUE) {
    if (logsMenorFicheiro == 0) logsMenorFicheiro = numeroNovo;
    menor = logsMenorFicheiro;
    xSemaphoreGive(logsTranca);
  }

  while (numeroNovo - menor + 1 > LOGS_NUMERO_DE_FICHEIROS) {
    char nome[LOGS_TAMANHO_DO_NOME];
    logsNomeDoFicheiro(nome, sizeof(nome), menor);
    if (armazenamentoApagarFicheiro(nome)) {
      registarLog(LOG_NOTA, LOG_FICHEIRO_DE_LOGS_APAGADO, (int32_t)menor);
    }
    menor++;
    if (xSemaphoreTake(logsTranca, portMAX_DELAY) == pdTRUE) {
      logsMenorFicheiro = menor;
      xSemaphoreGive(logsTranca);
    }
  }
}

//  Um lote: tudo o que o anel tem a mais do que os ficheiros, num acrescento.
//  Falso se a gravação falhou; o que não se gravou fica pendente.
//
//  O RETRATO E A GRAVAÇÃO ANDAM JUNTOS. Depois de cada acrescento, o ficheiro
//  em curso, os registos dele e o ponto até onde o anel está gravado mudam
//  juntos, sob a tranca. Quem percorre o histórico lê os ficheiros até ao
//  retrato que tirou e o resto do anel: nunca vê uma entrada duas vezes nem
//  nenhuma.
//
//  O CABEÇALHO DE UM FICHEIRO NOVO vai no mesmo acrescento que os primeiros
//  registos dele, escrito no lote mesmo antes deles. Esse sítio é o lugar
//  reservado à frente do lote ou o fim de um registo que já foi para o
//  ficheiro anterior, e que portanto já não faz falta.
static bool logsGravarPendentes() {
  if (!logsComFlash || logsLote == nullptr) return true;

  uint8_t* registos       = logsLote + LOGS_TAMANHO_DO_CABECALHO;
  uint16_t n              = 0;
  uint32_t desde          = 0;
  uint16_t comAtualizacao = 0;   // 1 se o primeiro registo do lote é uma atualização
  uint32_t perdidas       = 0;
  uint32_t numeroAtual    = 0;
  uint16_t noAtual        = 0;

  if (xSemaphoreTake(logsTranca, portMAX_DELAY) != pdTRUE) return false;
  const uint32_t total = logsTotalRegistado;
  desde = logsGravadas;

  if (total - desde > LOGS_ENTRADAS_DO_ANEL) {
    //  Saíram do anel antes de chegarem aqui. Estão perdidas, e a última
    //  gravada já não está no anel para se atualizar.
    perdidas     = total - desde - LOGS_ENTRADAS_DO_ANEL;
    desde        = total - LOGS_ENTRADAS_DO_ANEL;
    logsGravadas = desde;
  } else if (desde > 0 && total - desde < LOGS_ENTRADAS_DO_ANEL) {
    const MensagemDeLog& ultima = logsAnel[(desde - 1) % LOGS_ENTRADAS_DO_ANEL];
    if (ultima.repeticoes != logsRepeticoesDaUltimaGravada) {
      logsSerializar(ultima, true, registos);
      n              = 1;
      comAtualizacao = 1;
    }
  }

  for (uint32_t k = desde; k < total; k++) {
    logsSerializar(logsAnel[k % LOGS_ENTRADAS_DO_ANEL], false,
                   registos + (size_t)n * LOGS_TAMANHO_DO_REGISTO);
    n++;
  }

  numeroAtual = logsFicheiroAtual;
  noAtual     = logsRegistosNoAtual;
  xSemaphoreGive(logsTranca);

  if (perdidas > 0) {
    __atomic_fetch_add(&logsEntradasNaoGravadas, perdidas, __ATOMIC_RELAXED);
    registarLog(LOG_AVISO, LOG_LOGS_NAO_GRAVADOS, (int32_t)perdidas);
  }
  if (n == 0) return true;

  uint16_t escritos = 0;
  while (escritos < n) {
    const bool criar =
        (numeroAtual == 0 || noAtual >= LOGS_REGISTOS_POR_FICHEIRO || logsMudarDeFicheiro);
    const uint32_t numero = criar ? numeroAtual + 1 : numeroAtual;
    const uint16_t cabem  = criar ? LOGS_REGISTOS_POR_FICHEIRO
                                  : (uint16_t)(LOGS_REGISTOS_POR_FICHEIRO - noAtual);
    const uint16_t quantos = ((uint16_t)(n - escritos) < cabem) ? (uint16_t)(n - escritos) : cabem;

    uint8_t* inicio  = registos + (size_t)escritos * LOGS_TAMANHO_DO_REGISTO;
    size_t   tamanho = (size_t)quantos * LOGS_TAMANHO_DO_REGISTO;

    char nome[LOGS_TAMANHO_DO_NOME];
    logsNomeDoFicheiro(nome, sizeof(nome), numero);

    if (criar) {
      //  Um ficheiro com este número que tenha ficado de uma tentativa falhada
      //  vai fora antes: acrescentar-lhe um cabeçalho a meio estragava-o.
      armazenamentoApagarFicheiro(nome);
      inicio  -= LOGS_TAMANHO_DO_CABECALHO;
      tamanho += LOGS_TAMANHO_DO_CABECALHO;
      logsMontarCabecalho(inicio, numero);
    }

    if (!armazenamentoAcrescentarAoFicheiro(nome, inicio, tamanho)) {
      //  O ficheiro pode ter ficado a meio: o próximo lote abre outro.
      logsMudarDeFicheiro = true;
      __atomic_fetch_add(&logsGravacoesFalhadas, 1u, __ATOMIC_RELAXED);
      registarLog(LOG_AVISO, LOG_GRAVACAO_DOS_LOGS_FALHOU, (int32_t)numero);
      return false;
    }

    if (criar) {
      numeroAtual         = numero;
      noAtual             = 0;
      logsMudarDeFicheiro = false;
    }
    noAtual  = (uint16_t)(noAtual + quantos);
    escritos = (uint16_t)(escritos + quantos);

    //  As repetições do último registo escrito leem-se já, antes de o
    //  cabeçalho de um ficheiro seguinte as tapar.
    const uint8_t* ultimo = registos + (size_t)(escritos - 1) * LOGS_TAMANHO_DO_REGISTO;
    const uint16_t repeticoes = (uint16_t)logsLerBigEndian(ultimo + 22, 2);
    const uint32_t gravadas =
        desde + ((escritos > comAtualizacao) ? (uint32_t)(escritos - comAtualizacao) : 0);

    if (xSemaphoreTake(logsTranca, portMAX_DELAY) == pdTRUE) {
      logsFicheiroAtual             = numeroAtual;
      logsRegistosNoAtual           = noAtual;
      logsGravadas                  = gravadas;
      logsRepeticoesDaUltimaGravada = repeticoes;
      logsUltimaGravacaoEmMs        = agoraEmMs();
      xSemaphoreGive(logsTranca);
    }

    if (criar) {
      registarLog(LOG_NOTA, LOG_FICHEIRO_DE_LOGS_CRIADO, (int32_t)numero);
      logsRodar(numero);
    }
  }

  __atomic_fetch_add(&logsGravacoesFeitas, 1u, __ATOMIC_RELAXED);
  return true;
}

//  Decide se é altura de gravar, e grava. Corre a cada volta da tarefa.
//
//  Imediato — uma FALHA ou um EVENTO, ou o reinício anunciado — quando a
//  rajada acabou ou ao fim de um segundo, e nunca a menos de um segundo do
//  imediato anterior. Normal, de cinco em cinco minutos.
//
//  Uma gravação falhada espera pela cadência normal: tentar outra vez já a
//  seguir gastava a flash a falhar.
static void logsTalvezGravar() {
  if (!logsComFlash) return;

  bool pendentes = false;
  if (xSemaphoreTake(logsTranca, portMAX_DELAY) == pdTRUE) {
    pendentes = logsHaPendentesComTranca();
    xSemaphoreGive(logsTranca);
  }
  if (!pendentes) {
    logsGravacaoImediataPedida = false;
    return;
  }

  const int64_t agora   = agoraEmMs();
  const bool    imediato = logsGravacaoImediataPedida || vaiReiniciar();
  bool          devido   = false;

  if (imediato) {
    const bool rajadaAcabou =
        (logsFila == nullptr || uxQueueMessagesWaiting(logsFila) == 0) ||
        (agora - logsPedidoImediatoEmMs) >= LOGS_ESPERA_PELA_RAJADA_MS;
    devido = rajadaAcabou &&
             (logsUltimaTentativaEmMs == 0 ||
              (agora - logsUltimaTentativaEmMs) >= LOGS_INTERVALO_MINIMO_IMEDIATO_MS);
  }
  if (!devido && agora >= logsProximaGravacaoEmMs) devido = true;
  if (!devido) return;

  logsGravarPendentes();
  logsUltimaTentativaEmMs    = agora;
  logsGravacaoImediataPedida = false;
  logsProximaGravacaoEmMs    = agora + LOGS_INTERVALO_NORMAL_MS;
}

// ---------------------------------------------------------------------------
//  Já salvou — o que a reiniciar pergunta antes de cortar
// ---------------------------------------------------------------------------
//  Nada pendente: a fila vazia e o anel todo nos ficheiros. Sem flash não há
//  onde salvar, e diz-se que sim.
//
//  Enquanto a montagem não estiver decidida diz-se que não. No arranque isso
//  dura um instante; se o armazenamento nunca a decidisse, o reinício sairia
//  pela espera máxima, e o aviso de "reinicio forcado" diria que houve
//  problema.
bool logsJaSalvou() {
  if (logsTranca == nullptr) return true;
  if (!logsFlashDecidida) return false;
  if (!logsComFlash) return true;
  if (logsFila != nullptr && uxQueueMessagesWaiting(logsFila) > 0) return false;

  bool pendentes = true;
  if (xSemaphoreTake(logsTranca, portMAX_DELAY) == pdTRUE) {
    pendentes = logsHaPendentesComTranca();
    xSemaphoreGive(logsTranca);
  }
  return !pendentes;
}

// ---------------------------------------------------------------------------
//  Percorrer o histórico — para a rota dos logs
// ---------------------------------------------------------------------------
//  Da mais recente para trás: primeiro o que o anel ainda não gravou, depois
//  os ficheiros, do mais novo ao mais velho. Salta as primeiras "desde",
//  entrega até "quantos" ao visitante, e devolve quantas entregou.
//
//  As entradas saem JÁ FUNDIDAS: um registo de atualização faz saltar o que
//  vem antes dele, e o que se vê é o mesmo que o anel mostrava. A contagem do
//  "desde" e do "quantos" faz-se depois da fusão.
//
//  Com soSessaoAtual, pára na primeira entrada de outra sessão.
//
//  CORRE NA TAREFA DE QUEM PEDE, e a logs não espera por ela. O retrato tira-se
//  de uma vez, sob a tranca; daí para a frente cada entrada do anel lê-se com
//  a tranca por um instante, e os ficheiros leem-se sem tranca nenhuma. Uma
//  entrada que o anel entretanto deitou fora, ou um ficheiro que a rotação
//  entretanto apagou, terminam ou saltam a leitura nesse ponto, sem erro.
uint16_t logsPercorrer(uint16_t desde, uint16_t quantos, bool soSessaoAtual,
                       VisitanteDeLog visitante, void* contexto) {
  if (visitante == nullptr || quantos == 0 || logsTranca == nullptr) return 0;

  // --- o retrato ------------------------------------------------------------
  uint32_t total = 0, gravadas = 0, atual = 0, menor = 0, sessaoAtual = 0;
  uint16_t repGravada = 0, noAtual = 0;
  bool     comFlash = false;

  if (xSemaphoreTake(logsTranca, portMAX_DELAY) != pdTRUE) return 0;
  total       = logsTotalRegistado;
  gravadas    = logsGravadas;
  repGravada  = logsRepeticoesDaUltimaGravada;
  atual       = logsFicheiroAtual;
  noAtual     = logsRegistosNoAtual;
  menor       = logsMenorFicheiro;
  sessaoAtual = logsSessao;
  comFlash    = logsComFlash;
  xSemaphoreGive(logsTranca);

  bool     pular     = false;
  uint16_t saltadas  = 0;
  uint16_t entregues = 0;

  //  Falso para parar.
  auto oferecer = [&](const MensagemDeLog& m, bool atualizacao) -> bool {
    if (soSessaoAtual && m.sessao != sessaoAtual) return false;
    if (pular) {
      pular = atualizacao;
      return true;
    }
    pular = atualizacao;
    if (saltadas < desde) {
      saltadas++;
      return true;
    }
    if (!visitante(contexto, m)) return false;
    entregues++;
    return entregues < quantos;
  };

  //  Uma entrada do anel pela contagem total. Falso se já lá não estiver.
  auto lerDoAnel = [&](uint32_t k, MensagemDeLog& m) -> bool {
    bool leu = false;
    if (xSemaphoreTake(logsTranca, portMAX_DELAY) == pdTRUE) {
      if (logsTotalRegistado - k <= LOGS_ENTRADAS_DO_ANEL) {
        m   = logsAnel[k % LOGS_ENTRADAS_DO_ANEL];
        leu = true;
      }
      xSemaphoreGive(logsTranca);
    }
    return leu;
  };

  // --- o anel ---------------------------------------------------------------
  const uint32_t noAnel = (total > LOGS_ENTRADAS_DO_ANEL) ? total - LOGS_ENTRADAS_DO_ANEL : 0;
  const uint32_t limite = (comFlash && gravadas > noAnel) ? gravadas : noAnel;

  for (uint32_t k = total; k > limite; k--) {
    MensagemDeLog m;
    if (!lerDoAnel(k - 1, m)) return entregues;
    if (!oferecer(m, false)) return entregues;
  }

  if (!comFlash || atual == 0) return entregues;

  //  A última gravada ganhou repetições depois de gravada: a versão nova vem
  //  do anel, e faz saltar a que está no ficheiro.
  if (gravadas > noAnel) {
    MensagemDeLog m;
    if (lerDoAnel(gravadas - 1, m) && m.repeticoes != repGravada) {
      if (!oferecer(m, true)) return entregues;
    }
  }

  // --- os ficheiros -----------------------------------------------------------
  uint8_t bloco[LOGS_REGISTOS_POR_LEITURA * LOGS_TAMANHO_DO_REGISTO];
  if (menor == 0) menor = atual;

  for (uint32_t numero = atual; numero >= menor && numero > 0; numero--) {
    uint32_t disponiveis = 0;
    if (logsLerCabecalho(numero, disponiveis)) {
      uint32_t registos = disponiveis;
      if (numero == atual && registos > noAtual) registos = noAtual;

      char nome[LOGS_TAMANHO_DO_NOME];
      logsNomeDoFicheiro(nome, sizeof(nome), numero);

      uint32_t i = registos;
      while (i > 0) {
        const uint32_t pedaco = (i < LOGS_REGISTOS_POR_LEITURA) ? i : LOGS_REGISTOS_POR_LEITURA;
        const uint32_t inicio = i - pedaco;
        size_t   lidos   = 0;
        uint32_t tamanho = 0;
        const bool leu = armazenamentoLerPedaco(
            nome, LOGS_TAMANHO_DO_CABECALHO + inicio * LOGS_TAMANHO_DO_REGISTO, bloco,
            (size_t)pedaco * LOGS_TAMANHO_DO_REGISTO, lidos, tamanho);
        if (!leu || lidos != (size_t)pedaco * LOGS_TAMANHO_DO_REGISTO) break;

        for (uint32_t j = pedaco; j > 0; j--) {
          MensagemDeLog m;
          bool          atualizacao = false;
          logsDesserializar(bloco + (size_t)(j - 1) * LOGS_TAMANHO_DO_REGISTO, m, atualizacao);
          if (!oferecer(m, atualizacao)) return entregues;
        }
        i = inicio;
      }
    }
    if (numero == menor) break;
  }
  return entregues;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void logsTarefa(void* /*parametro*/) {
  for (;;) {
    MensagemDeLog mensagem;

    // Dorme na fila. Com mensagens à espera isto devolve de imediato e volta ao
    // ciclo: drena tudo o que houver antes de tornar a adormecer, e o tempo
    // abaixo só conta com a fila vazia.
    if (xQueueReceive(logsFila, &mensagem, pdMS_TO_TICKS(LOGS_ESPERA_NA_FILA_MS)) ==
        pdTRUE) {
      mensagem.utcDoEvento = logsUtcDoEvento(mensagem.millisDoEvento);
      logsGuardar(mensagem);
    } else {
      // Fila vazia: a rajada, se houve, acabou. É a altura de dizer o que se
      // perdeu.
      logsAvisarDescartes();
    }

    logsVigiarAFlash();
    logsTalvezGravar();
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

void logsMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, logsHandle, PILHA_DOS_LOGS);
  escreverInteiro(e, "mensagens", (int64_t)logsTotalRegistado);
  escreverInteiro(e, "descartadas", (int64_t)logsTotalDeDescartes());
  escreverInteiro(e, "no anel", (int64_t)logsQuantasNoAnel());
  escreverInteiro(e, "anel (capacidade)", (int64_t)LOGS_ENTRADAS_DO_ANEL);
  escreverInteiro(e, "fila a espera",
                  (int64_t)(logsFila != nullptr
                                ? (uint32_t)uxQueueMessagesWaiting(logsFila)
                                : 0));
  escreverInteiro(e, "fila (lugares)", (int64_t)LOGS_ENTRADAS_DA_FILA);
  escreverInteiro(e, "colapso (s)", LOGS_JANELA_DE_COLAPSO_MS / 1000LL);

  //  Lidos de outra tarefa: 32 bits leem-se de uma vez.
  escreverInteiro(e, "tradutores",
                  (int64_t)__atomic_load_n(&logsTradutoresRegistados, __ATOMIC_RELAXED));
  escreverInteiro(e, "tradutores recusados",
                  (int64_t)__atomic_load_n(&logsTradutoresRecusados, __ATOMIC_RELAXED));

  // --- os ficheiros -----------------------------------------------------------
  abrirObjeto(e, "ficheiros");
  if (!logsFlashDecidida) {
    escreverTexto(e, "flash", "por montar");
  } else if (!logsComFlash) {
    escreverTexto(e, "flash", "sem flash: so o anel");
  } else {
    uint32_t sessao = 0, atual = 0, menor = 0, gravadas = 0, total = 0;
    uint16_t noAtual = 0;
    int64_t  ultima  = 0;
    bool     pendentes = false;
    if (xSemaphoreTake(logsTranca, portMAX_DELAY) == pdTRUE) {
      sessao    = logsSessao;
      atual     = logsFicheiroAtual;
      menor     = logsMenorFicheiro;
      noAtual   = logsRegistosNoAtual;
      gravadas  = logsGravadas;
      total     = logsTotalRegistado;
      ultima    = logsUltimaGravacaoEmMs;
      pendentes = logsHaPendentesComTranca();
      xSemaphoreGive(logsTranca);
    }

    escreverInteiro(e, "sessao", (int64_t)sessao);
    if (atual == 0) {
      escreverAusente(e, "em curso");
    } else {
      char nome[LOGS_TAMANHO_DO_NOME];
      logsNomeDoFicheiro(nome, sizeof(nome), atual);
      escreverTexto(e, "em curso", nome);
      escreverInteiro(e, "registos no em curso", (int64_t)noAtual);
      escreverInteiro(e, "ficheiros", (int64_t)(menor > 0 ? atual - menor + 1 : 1));
    }
    escreverInteiro(e, "ficheiros (maximo)", (int64_t)LOGS_NUMERO_DE_FICHEIROS);
    escreverInteiro(e, "registos por ficheiro", (int64_t)LOGS_REGISTOS_POR_FICHEIRO);
    escreverInteiro(e, "por gravar", (int64_t)(total - gravadas));
    escreverBooleano(e, "ja salvou", !pendentes);

    if (ultima == 0) {
      escreverAusente(e, "ultima gravacao ha");
    } else {
      char texto[LARGURA_DA_DURACAO];
      formatarDuracao(agoraEmMs() - ultima, texto, sizeof(texto));
      escreverTexto(e, "ultima gravacao ha", texto);
    }
    escreverInteiro(e, "cadencia normal (s)", LOGS_INTERVALO_NORMAL_MS / 1000LL);
  }
  escreverInteiro(e, "gravacoes",
                  (int64_t)__atomic_load_n(&logsGravacoesFeitas, __ATOMIC_RELAXED));
  escreverInteiro(e, "gravacoes falhadas",
                  (int64_t)__atomic_load_n(&logsGravacoesFalhadas, __ATOMIC_RELAXED));
  escreverInteiro(e, "nao gravadas",
                  (int64_t)__atomic_load_n(&logsEntradasNaoGravadas, __ATOMIC_RELAXED));
  fecharObjeto(e);
}

// ---------------------------------------------------------------------------
//  Tradutores dos códigos desta tarefa
// ---------------------------------------------------------------------------
//  Puros: só o valor. Sem acentos, que isto sai pela série.

static void logsTraduzirDescartadas(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld perdidas com a fila cheia", (long)valor);
}

static void logsTraduzirFicheiro(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%s-%06lu.bin", PREFIXO_LOGS, (unsigned long)(uint32_t)valor);
}

static void logsTraduzirNaoGravadas(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld entradas sairam do anel antes da flash", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void logsCriar() {
  logsTranca = xSemaphoreCreateMutex();
  logsFila   = xQueueCreate(LOGS_ENTRADAS_DA_FILA, sizeof(MensagemDeLog));

  //  O lote vive em PSRAM; sem PSRAM, vai para a interna, que são 4 KB.
  logsLote = (uint8_t*)heap_caps_malloc(LOGS_TAMANHO_DO_LOTE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (logsLote == nullptr) logsLote = (uint8_t*)malloc(LOGS_TAMANHO_DO_LOTE);

  logsRegistarTradutor(LOG_MENSAGENS_DESCARTADAS,    logsTraduzirDescartadas);
  logsRegistarTradutor(LOG_FICHEIRO_DE_LOGS_CRIADO,  logsTraduzirFicheiro);
  logsRegistarTradutor(LOG_FICHEIRO_DE_LOGS_APAGADO, logsTraduzirFicheiro);
  logsRegistarTradutor(LOG_GRAVACAO_DOS_LOGS_FALHOU, logsTraduzirFicheiro);
  logsRegistarTradutor(LOG_LOGS_NAO_GRAVADOS,        logsTraduzirNaoGravadas);

  xTaskCreatePinnedToCore(logsTarefa, "logs", PILHA_DOS_LOGS, nullptr,
                          PRIORIDADE_DOS_LOGS, &logsHandle, NUCLEO_DOS_LOGS);
}
