// ============================================================================
//  armazenamento.ino — A flash e os ficheiros de dados
//
//  PAPEL
//    O ÚNICO DONO DA FLASH. Monta o LittleFS — formatando antes, se a
//    reposição for total —, recebe das agregações os registos já montados e
//    escreve-os nos ficheiros mensais, vigia o espaço e apaga os meses que têm
//    de sair. Quem mais precisar de um ficheiro — a configuracao e a logs,
//    hoje — usa as funções de ficheiro daqui, que correm na tarefa de quem as
//    chama: ler, gravar inteiro, acrescentar ao fim, apagar, e procurar os
//    ficheiros numerados de um prefixo. Quem
//    quer ler os dados lê-os por aqui, também na tarefa de quem chama: aos
//    pedaços do ficheiro, como o descarregamento, ou registo a registo pela
//    família e pelo UTC, como a reconstrução da agregacao_energia.
//
//  ESCREVE   estado_armazenamento
//            os ficheiros de dados, e os ficheiros de quem usa as funções daqui
//  RECEBE    das agregações, os registos a gravar, por fila sem retorno
//  LÊ        o âmbito da reposição colhido pela configuracao
//
//  ---------------------------------------------------------------------------
//  COMO SE GRAVA: UM REGISTO, UM FECHO
//  ---------------------------------------------------------------------------
//  Cada registo abre o ficheiro do mês, escreve na posição e fecha. O fecho é
//  o sync do LittleFS: até lá, o ficheiro continua a ser o que era; depois
//  dele, já é o novo. Um corte de energia a meio deixa o ficheiro como estava
//  no último fecho, inteiro — o LittleFS escreve sempre num bloco novo e só
//  no fim troca a referência. Perde-se no máximo o registo em curso e o que
//  ainda estiver na fila.
//
//  NÃO HÁ CACHE NEM RASCUNHO. Juntar registos não tornava a gravação mais
//  segura: cada fecho custa o mesmo apagamento de 4 KB, com 8 B ou com 256 B.
//  O preço desta escolha é o desgaste, e fica dentro das contas: ~2000
//  apagamentos por dia no monofásico, repartidos pelo LittleFS pelos blocos
//  livres. É a reserva de espaço livre, mais abaixo, que segura essa conta.
//
//  ---------------------------------------------------------------------------
//  OS FICHEIROS
//  ---------------------------------------------------------------------------
//  Um por família e por mês do UTC: "/" + prefixo + "-AAAA-MM.bin". Cabeçalho
//  de 20 B, big-endian: assinatura, versão do formato, tipo, t0 em UTC,
//  intervalo em segundos, tamanho do registo, reserva. O tipo é o número da
//  FamiliaDeRegisto. O t0 é o início do mês, e por isso
//
//      posição = (utc - t0) / intervalo      offset = 20 + posição × tamanho
//
//  é eterno. O utc de cada registo já vem como posição, posto por quem o
//  montou: o instante nos totalizadores, o início do intervalo nos outros.
//
//  ---------------------------------------------------------------------------
//  REGRAS QUE NÃO SE NEGOCEIAM
//  ---------------------------------------------------------------------------
//  - Posição = instante. Sem hora válida não se grava: posição errada é pior
//    do que registo em falta.
//  - 0xFF é ausência, e ESCREVE-SE À MÃO. O LittleFS preenche com ZEROS o que
//    fica entre o fim de um ficheiro e uma escrita mais à frente; por isso
//    nunca se escreve para lá do fim — enche-se primeiro até lá com 0xFF.
//  - Um registo para uma posição já escrita escreve por cima. O LittleFS
//    copia desde esse bloco até ao fim do ficheiro, e perto do fim isso são
//    um ou dois blocos. Acontece com um recuo do relógio.
//  - Um ficheiro cujo cabeçalho não bate não se toca: fica de lado com
//    ".quarentena" no nome e começa-se outro. A perda fica confinada ao mês, e
//    os dados antigos continuam lá para quem os quiser ver.
//
//  ---------------------------------------------------------------------------
//  O ESPAÇO
//  ---------------------------------------------------------------------------
//  Os rotativos morrem ao 13.º mês: quando nasce o ficheiro de um mês, o de há
//  doze meses dessa família apaga-se. O energia só perde o mês mais antigo
//  quando o livre desce abaixo da reserva.
//
//  A RESERVA NÃO É SÓ ESPAÇO. Segura duas coisas que, perdidas, partem o
//  produto, e é a maior das duas que vale:
//
//    VIDA ÚTIL      o LittleFS reparte o desgaste pelos blocos livres; com
//                   poucos livres, os mesmos blocos levam com tudo. Com 2 MB
//                   livres, 512 blocos, o pior caso dá mais de trinta anos aos
//                   100 000 ciclos que a ficha do módulo garante.
//
//    O SUPERBLOCO   o diretório raiz começa nos blocos 0 e 1, que não mudam
//                   de sítio. Ao fim de BLOCK_CYCLES compactações, o LittleFS
//                   expande-o para um par novo — mas SÓ se mais de 1/8 do
//                   sistema de ficheiros estiver livre. Sem expansão, os
//                   blocos 0 e 1 continuam a levar com todos os commits do
//                   diretório até gastarem, e com eles gasta-se a flash
//                   inteira: não há montagem sem superbloco.
//
//  Por isso a reserva é 1/6 da partição, com um chão de 2 MB, e o compilador
//  não deixa a fração passar de 1/8: com a flash de 16 MB vale o chão, 2 MB;
//  com a de 32 MB, a fração, mais de 4 MB. Calcula-se do tamanho da partição
//  medido, e por isso acompanha qualquer tabela de partições sem mexer aqui.
//
//  A fila, o espaço e os nomes não atravessam fronteira nenhuma: são
//  interior desta caixa.
// ============================================================================

#include "tipos.h"
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <time.h>

static TaskHandle_t armazenamentoHandle = nullptr;

// ---------------------------------------------------------------------------
//  Medidas — só quem programa as muda
// ---------------------------------------------------------------------------

//  O livre que a rotação nunca deixa perder: a partição a dividir por isto,
//  com o chão de baixo. Ver "O ESPAÇO", em cima — É ESSENCIAL.
//
//  O DIVISOR TEM DE SER MENOR DO QUE 8. O LittleFS só expande o superbloco com
//  mais de 1/8 livre (lfs_dir_splittingcompact, no lfs.c), e uma reserva de
//  1/8 ou menos deixava o sistema de ficheiros chegar a esse ponto. O 6 dá
//  folga para o que a medição não vê: o diretório e os blocos em trânsito.
static const uint32_t ARMAZENAMENTO_DIVISOR_DA_RESERVA = 6;

//  O chão, pela vida útil: 512 blocos livres.
static const uint32_t ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES = 2UL * 1024UL * 1024UL;

static_assert(ARMAZENAMENTO_DIVISOR_DA_RESERVA > 0 && ARMAZENAMENTO_DIVISOR_DA_RESERVA < 8,
              "a reserva tem de ser MAIS de 1/8 da particao, senao o LittleFS deixa de "
              "poder expandir o superbloco e os blocos 0 e 1 gastam-se");
static_assert(ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES >= 512UL * 4096UL,
              "o chao da reserva sao pelo menos 512 blocos livres, pela vida util");

//  A reserva para uma partição deste tamanho: a maior de 1/6 e do chão.
static uint32_t armazenamentoReservaPara(uint32_t bytesTotais) {
  const uint32_t fracao = bytesTotais / ARMAZENAMENTO_DIVISOR_DA_RESERVA;
  return (fracao > ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES) ? fracao
                                                           : ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES;
}

//  Uma hora de registos, com folga: são 84 por hora no monofásico e no
//  trifásico. Cada lugar são 40 B, em PSRAM.
static const uint16_t ARMAZENAMENTO_LUGARES_DA_FILA = 128;

//  Quanto a tarefa dorme à espera de um registo, em cada volta.
static const int64_t ARMAZENAMENTO_CADENCIA_EM_MS = 1000LL;

//  De quanto em quanto tempo se mede o espaço. Medir percorre o sistema de
//  ficheiros inteiro, e o espaço não muda depressa.
static const int64_t ARMAZENAMENTO_PERIODO_DA_MEDICAO_EM_MS = 60000LL;

//  Sem registo gravado há mais do que isto, a situação passa a "sem
//  registos". Dois intervalos de cinco minutos, o mais longo das famílias.
static const int64_t ARMAZENAMENTO_SILENCIO_EM_MS = 600000LL;

//  Quantos meses um rotativo guarda. Ao nascer o 13.º, o mais antigo sai.
static const int32_t ARMAZENAMENTO_MESES_DOS_ROTATIVOS = 12;

//  Quantos ficheiros a rotação por espaço apaga numa passagem, no máximo. Em
//  regime basta um; o teto só impede que um engano apague tudo de uma vez.
static const uint8_t ARMAZENAMENTO_MAXIMO_DE_ROTACOES_POR_PASSAGEM = 4;

// --- o cabeçalho ------------------------------------------------------------
static const uint8_t  ARMAZENAMENTO_TAMANHO_DO_CABECALHO = 20;
static const uint16_t ARMAZENAMENTO_ASSINATURA           = 0x4D58;   // "MX"
static const uint8_t  ARMAZENAMENTO_VERSAO_DO_FORMATO    = 1;

//  O comprimento do maior nome, "/tri-extremos-2026-10.bin.quarentena", são
//  36 caracteres. Fica folga.
static const uint8_t ARMAZENAMENTO_TAMANHO_DO_NOME = 48;

// --- as etapas de uma escrita, para o valor do log --------------------------
static const uint8_t ARMAZENAMENTO_ETAPA_ABRIR      = 1;
static const uint8_t ARMAZENAMENTO_ETAPA_CABECALHO  = 2;   // não bateu: quarentena
static const uint8_t ARMAZENAMENTO_ETAPA_QUARENTENA = 3;   // nem a quarentena deu
static const uint8_t ARMAZENAMENTO_ETAPA_CRIAR      = 4;
static const uint8_t ARMAZENAMENTO_ETAPA_ENCHER     = 5;
static const uint8_t ARMAZENAMENTO_ETAPA_POSICIONAR = 6;
static const uint8_t ARMAZENAMENTO_ETAPA_ESCREVER   = 7;
static const uint8_t ARMAZENAMENTO_ETAPA_FECHAR     = 8;   // o tamanho não avançou

// --- os motivos de um registo recusado --------------------------------------
static const uint8_t ARMAZENAMENTO_MOTIVO_SEM_HORA = 1;
static const uint8_t ARMAZENAMENTO_MOTIVO_FAMILIA  = 2;
static const uint8_t ARMAZENAMENTO_MOTIVO_TAMANHO  = 3;

// ---------------------------------------------------------------------------
//  As famílias
// ---------------------------------------------------------------------------
//  Os números da especificação dos dados. A posição na tabela é o número da
//  FamiliaDeRegisto, e o compilador confere-o.

struct ArmazenamentoFamilia {
  FamiliaDeRegisto familia;
  const char*      prefixo;
  int64_t          intervaloEmSegundos;
  uint8_t          tamanhoDoRegisto;
  bool             rotativo;            // morre ao 13.º mês
};

static constexpr ArmazenamentoFamilia ARMAZENAMENTO_FAMILIAS[] = {
  {FAMILIA_ENERGIA,       PREFIXO_ENERGIA,       300,  8, false},
  {FAMILIA_TRI_ENERGIA,   PREFIXO_TRI_ENERGIA,   300, 24, true },
  {FAMILIA_MONO_ELETRICO, PREFIXO_MONO_ELETRICO,  60,  4, true },
  {FAMILIA_TRI_ELETRICO,  PREFIXO_TRI_ELETRICO,   60, 12, true },
  {FAMILIA_MONO_EXTREMOS, PREFIXO_MONO_EXTREMOS, 300,  6, true },
  {FAMILIA_TRI_EXTREMOS,  PREFIXO_TRI_EXTREMOS,  300, 20, true }
};

static_assert(sizeof(ARMAZENAMENTO_FAMILIAS) / sizeof(ARMAZENAMENTO_FAMILIAS[0]) ==
                  NUMERO_DE_FAMILIAS_DE_REGISTO,
              "ARMAZENAMENTO_FAMILIAS tem de ter uma linha por FamiliaDeRegisto");

static_assert([]() constexpr {
                for (uint8_t i = 0; i < NUMERO_DE_FAMILIAS_DE_REGISTO; i++) {
                  if ((uint8_t)ARMAZENAMENTO_FAMILIAS[i].familia != i) return false;
                  if (ARMAZENAMENTO_FAMILIAS[i].tamanhoDoRegisto == 0 ||
                      ARMAZENAMENTO_FAMILIAS[i].tamanhoDoRegisto > TAMANHO_MAXIMO_DO_REGISTO) {
                    return false;
                  }
                  if (ARMAZENAMENTO_FAMILIAS[i].intervaloEmSegundos <= 0 ||
                      86400 % ARMAZENAMENTO_FAMILIAS[i].intervaloEmSegundos != 0) {
                    return false;
                  }
                }
                return true;
              }(),
              "ARMAZENAMENTO_FAMILIAS: fora de ordem, tamanho ou intervalo impossíveis");

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoArmazenamento> armazenamentoEstado;

void armazenamentoLer(EstadoArmazenamento& destino) { armazenamentoEstado.ler(destino); }

//  A cópia de trabalho. Só esta tarefa lhe mexe; publica-se inteira.
static EstadoArmazenamento armazenamentoInterno = {};

//  O que o estado não leva mas a situação precisa.
static bool armazenamentoUltimaEscritaFalhou = false;
static bool armazenamentoSemEspaco           = false;

//  Verdadeiro depois de montar, e para sempre. As funções de ficheiro correm
//  noutras tarefas e leem-no sem tranca: é um bool, e só passa de falso a
//  verdadeiro uma vez.
static volatile bool armazenamentoMontada = false;

// ---------------------------------------------------------------------------
//  A fila de gravação
// ---------------------------------------------------------------------------
//  Sem retorno, como a dos logs. Quem entrega nunca bloqueia: com a fila
//  cheia, sai o registo MAIS ANTIGO e entra o novo. É quem entrega que o faz,
//  dentro da armazenamentoGravar, e por isso ninguém lá fora tem de saber
//  como.
//
//  Os descartes contam-se aqui e dizem-se nos logs pela tarefa, só nas
//  transições: o primeiro de um episódio, e o fim dele com o total.

static QueueHandle_t armazenamentoFila = nullptr;
static StaticQueue_t armazenamentoControloDaFila;

//  Escrito por quem entrega, lido pela tarefa. Passa pelo spinlock nos dois
//  lados, porque entregam duas tarefas — as duas agregações — e nenhuma pode
//  perder a contagem da outra.
static portMUX_TYPE      armazenamentoTrancaDosDescartes = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t armazenamentoDescartados        = 0;

//  Verdadeiro entre tirar um registo da fila e acabar de o escrever. É o que
//  impede o "já salvei" de dizer que sim com um registo na mão.
static volatile bool armazenamentoAEscrever = false;

void armazenamentoGravar(const RegistoParaGravar& registo) {
  if (armazenamentoFila == nullptr) return;
  if (xQueueSend(armazenamentoFila, &registo, 0) == pdTRUE) return;

  RegistoParaGravar maisAntigo;
  xQueueReceive(armazenamentoFila, &maisAntigo, 0);

  portENTER_CRITICAL(&armazenamentoTrancaDosDescartes);
  armazenamentoDescartados = armazenamentoDescartados + 1;
  portEXIT_CRITICAL(&armazenamentoTrancaDosDescartes);

  xQueueSend(armazenamentoFila, &registo, 0);
}

static uint32_t armazenamentoLerDescartados() {
  portENTER_CRITICAL(&armazenamentoTrancaDosDescartes);
  const uint32_t copia = armazenamentoDescartados;
  portEXIT_CRITICAL(&armazenamentoTrancaDosDescartes);
  return copia;
}

//  O "já salvei" que a reiniciar pergunta antes de cortar. Nada pendente é a
//  fila vazia e nenhum registo na mão: cada registo escrito já foi fechado.
//
//  Sem fila — a tarefa não nasceu — não há nada a salvar, e diz-se que sim.
bool armazenamentoJaSalvou() {
  if (armazenamentoFila == nullptr) return true;
  return uxQueueMessagesWaiting(armazenamentoFila) == 0 && !armazenamentoAEscrever;
}

// ---------------------------------------------------------------------------
//  Funções de ficheiro — para quem precisa de um ficheiro que não é de dados
// ---------------------------------------------------------------------------
//  Correm na tarefa de quem chama, como a gravação da configuração sempre
//  correu. São para ficheiros pequenos, lidos e escritos inteiros, de uma vez.
//
//  A tranca serializa quem as usa: duas gravações do mesmo ficheiro ao mesmo
//  tempo usariam o mesmo temporário. O LittleFS já se protege a si próprio.
//
//  Antes da montagem, ou com ela falhada, falham todas sem tocar em nada.

static SemaphoreHandle_t armazenamentoTrancaDosFicheiros = nullptr;

static bool armazenamentoTrancar() {
  if (!armazenamentoMontada || armazenamentoTrancaDosFicheiros == nullptr) return false;
  return xSemaphoreTake(armazenamentoTrancaDosFicheiros, portMAX_DELAY) == pdTRUE;
}

static void armazenamentoDestrancar() { xSemaphoreGive(armazenamentoTrancaDosFicheiros); }

//  O tamanho em bytes, ou -1 se não existir ou não se puder saber.
int32_t armazenamentoTamanhoDoFicheiro(const char* nome) {
  if (nome == nullptr || !armazenamentoTrancar()) return -1;

  int32_t tamanho = -1;
  if (LittleFS.exists(nome)) {
    File ficheiro = LittleFS.open(nome, FILE_READ);
    if (ficheiro) {
      tamanho = (int32_t)ficheiro.size();
      ficheiro.close();
    }
  }
  armazenamentoDestrancar();
  return tamanho;
}

//  Lê até à capacidade. Falso se não existir, não abrir, ou não couber
//  inteiro — meio ficheiro não serve a ninguém.
bool armazenamentoLerFicheiro(const char* nome, uint8_t* destino, size_t capacidade,
                              size_t& lidos) {
  lidos = 0;
  if (nome == nullptr || destino == nullptr || !armazenamentoTrancar()) return false;

  bool leu = false;
  if (LittleFS.exists(nome)) {
    File ficheiro = LittleFS.open(nome, FILE_READ);
    if (ficheiro) {
      const size_t tamanho = ficheiro.size();
      if (tamanho <= capacidade) {
        lidos = ficheiro.read(destino, tamanho);
        leu   = (lidos == tamanho);
      }
      ficheiro.close();
    }
  }
  armazenamentoDestrancar();
  return leu;
}

//  ATÓMICA: escreve-se em nome + ".tmp" e troca-se no fim. A troca do
//  LittleFS substitui o destino de uma vez, e por isso o antigo NÃO se apaga
//  antes — apagá-lo abria uma janela em que um corte deixava ficheiro nenhum.
bool armazenamentoGravarFicheiro(const char* nome, const uint8_t* dados, size_t tamanho) {
  if (nome == nullptr || dados == nullptr || !armazenamentoTrancar()) return false;

  char temporario[ARMAZENAMENTO_TAMANHO_DO_NOME];
  const int n = snprintf(temporario, sizeof(temporario), "%s.tmp", nome);
  if (n <= 0 || n >= (int)sizeof(temporario)) {
    armazenamentoDestrancar();
    return false;
  }

  bool gravou = false;
  File ficheiro = LittleFS.open(temporario, FILE_WRITE);
  if (ficheiro) {
    const size_t escritos = ficheiro.write(dados, tamanho);
    ficheiro.close();
    gravou = (escritos == tamanho) && LittleFS.rename(temporario, nome);
  }
  if (!gravou) LittleFS.remove(temporario);

  armazenamentoDestrancar();
  return gravou;
}

//  Verdadeiro se, à saída, o ficheiro não existe — tenha sido apagado agora ou
//  não existisse já.
bool armazenamentoApagarFicheiro(const char* nome) {
  if (nome == nullptr || !armazenamentoTrancar()) return false;
  if (LittleFS.exists(nome)) LittleFS.remove(nome);
  const bool apagado = !LittleFS.exists(nome);
  armazenamentoDestrancar();
  return apagado;
}

//  ACRESCENTA AO FIM, num fecho só, e cria o ficheiro se ele não existir. É a
//  peça dos ficheiros que crescem aos lotes — os logs, hoje. Um corte de energia
//  a meio deixa o ficheiro como estava no fecho anterior, inteiro.
//
//  O fecho não devolve erro nenhum, e por isso confere-se pelo tamanho, como na
//  escrita dos registos: verdadeiro só se o ficheiro cresceu exatamente o que
//  se pediu.
bool armazenamentoAcrescentarAoFicheiro(const char* nome, const uint8_t* dados,
                                        size_t tamanho) {
  if (nome == nullptr || dados == nullptr || tamanho == 0 || !armazenamentoTrancar()) {
    return false;
  }

  int64_t antes = 0;
  if (LittleFS.exists(nome)) {
    File existente = LittleFS.open(nome, FILE_READ);
    if (!existente) {
      armazenamentoDestrancar();
      return false;
    }
    antes = (int64_t)existente.size();
    existente.close();
  }

  bool acrescentou = false;
  File ficheiro = LittleFS.open(nome, FILE_APPEND);
  if (ficheiro) {
    const size_t escritos = ficheiro.write(dados, tamanho);
    ficheiro.close();

    File conferencia = LittleFS.open(nome, FILE_READ);
    const int64_t depois = conferencia ? (int64_t)conferencia.size() : -1;
    if (conferencia) conferencia.close();

    acrescentou = (escritos == tamanho) && (depois == antes + (int64_t)tamanho);
  }

  armazenamentoDestrancar();
  return acrescentou;
}

// ---------------------------------------------------------------------------
//  Ficheiros numerados
// ---------------------------------------------------------------------------
//  "/" + prefixo + "-NNNNNN.bin": seis algarismos, sempre a crescer. São os
//  ficheiros que rodam por tamanho e não pelo calendário — os logs, hoje. O
//  conteúdo é de quem os usa; daqui só se sabe o nome.

static const uint8_t ARMAZENAMENTO_ALGARISMOS_DOS_NUMERADOS = 6;

//  Com ou sem a barra do início. Falso para tudo o que não seja exatamente um
//  numerado desse prefixo.
static bool armazenamentoInterpretarNumerado(const char* nome, const char* prefixo,
                                             uint32_t& numero) {
  if (nome == nullptr || prefixo == nullptr) return false;
  if (nome[0] == '/') nome++;

  const size_t p           = strlen(prefixo);
  const size_t comprimento = strlen(nome);
  //  o hífen, os algarismos e ".bin"
  if (comprimento != p + 1 + ARMAZENAMENTO_ALGARISMOS_DOS_NUMERADOS + 4) return false;
  if (strncmp(nome, prefixo, p) != 0 || nome[p] != '-') return false;

  uint32_t valor = 0;
  for (uint8_t i = 0; i < ARMAZENAMENTO_ALGARISMOS_DOS_NUMERADOS; i++) {
    const char c = nome[p + 1 + i];
    if (c < '0' || c > '9') return false;
    valor = valor * 10 + (uint32_t)(c - '0');
  }
  if (strcmp(nome + p + 1 + ARMAZENAMENTO_ALGARISMOS_DOS_NUMERADOS, ".bin") != 0) return false;

  numero = valor;
  return true;
}

//  O menor e o maior número que existem com este prefixo, e quantos são.
//  Verdadeiro com a flash montada, mesmo sem ficheiro nenhum: aí os três vêm a
//  zero. Corre na tarefa de quem chama, sem tranca, como a listagem.
bool armazenamentoProcurarNumerados(const char* prefixo, uint32_t& menor, uint32_t& maior,
                                    uint16_t& quantos) {
  menor   = 0;
  maior   = 0;
  quantos = 0;
  if (prefixo == nullptr || !armazenamentoMontada) return false;

  File pasta = LittleFS.open("/");
  if (!pasta) return false;
  File entrada = pasta.openNextFile();
  while (entrada) {
    uint32_t numero = 0;
    if (!entrada.isDirectory() &&
        armazenamentoInterpretarNumerado(entrada.name(), prefixo, numero)) {
      if (quantos == 0 || numero < menor) menor = numero;
      if (quantos == 0 || numero > maior) maior = numero;
      if (quantos < 0xFFFF) quantos++;
    }
    entrada.close();
    entrada = pasta.openNextFile();
  }
  pasta.close();
  return true;
}

// ---------------------------------------------------------------------------
//  O mês
// ---------------------------------------------------------------------------
//  Tudo em UTC. Os meses contam-se por um índice — ano × 12 + mês − 1 — que
//  faz das contas de idade uma subtração.

static uint8_t armazenamentoDiasDoMes(uint16_t ano, uint8_t mes) {
  static const uint8_t DIAS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (mes < 1 || mes > 12) return 0;
  if (mes == 2) {
    const bool bissexto = (ano % 4 == 0 && ano % 100 != 0) || (ano % 400 == 0);
    return bissexto ? 29 : 28;
  }
  return DIAS[mes - 1];
}

//  O mês de um UTC, o início dele e o número de dias.
static void armazenamentoMesDoUtc(int64_t utc, uint16_t& ano, uint8_t& mes,
                                  int64_t& inicio, uint8_t& dias) {
  const time_t segundos = (time_t)utc;
  struct tm partes;
  gmtime_r(&segundos, &partes);

  ano    = (uint16_t)(partes.tm_year + 1900);
  mes    = (uint8_t)(partes.tm_mon + 1);
  inicio = utc - ((int64_t)(partes.tm_mday - 1) * 86400LL +
                  (int64_t)partes.tm_hour * 3600LL +
                  (int64_t)partes.tm_min * 60LL +
                  (int64_t)partes.tm_sec);
  dias   = armazenamentoDiasDoMes(ano, mes);
}

static int32_t armazenamentoIndiceDoMes(uint16_t ano, uint8_t mes) {
  return (int32_t)ano * 12 + (int32_t)(mes - 1);
}

//  O valor dos logs que falam de um mês: família × 1000000 + AAAAMM.
static int32_t armazenamentoValorDoMes(uint8_t familia, int32_t indiceDoMes) {
  const int32_t ano = indiceDoMes / 12;
  const int32_t mes = indiceDoMes % 12 + 1;
  return (int32_t)familia * 1000000 + ano * 100 + mes;
}

//  O valor do log das posições sem dados, à mesma escala: família × 1000000 +
//  posições. O enchimento faz-se dentro de um ficheiro só, portanto nunca passa
//  das posições de um mês — 44 640 no pior caso, o de minuto —, e o teto de
//  baixo nunca se atinge. Está lá para um engano não pôr a família errada.
static const int64_t ARMAZENAMENTO_TETO_DAS_POSICOES_NO_LOG = 999999LL;

static int32_t armazenamentoValorDasPosicoes(uint8_t familia, int64_t posicoes) {
  if (posicoes > ARMAZENAMENTO_TETO_DAS_POSICOES_NO_LOG) {
    posicoes = ARMAZENAMENTO_TETO_DAS_POSICOES_NO_LOG;
  }
  return (int32_t)familia * 1000000 + (int32_t)posicoes;
}

// ---------------------------------------------------------------------------
//  Os nomes
// ---------------------------------------------------------------------------

static bool armazenamentoNomeDoFicheiro(char* destino, size_t capacidade, uint8_t familia,
                                        int32_t indiceDoMes) {
  if (familia >= NUMERO_DE_FAMILIAS_DE_REGISTO) return false;
  const int n = snprintf(destino, capacidade, "/%s-%04ld-%02ld.bin",
                         ARMAZENAMENTO_FAMILIAS[familia].prefixo,
                         (long)(indiceDoMes / 12), (long)(indiceDoMes % 12 + 1));
  return n > 0 && n < (int)capacidade;
}

//  O contrário: de um nome, a família e o mês. Aceita o nome com ou sem a
//  barra do início. Falso para tudo o que não seja exatamente um ficheiro de
//  dados — a configuração, uma quarentena, um temporário.
static bool armazenamentoInterpretarNome(const char* nome, uint8_t& familia,
                                         int32_t& indiceDoMes) {
  if (nome == nullptr) return false;
  if (nome[0] == '/') nome++;
  const size_t comprimento = strlen(nome);

  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
    const char*  prefixo = ARMAZENAMENTO_FAMILIAS[f].prefixo;
    const size_t p       = strlen(prefixo);

    //  "-AAAA-MM.bin" são doze caracteres.
    if (comprimento != p + 12) continue;
    if (strncmp(nome, prefixo, p) != 0) continue;

    const char* resto = nome + p;
    if (resto[0] != '-' || resto[5] != '-' || strcmp(resto + 8, ".bin") != 0) continue;

    int32_t ano = 0;
    int32_t mes = 0;
    bool    algarismos = true;
    for (uint8_t i = 1; i <= 4; i++) {
      if (resto[i] < '0' || resto[i] > '9') algarismos = false;
      ano = ano * 10 + (resto[i] - '0');
    }
    for (uint8_t i = 6; i <= 7; i++) {
      if (resto[i] < '0' || resto[i] > '9') algarismos = false;
      mes = mes * 10 + (resto[i] - '0');
    }
    if (!algarismos || mes < 1 || mes > 12) continue;

    familia     = f;
    indiceDoMes = ano * 12 + (mes - 1);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
//  O cabeçalho
// ---------------------------------------------------------------------------

static void armazenamentoMontarCabecalho(uint8_t* cabecalho, uint8_t familia, int64_t inicio) {
  const uint32_t t0        = (uint32_t)inicio;
  const uint16_t intervalo = (uint16_t)ARMAZENAMENTO_FAMILIAS[familia].intervaloEmSegundos;

  memset(cabecalho, 0, ARMAZENAMENTO_TAMANHO_DO_CABECALHO);   // a reserva vai a zero
  cabecalho[0]  = (uint8_t)(ARMAZENAMENTO_ASSINATURA >> 8);
  cabecalho[1]  = (uint8_t)(ARMAZENAMENTO_ASSINATURA & 0xFF);
  cabecalho[2]  = ARMAZENAMENTO_VERSAO_DO_FORMATO;
  cabecalho[3]  = familia;
  cabecalho[4]  = (uint8_t)(t0 >> 24);
  cabecalho[5]  = (uint8_t)(t0 >> 16);
  cabecalho[6]  = (uint8_t)(t0 >> 8);
  cabecalho[7]  = (uint8_t)(t0 & 0xFF);
  cabecalho[8]  = (uint8_t)(intervalo >> 8);
  cabecalho[9]  = (uint8_t)(intervalo & 0xFF);
  cabecalho[10] = ARMAZENAMENTO_FAMILIAS[familia].tamanhoDoRegisto;
}

//  Confere-se tudo menos a reserva: um firmware futuro pode escrever lá, e um
//  ficheiro dele continua a servir enquanto a versão do formato for a mesma.
static bool armazenamentoCabecalhoBate(const uint8_t* lido, const uint8_t* esperado) {
  return memcmp(lido, esperado, 11) == 0;
}

// ---------------------------------------------------------------------------
//  A leitura dos ficheiros de dados
// ---------------------------------------------------------------------------
//  Para quem lê os dados de fora. Corre na tarefa de quem chama.
//
//  NÃO LEVA TRANCA. A dos ficheiros serializa quem grava; ler não grava, e o
//  LittleFS protege-se a si próprio. Um ficheiro lido enquanto esta tarefa lhe
//  acrescenta um registo vem com ou sem esse registo — nunca com metade,
//  porque cada registo é um fecho.
//
//  CADA LEITURA ABRE E FECHA O FICHEIRO. Quem lê aos pedaços manda-os pela rede
//  entre um e outro, e um ficheiro aberto durante um envio lento ficava aberto
//  enquanto a gravação lhe mexia. Abrir custa pouco; assim nada fica aberto
//  entre pedaços.

// --- aos pedaços do ficheiro ------------------------------------------------
//  SÓ FICHEIROS DE DADOS, as quarentenas deles, e os ficheiros dos logs. Os
//  logs entram porque são registos que o produto gera, como os dados, e não
//  têm segredo nenhum. A configuração tem as palavras-passe, e quem a recusa é
//  o dono da flash — não a rota, que um dia pode ser outra. O nome tem de ser
//  exatamente um destes, o que também deixa de fora qualquer caminho com "..".

static const char ARMAZENAMENTO_SUFIXO_DA_QUARENTENA[] = ".quarentena";

//  Com ou sem a barra do início.
bool armazenamentoEFicheiroDeDados(const char* nome) {
  if (nome == nullptr) return false;

  uint8_t familia = 0;
  int32_t indice  = 0;
  if (armazenamentoInterpretarNome(nome, familia, indice)) return true;

  uint32_t numero = 0;
  if (armazenamentoInterpretarNumerado(nome, PREFIXO_LOGS, numero)) return true;

  const size_t comprimento = strlen(nome);
  const size_t sufixo      = sizeof(ARMAZENAMENTO_SUFIXO_DA_QUARENTENA) - 1;
  if (comprimento <= sufixo || comprimento - sufixo >= ARMAZENAMENTO_TAMANHO_DO_NOME) return false;
  if (strcmp(nome + comprimento - sufixo, ARMAZENAMENTO_SUFIXO_DA_QUARENTENA) != 0) return false;

  char semSufixo[ARMAZENAMENTO_TAMANHO_DO_NOME];
  memcpy(semSufixo, nome, comprimento - sufixo);
  semSufixo[comprimento - sufixo] = '\0';
  return armazenamentoInterpretarNome(semSufixo, familia, indice);
}

//  Lê a partir do deslocamento até à capacidade, e diz o tamanho do ficheiro
//  nesse momento. Um deslocamento no fim ou para lá dele lê zero bytes e
//  devolve verdadeiro: quem lê aos pedaços sabe assim que acabou.
//
//  Falso se a flash não estiver montada, se o nome não for de dados, se o
//  ficheiro não existir ou se a leitura falhar.
bool armazenamentoLerPedaco(const char* nome, uint32_t deslocamento, uint8_t* destino,
                            size_t capacidade, size_t& lidos, uint32_t& tamanhoDoFicheiro) {
  lidos             = 0;
  tamanhoDoFicheiro = 0;
  if (!armazenamentoMontada || destino == nullptr || !armazenamentoEFicheiroDeDados(nome)) {
    return false;
  }

  //  O LittleFS quer o caminho com a barra.
  char caminho[ARMAZENAMENTO_TAMANHO_DO_NOME];
  const int n = snprintf(caminho, sizeof(caminho), "%s%s", (nome[0] == '/') ? "" : "/", nome);
  if (n <= 0 || n >= (int)sizeof(caminho)) return false;

  //  Confere-se antes de abrir: abrir o que não existe enche a série de avisos.
  if (!LittleFS.exists(caminho)) return false;

  File ficheiro = LittleFS.open(caminho, FILE_READ);
  if (!ficheiro) return false;

  tamanhoDoFicheiro = (uint32_t)ficheiro.size();
  bool leu = true;
  if (deslocamento < tamanhoDoFicheiro && capacidade > 0) {
    const size_t emFalta  = (size_t)(tamanhoDoFicheiro - deslocamento);
    const size_t quantos  = (emFalta < capacidade) ? emFalta : capacidade;
    leu   = ficheiro.seek(deslocamento, SeekSet) && (ficheiro.read(destino, quantos) == quantos);
    lidos = leu ? quantos : 0;
  }
  ficheiro.close();
  return leu;
}

// --- registo a registo, pela família e pelo UTC -----------------------------
//  A LEITURA POSICIONAL. Quem lê pede uma família, o UTC do primeiro registo e
//  quantos quer, e recebe os registos seguidos, já sem cabeçalho, cada um com
//  o tamanho da família. NÃO PRECISA DE SABER QUE OS FICHEIROS SÃO MENSAIS:
//  quando o pedido passa o fim de um mês, a leitura continua no seguinte.
//
//  O UTC pedido arredonda-se para baixo, para o intervalo da família: pedir as
//  10:07 do energia dá o registo das 10:05.
//
//  O que não existe vem a 0xFF, que é a ausência dos ficheiros: um mês sem
//  ficheiro, as posições depois do fim de um ficheiro, e um ficheiro cujo
//  cabeçalho não bate — que a gravação ainda não pôs de quarentena e que, até
//  lá, não se lê como se fosse bom.
//
//  NÃO SE LÊ O FUTURO. A leitura para no registo do instante atual, e o lidos
//  diz quantos saíram: menos do que os pedidos quer dizer que se chegou a
//  agora. Também para na capacidade de quem pede.
//
//  Falso, com nada lido, se a família não existir, se a flash não estiver
//  montada, se não houver hora ou se o UTC pedido não for positivo. Falso
//  também se uma leitura falhar a meio, e aí o lidos diz até onde se chegou.
//
//  É a peça de que a reconstrução precisa, e a que a /api/ler vai usar.
bool armazenamentoLerRegistos(FamiliaDeRegisto familia, int64_t desdeUtc, uint16_t quantos,
                              uint8_t* destino, size_t capacidade, uint16_t& lidos) {
  lidos = 0;
  const uint8_t f = (uint8_t)familia;
  if (f >= NUMERO_DE_FAMILIAS_DE_REGISTO || destino == nullptr || desdeUtc <= 0 ||
      !armazenamentoMontada) {
    return false;
  }
  const int64_t agora = relogioAgora();
  if (agora <= 0) return false;

  const uint8_t tamanho   = ARMAZENAMENTO_FAMILIAS[f].tamanhoDoRegisto;
  const int64_t intervalo = ARMAZENAMENTO_FAMILIAS[f].intervaloEmSegundos;

  const size_t cabem = capacidade / tamanho;
  if ((size_t)quantos > cabem) quantos = (uint16_t)cabem;

  int64_t utc = desdeUtc - desdeUtc % intervalo;

  while (lidos < quantos && utc <= agora) {
    uint16_t ano    = 0;
    uint8_t  mes    = 0;
    int64_t  inicio = 0;
    uint8_t  dias   = 0;
    armazenamentoMesDoUtc(utc, ano, mes, inicio, dias);
    const int64_t fimDoMes = inicio + (int64_t)dias * 86400LL;

    //  Quantos registos deste mês se leem nesta volta: até ao fim do mês, até
    //  agora e até ao que falta pedir.
    int64_t nesteMes = (fimDoMes - utc) / intervalo;
    const int64_t ateAgora = (agora - utc) / intervalo + 1;
    if (ateAgora < nesteMes) nesteMes = ateAgora;
    if ((int64_t)(quantos - lidos) < nesteMes) nesteMes = (int64_t)(quantos - lidos);
    if (nesteMes <= 0) break;

    uint8_t* alvo = destino + (size_t)lidos * tamanho;
    memset(alvo, 0xFF, (size_t)nesteMes * tamanho);

    char nome[ARMAZENAMENTO_TAMANHO_DO_NOME];
    const bool temNome =
        armazenamentoNomeDoFicheiro(nome, sizeof(nome), f, armazenamentoIndiceDoMes(ano, mes));

    if (temNome && LittleFS.exists(nome)) {
      File ficheiro = LittleFS.open(nome, FILE_READ);
      if (!ficheiro) return false;

      const int64_t tamanhoDoFicheiro = (int64_t)ficheiro.size();
      uint8_t esperado[ARMAZENAMENTO_TAMANHO_DO_CABECALHO];
      uint8_t lido[ARMAZENAMENTO_TAMANHO_DO_CABECALHO];
      armazenamentoMontarCabecalho(esperado, f, inicio);

      const bool bate =
          tamanhoDoFicheiro >= ARMAZENAMENTO_TAMANHO_DO_CABECALHO &&
          ficheiro.read(lido, ARMAZENAMENTO_TAMANHO_DO_CABECALHO) ==
              ARMAZENAMENTO_TAMANHO_DO_CABECALHO &&
          armazenamentoCabecalhoBate(lido, esperado);

      if (bate) {
        const int64_t disponiveis =
            (tamanhoDoFicheiro - ARMAZENAMENTO_TAMANHO_DO_CABECALHO) / tamanho;
        const int64_t posicao = (utc - inicio) / intervalo;
        if (posicao < disponiveis) {
          int64_t aLer = disponiveis - posicao;
          if (aLer > nesteMes) aLer = nesteMes;
          const size_t bytes = (size_t)aLer * tamanho;
          const bool leu =
              ficheiro.seek((uint32_t)(ARMAZENAMENTO_TAMANHO_DO_CABECALHO + posicao * tamanho),
                            SeekSet) &&
              ficheiro.read(alvo, bytes) == bytes;
          if (!leu) {
            ficheiro.close();
            return false;
          }
        }
      }
      ficheiro.close();
    }

    lidos = (uint16_t)(lidos + nesteMes);
    utc += nesteMes * intervalo;
  }
  return true;
}

// ---------------------------------------------------------------------------
//  Logs e contadores
// ---------------------------------------------------------------------------

static void armazenamentoFalhou(uint8_t familia, uint8_t etapa) {
  const int32_t valor = (int32_t)familia * 100 + etapa;
  armazenamentoInterno.escritasFalhadas++;
  armazenamentoInterno.ultimaFalha     = valor;
  armazenamentoInterno.ultimaFalhaEmMs = agoraEmMs();
  armazenamentoUltimaEscritaFalhou     = true;
  registarLog(LOG_FALHA, LOG_ESCRITA_FALHOU, valor);
}

static void armazenamentoRecusar(uint8_t familia, uint8_t motivo) {
  armazenamentoInterno.recusados++;
  registarLog(LOG_AVISO, LOG_REGISTO_RECUSADO, (int32_t)familia * 100 + motivo);
}

// ---------------------------------------------------------------------------
//  Apagar meses
// ---------------------------------------------------------------------------

//  O ficheiro do mês e a quarentena dele, se houver. Morrem juntos.
static void armazenamentoApagarMes(uint8_t familia, int32_t indiceDoMes) {
  char nome[ARMAZENAMENTO_TAMANHO_DO_NOME];
  if (!armazenamentoNomeDoFicheiro(nome, sizeof(nome), familia, indiceDoMes)) return;
  LittleFS.remove(nome);

  char quarentena[ARMAZENAMENTO_TAMANHO_DO_NOME];
  const int n = snprintf(quarentena, sizeof(quarentena), "%s.quarentena", nome);
  if (n > 0 && n < (int)sizeof(quarentena) && LittleFS.exists(quarentena)) {
    LittleFS.remove(quarentena);
  }
}

//  Ao nascer o mês de um rotativo, os meses dessa família com doze ou mais de
//  idade saem. Corre só nesse momento: é quando um mês fica velho, e um
//  aparelho desligado meses a fio apanha-os todos de uma vez ao voltar.
static void armazenamentoExpirar(uint8_t familia, int32_t indiceNovo) {
  if (!ARMAZENAMENTO_FAMILIAS[familia].rotativo) return;

  //  Primeiro recolhem-se, depois apagam-se: apagar a meio da listagem de uma
  //  pasta é pedir para saltar entradas.
  static const uint8_t MAXIMO = 24;
  int32_t  velhos[MAXIMO];
  uint8_t  quantos = 0;

  File pasta = LittleFS.open("/");
  if (!pasta) return;
  File entrada = pasta.openNextFile();
  while (entrada && quantos < MAXIMO) {
    uint8_t f      = 0;
    int32_t indice = 0;
    if (!entrada.isDirectory() && armazenamentoInterpretarNome(entrada.name(), f, indice) &&
        f == familia && indice <= indiceNovo - ARMAZENAMENTO_MESES_DOS_ROTATIVOS) {
      velhos[quantos++] = indice;
    }
    entrada.close();
    entrada = pasta.openNextFile();
  }
  pasta.close();

  for (uint8_t i = 0; i < quantos; i++) {
    armazenamentoApagarMes(familia, velhos[i]);
    armazenamentoInterno.ficheirosExpirados++;
    registarLog(LOG_NOTA, LOG_FICHEIRO_EXPIRADO, armazenamentoValorDoMes(familia, velhos[i]));
  }
}

// ---------------------------------------------------------------------------
//  O espaço
// ---------------------------------------------------------------------------

static void armazenamentoMedirEspaco() {
  const uint32_t total   = (uint32_t)LittleFS.totalBytes();
  const uint32_t ocupado = (uint32_t)LittleFS.usedBytes();
  const uint32_t livre   = (ocupado < total) ? total - ocupado : 0;

  armazenamentoInterno.bytesTotais   = total;
  armazenamentoInterno.bytesOcupados = ocupado;
  armazenamentoInterno.bytesLivres   = livre;
  armazenamentoInterno.livreEmDecimasDePercentagem =
      (total > 0) ? (uint16_t)(((uint64_t)livre * 1000ULL) / total) : 0;
  armazenamentoInterno.ocupadoEmDecimasDePercentagem =
      (total > 0) ? (uint16_t)(1000 - armazenamentoInterno.livreEmDecimasDePercentagem) : 0;
  armazenamentoInterno.abaixoDaReserva  = (livre < armazenamentoReservaPara(total));
  armazenamentoInterno.espacoMedidoEmMs = agoraEmMs();
}

//  Abaixo da reserva, apaga-se um mês e mede-se outra vez, até voltar acima.
//  Pela ordem da especificação:
//    1. o mês mais antigo do energia, que é o único que só sai por espaço;
//    2. se o energia não tiver mais nenhum, o mês mais antigo dos rotativos.
//  O mês mais recente de cada família nunca sai: é o que está a ser escrito.
//
//  Sem nada que se possa apagar, fica-se abaixo da reserva e diz-se na
//  situação. Continua a gravar-se enquanto houver onde.
static void armazenamentoRodarPorEspaco() {
  armazenamentoSemEspaco = false;

  for (uint8_t volta = 0; volta < ARMAZENAMENTO_MAXIMO_DE_ROTACOES_POR_PASSAGEM; volta++) {
    if (!armazenamentoInterno.abaixoDaReserva) return;

    //  Primeira passagem pela pasta: o mês mais recente e o mais antigo de
    //  cada família.
    int32_t maisRecente[NUMERO_DE_FAMILIAS_DE_REGISTO];
    int32_t maisAntigo[NUMERO_DE_FAMILIAS_DE_REGISTO];
    for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
      maisRecente[f] = -1;
      maisAntigo[f]  = -1;
    }

    File pasta = LittleFS.open("/");
    if (!pasta) return;
    File entrada = pasta.openNextFile();
    while (entrada) {
      uint8_t f      = 0;
      int32_t indice = 0;
      if (!entrada.isDirectory() && armazenamentoInterpretarNome(entrada.name(), f, indice)) {
        if (maisRecente[f] < 0 || indice > maisRecente[f]) maisRecente[f] = indice;
        if (maisAntigo[f] < 0 || indice < maisAntigo[f]) maisAntigo[f] = indice;
      }
      entrada.close();
      entrada = pasta.openNextFile();
    }
    pasta.close();

    //  A escolha. Um mês só é candidato se não for o mais recente da família.
    int16_t escolhida = -1;
    int32_t indice    = 0;
    if (maisAntigo[FAMILIA_ENERGIA] >= 0 &&
        maisAntigo[FAMILIA_ENERGIA] < maisRecente[FAMILIA_ENERGIA]) {
      escolhida = FAMILIA_ENERGIA;
      indice    = maisAntigo[FAMILIA_ENERGIA];
    } else {
      for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
        if (!ARMAZENAMENTO_FAMILIAS[f].rotativo) continue;
        if (maisAntigo[f] < 0 || maisAntigo[f] >= maisRecente[f]) continue;
        if (escolhida < 0 || maisAntigo[f] < indice) {
          escolhida = f;
          indice    = maisAntigo[f];
        }
      }
    }

    if (escolhida < 0) {
      armazenamentoSemEspaco = true;
      return;
    }

    armazenamentoApagarMes((uint8_t)escolhida, indice);
    armazenamentoInterno.rotacoesPorEspaco++;
    registarLog(LOG_AVISO, LOG_ROTACAO_POR_ESPACO,
                armazenamentoValorDoMes((uint8_t)escolhida, indice));
    armazenamentoMedirEspaco();
  }
}

// ---------------------------------------------------------------------------
//  A escrita de um registo
// ---------------------------------------------------------------------------

//  O que enche os buracos: 0xFF, aos bocados de 256 B, para um mês criado a
//  meio — centenas de KB no elétrico — não pedir um buffer do tamanho dele.
//
//  NENHUMA FUNÇÃO DESTE FICHEIRO LEVA UM File NA ASSINATURA: o IDE gera os
//  protótipos num sítio onde o tipo ainda não existe, e não compilava. O File
//  nasce e morre dentro de cada função.
static uint8_t armazenamentoVazio[256];

static bool armazenamentoEscreverRegisto(const RegistoParaGravar& registo) {
  const uint8_t familia = (uint8_t)registo.familia;

  if (familia >= NUMERO_DE_FAMILIAS_DE_REGISTO) {
    armazenamentoRecusar(familia, ARMAZENAMENTO_MOTIVO_FAMILIA);
    return false;
  }
  if (registo.utc <= 0) {
    armazenamentoRecusar(familia, ARMAZENAMENTO_MOTIVO_SEM_HORA);
    return false;
  }

  const uint8_t tamanho   = ARMAZENAMENTO_FAMILIAS[familia].tamanhoDoRegisto;
  const int64_t intervalo = ARMAZENAMENTO_FAMILIAS[familia].intervaloEmSegundos;
  if (registo.tamanho != tamanho) {
    armazenamentoRecusar(familia, ARMAZENAMENTO_MOTIVO_TAMANHO);
    return false;
  }

  uint16_t ano    = 0;
  uint8_t  mes    = 0;
  int64_t  inicio = 0;
  uint8_t  dias   = 0;
  armazenamentoMesDoUtc(registo.utc, ano, mes, inicio, dias);
  const int32_t indiceDoMes = armazenamentoIndiceDoMes(ano, mes);
  const int64_t posicao     = (registo.utc - inicio) / intervalo;

  char nome[ARMAZENAMENTO_TAMANHO_DO_NOME];
  if (!armazenamentoNomeDoFicheiro(nome, sizeof(nome), familia, indiceDoMes)) {
    armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_ABRIR);
    return false;
  }

  uint8_t esperado[ARMAZENAMENTO_TAMANHO_DO_CABECALHO];
  armazenamentoMontarCabecalho(esperado, familia, inicio);

  // --- abrir o que existe, ou pô-lo de lado ---------------------------------
  File    ficheiro;
  int64_t tamanhoAtual = 0;
  bool    criado       = false;

  if (LittleFS.exists(nome)) {
    ficheiro = LittleFS.open(nome, "r+");
    if (!ficheiro) {
      armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_ABRIR);
      return false;
    }
    tamanhoAtual = (int64_t)ficheiro.size();

    uint8_t lido[ARMAZENAMENTO_TAMANHO_DO_CABECALHO];
    const bool bate =
        tamanhoAtual >= ARMAZENAMENTO_TAMANHO_DO_CABECALHO &&
        ficheiro.read(lido, ARMAZENAMENTO_TAMANHO_DO_CABECALHO) ==
            ARMAZENAMENTO_TAMANHO_DO_CABECALHO &&
        armazenamentoCabecalhoBate(lido, esperado);

    if (!bate) {
      ficheiro.close();
      char quarentena[ARMAZENAMENTO_TAMANHO_DO_NOME];
      const int n = snprintf(quarentena, sizeof(quarentena), "%s.quarentena", nome);
      if (n <= 0 || n >= (int)sizeof(quarentena) || !LittleFS.rename(nome, quarentena)) {
        armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_QUARENTENA);
        return false;
      }
      //  Não é falha da escrita, que continua num ficheiro novo: diz-se, e
      //  segue-se.
      registarLog(LOG_AVISO, LOG_ESCRITA_FALHOU,
                  (int32_t)familia * 100 + ARMAZENAMENTO_ETAPA_CABECALHO);
      tamanhoAtual = 0;
    }
  }

  // --- ou criar ---------------------------------------------------------------
  if (!ficheiro) {
    ficheiro = LittleFS.open(nome, FILE_WRITE);
    if (!ficheiro) {
      armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_CRIAR);
      return false;
    }
    if (ficheiro.write(esperado, ARMAZENAMENTO_TAMANHO_DO_CABECALHO) !=
        ARMAZENAMENTO_TAMANHO_DO_CABECALHO) {
      ficheiro.close();
      LittleFS.remove(nome);
      armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_CRIAR);
      return false;
    }
    //  O tamanho de um ficheiro acabado de escrever não se pede ao ficheiro:
    //  ainda não chegou ao sistema de ficheiros. Sabe-se: é o cabeçalho.
    tamanhoAtual = ARMAZENAMENTO_TAMANHO_DO_CABECALHO;
    criado       = true;
  }

  // --- encher até à posição ---------------------------------------------------
  //  Um resto que não chegue a registo inteiro conta como por escrever, e
  //  fica por baixo do enchimento.
  int64_t ocupadas = (tamanhoAtual - ARMAZENAMENTO_TAMANHO_DO_CABECALHO) / tamanho;
  if (ocupadas < 0) ocupadas = 0;

  if (posicao > ocupadas) {
    const int64_t emFalta = posicao - ocupadas;
    bool          encheu  = ficheiro.seek(
        (uint32_t)(ARMAZENAMENTO_TAMANHO_DO_CABECALHO + ocupadas * tamanho), SeekSet);

    int64_t porEncher = emFalta * tamanho;
    while (encheu && porEncher > 0) {
      const size_t bocado = (porEncher > (int64_t)sizeof(armazenamentoVazio))
                                ? sizeof(armazenamentoVazio)
                                : (size_t)porEncher;
      encheu = (ficheiro.write(armazenamentoVazio, bocado) == bocado);
      porEncher -= (int64_t)bocado;
    }

    if (!encheu) {
      ficheiro.close();
      armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_ENCHER);
      return false;
    }
    armazenamentoInterno.posicoesSemDados += (uint32_t)emFalta;
    registarLog(LOG_NOTA, LOG_POSICOES_SEM_DADOS,
                armazenamentoValorDasPosicoes(familia, emFalta));
  }

  // --- o registo ---------------------------------------------------------------
  if (!ficheiro.seek((uint32_t)(ARMAZENAMENTO_TAMANHO_DO_CABECALHO + posicao * tamanho),
                     SeekSet)) {
    ficheiro.close();
    armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_POSICIONAR);
    return false;
  }
  if (ficheiro.write(registo.bytes, tamanho) != tamanho) {
    ficheiro.close();
    armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_ESCREVER);
    return false;
  }

  //  O fecho é o sync: é aqui que o registo fica a salvo.
  ficheiro.close();

  //  O fecho não devolve erro nenhum. Confere-se pelo tamanho, que só avança
  //  se o sync chegou ao fim.
  const int64_t minimo = ARMAZENAMENTO_TAMANHO_DO_CABECALHO + (posicao + 1) * tamanho;
  File conferencia = LittleFS.open(nome, FILE_READ);
  const int64_t final = conferencia ? (int64_t)conferencia.size() : -1;
  if (conferencia) conferencia.close();
  if (final < minimo) {
    armazenamentoFalhou(familia, ARMAZENAMENTO_ETAPA_FECHAR);
    return false;
  }

  // --- correu bem ---------------------------------------------------------------
  const int64_t agora = agoraEmMs();
  armazenamentoInterno.familias[familia].ultimoUtc   = registo.utc;
  armazenamentoInterno.familias[familia].gravadoEmMs = agora;
  armazenamentoInterno.familias[familia].registos++;
  armazenamentoInterno.ultimaGravacaoEmMs = agora;
  armazenamentoUltimaEscritaFalhou        = false;

  if (criado) {
    armazenamentoInterno.ficheirosCriados++;
    registarLog(LOG_NOTA, LOG_FICHEIRO_CRIADO, armazenamentoValorDoMes(familia, indiceDoMes));
    armazenamentoExpirar(familia, indiceDoMes);
  }
  return true;
}

// ---------------------------------------------------------------------------
//  A montagem
// ---------------------------------------------------------------------------
//  O LittleFS SÓ SABE QUAL É A PARTIÇÃO DEPOIS DE UM begin(): antes disso não
//  tem nome, e o format() procura uma partição do subtipo littlefs, que a
//  nossa não é — falha sem formatar nada. Por isso monta-se primeiro; um
//  begin() que falhe deixa o nome posto na mesma, e o format() seguinte
//  acerta.
//
//  Corre no início da tarefa, antes de alguém ter ficheiros abertos: é a única
//  altura em que se pode formatar com segurança.

static void armazenamentoMontar() {
  //  A reposição total formata antes da montagem normal. Desmonta-se no fim,
  //  para a montagem partir do zero.
  if (configuracaoAmbitoDoArranque() == REPOR_TUDO) {
    LittleFS.begin(false);
    const bool formatou = LittleFS.format();
    LittleFS.end();

    armazenamentoInterno.formatacaoDaReposicaoFalhou = !formatou;
    if (formatou) {
      registarLog(LOG_AVISO, LOG_FLASH_FORMATADA, 0);
    } else {
      registarLog(LOG_FALHA, LOG_FORMATACAO_FALHOU, 0);
    }
  }

  if (LittleFS.begin(false)) {
    armazenamentoInterno.montagem = MONTAGEM_FEITA;
  } else if (LittleFS.format() && LittleFS.begin(false)) {
    //  Não montou: ou é a primeira vez, ou está estragado. Formatar é a única
    //  saída, e é preferível a ficar sem sítio nenhum para gravar.
    registarLog(LOG_AVISO, LOG_FLASH_FORMATADA, 0);
    armazenamentoInterno.montagem = MONTAGEM_FEITA_DEPOIS_DE_FORMATAR;
  } else {
    registarLog(LOG_FALHA, LOG_FORMATACAO_FALHOU, 0);
    armazenamentoInterno.montagem = MONTAGEM_FALHOU;
  }

  armazenamentoMontada = (armazenamentoInterno.montagem == MONTAGEM_FEITA ||
                          armazenamentoInterno.montagem == MONTAGEM_FEITA_DEPOIS_DE_FORMATAR);
}

// ---------------------------------------------------------------------------
//  Publicar
// ---------------------------------------------------------------------------

static SituacaoDoArmazenamento armazenamentoSituacao(int64_t agora) {
  if (!armazenamentoMontada) return ARMAZENAMENTO_SEM_FLASH;
  if (armazenamentoUltimaEscritaFalhou) return ARMAZENAMENTO_ESCRITA_FALHOU;
  if (armazenamentoSemEspaco) return ARMAZENAMENTO_SEM_ESPACO;
  if (armazenamentoInterno.ultimaGravacaoEmMs == 0 ||
      (agora - armazenamentoInterno.ultimaGravacaoEmMs) > ARMAZENAMENTO_SILENCIO_EM_MS) {
    return ARMAZENAMENTO_SEM_REGISTOS;
  }
  return ARMAZENAMENTO_A_GRAVAR;
}

static void armazenamentoPublicar() {
  armazenamentoInterno.situacao    = armazenamentoSituacao(agoraEmMs());
  armazenamentoInterno.descartados = armazenamentoLerDescartados();
  armazenamentoInterno.naFila =
      (armazenamentoFila != nullptr) ? (uint16_t)uxQueueMessagesWaiting(armazenamentoFila) : 0;
  armazenamentoEstado.publicar(armazenamentoInterno);
}

// ---------------------------------------------------------------------------
//  Os descartes, nos logs
// ---------------------------------------------------------------------------
//  Um episódio começa no primeiro descarte e acaba quando a fila esvazia.

static uint32_t armazenamentoDescartesVistos      = 0;
static uint32_t armazenamentoDescartesNoInicio    = 0;
static bool     armazenamentoEmEpisodioDeDescarte = false;

static void armazenamentoVigiarDescartes() {
  const uint32_t descartados = armazenamentoLerDescartados();

  if (descartados != armazenamentoDescartesVistos) {
    if (!armazenamentoEmEpisodioDeDescarte) {
      armazenamentoEmEpisodioDeDescarte = true;
      armazenamentoDescartesNoInicio    = armazenamentoDescartesVistos;
      registarLog(LOG_AVISO, LOG_REGISTOS_DESCARTADOS, (int32_t)ARMAZENAMENTO_LUGARES_DA_FILA);
    }
    armazenamentoDescartesVistos = descartados;
  }

  if (armazenamentoEmEpisodioDeDescarte && armazenamentoFila != nullptr &&
      uxQueueMessagesWaiting(armazenamentoFila) == 0) {
    armazenamentoEmEpisodioDeDescarte = false;
    registarLog(LOG_AVISO, LOG_DESCARTES_TERMINARAM,
                (int32_t)(armazenamentoDescartesVistos - armazenamentoDescartesNoInicio));
  }
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void armazenamentoTarefa(void* /*parametro*/) {
  armazenamentoMontar();

  int64_t ultimaMedicao = 0;
  if (armazenamentoMontada) {
    armazenamentoMedirEspaco();
    armazenamentoRodarPorEspaco();
    ultimaMedicao = agoraEmMs();
  }
  armazenamentoPublicar();

  for (;;) {
    //  Espreita primeiro e só depois tira: entre as duas, a fila não está
    //  vazia; depois de tirar, há um registo na mão. O "já salvei" nunca
    //  apanha um registo a meio do caminho.
    //
    //  O que se tira pode não ser o que se espreitou — com a fila cheia, quem
    //  entrega pode ter descartado esse entretanto. Escreve-se o que se tirou.
    RegistoParaGravar registo;
    if (armazenamentoFila != nullptr &&
        xQueuePeek(armazenamentoFila, &registo,
                   pdMS_TO_TICKS(ARMAZENAMENTO_CADENCIA_EM_MS)) == pdTRUE) {
      const uint16_t naFila = (uint16_t)uxQueueMessagesWaiting(armazenamentoFila);
      if (naFila > armazenamentoInterno.maximoNaFila) {
        armazenamentoInterno.maximoNaFila = naFila;
      }

      armazenamentoAEscrever = true;
      if (xQueueReceive(armazenamentoFila, &registo, 0) == pdTRUE) {
        if (armazenamentoMontada) {
          armazenamentoEscreverRegisto(registo);
        } else {
          armazenamentoInterno.perdidosSemFlash++;
        }
      }
      armazenamentoAEscrever = false;
    } else if (armazenamentoFila == nullptr) {
      vTaskDelay(pdMS_TO_TICKS(ARMAZENAMENTO_CADENCIA_EM_MS));
    }

    armazenamentoVigiarDescartes();

    const int64_t agora = agoraEmMs();
    if (armazenamentoMontada &&
        (agora - ultimaMedicao) >= ARMAZENAMENTO_PERIODO_DA_MEDICAO_EM_MS) {
      armazenamentoMedirEspaco();
      armazenamentoRodarPorEspaco();
      ultimaMedicao = agora;
    }

    armazenamentoPublicar();
  }
}

// ---------------------------------------------------------------------------
//  Nomes
// ---------------------------------------------------------------------------
//  Sem acentos: isto sai pela porta série. A da situação é pública, para quem
//  mostra a situação do produto.

const char* armazenamentoNomeDaSituacao(uint8_t situacao) {
  switch ((SituacaoDoArmazenamento)situacao) {
    case ARMAZENAMENTO_POR_ARRANCAR:   return "por arrancar";
    case ARMAZENAMENTO_SEM_FLASH:      return "sem flash";
    case ARMAZENAMENTO_ESCRITA_FALHOU: return "escrita falhou";
    case ARMAZENAMENTO_SEM_ESPACO:     return "sem espaco";
    case ARMAZENAMENTO_SEM_REGISTOS:   return "sem registos";
    case ARMAZENAMENTO_A_GRAVAR:       return "a gravar";
  }
  return "?";
}

static const char* armazenamentoNomeDaMontagem(uint8_t montagem) {
  switch ((MontagemDaFlash)montagem) {
    case MONTAGEM_POR_FAZER:                return "por fazer";
    case MONTAGEM_FEITA:                    return "montada";
    case MONTAGEM_FEITA_DEPOIS_DE_FORMATAR: return "montada depois de formatar";
    case MONTAGEM_FALHOU:                   return "falhou";
  }
  return "?";
}

static const char* armazenamentoNomeDaEtapa(uint8_t etapa) {
  switch (etapa) {
    case ARMAZENAMENTO_ETAPA_ABRIR:      return "abrir";
    case ARMAZENAMENTO_ETAPA_CABECALHO:  return "cabecalho nao bate, posto de quarentena";
    case ARMAZENAMENTO_ETAPA_QUARENTENA: return "quarentena";
    case ARMAZENAMENTO_ETAPA_CRIAR:      return "criar";
    case ARMAZENAMENTO_ETAPA_ENCHER:     return "encher a 0xFF";
    case ARMAZENAMENTO_ETAPA_POSICIONAR: return "posicionar";
    case ARMAZENAMENTO_ETAPA_ESCREVER:   return "escrever";
    case ARMAZENAMENTO_ETAPA_FECHAR:     return "fechar (tamanho nao avancou)";
  }
  return "?";
}

static const char* armazenamentoNomeDoMotivo(uint8_t motivo) {
  switch (motivo) {
    case ARMAZENAMENTO_MOTIVO_SEM_HORA: return "sem hora";
    case ARMAZENAMENTO_MOTIVO_FAMILIA:  return "familia desconhecida";
    case ARMAZENAMENTO_MOTIVO_TAMANHO:  return "tamanho errado";
  }
  return "?";
}

static const char* armazenamentoNomeDaFamilia(uint8_t familia) {
  if (familia >= NUMERO_DE_FAMILIAS_DE_REGISTO) return nullptr;
  return ARMAZENAMENTO_FAMILIAS[familia].prefixo;
}

// ---------------------------------------------------------------------------
//  Mostrar
// ---------------------------------------------------------------------------
//  As grandezas são o espaço livre, em bytes e em percentagem, que a página e
//  o ecrã podem vir a querer. A situação e o resto são diagnóstico.

static constexpr DescritorDeCampo ARMAZENAMENTO_CAMPOS[] = {
    {"flash livre",            "Flash livre",             MOSTRAR_NA_API, FORMA_NUMERO, 0, "B"},
    {"flash livre percentagem", "Flash livre (percentagem)", MOSTRAR_NA_API, FORMA_NUMERO, 1, "%"}};

static_assert(nomesCabem(ARMAZENAMENTO_CAMPOS),
              "uma chave do armazenamento passa do LARGURA_DO_NOME (vocabulario.h)");

//  Um UTC em ISO, ou a palavra que diz que não há. Zero não é uma data.
static void armazenamentoEscreverUtc(Escritor& e, const char* nome, int64_t utc) {
  char texto[32];
  if (utc == 0 || !relogioFormatarIsoUtc(utc, texto, sizeof(texto))) {
    escreverAusente(e, nome);
    return;
  }
  escreverTexto(e, nome, texto);
}

//  Há quanto tempo, a partir de um instante do agoraEmMs(). Zero é nunca.
static void armazenamentoEscreverHa(Escritor& e, const char* nome, int64_t instanteEmMs) {
  if (instanteEmMs == 0) {
    escreverAusente(e, nome);
    return;
  }
  char texto[LARGURA_DA_DURACAO];
  formatarDuracao(agoraEmMs() - instanteEmMs, texto, sizeof(texto));
  escreverTexto(e, nome, texto);
}

void armazenamentoMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, armazenamentoHandle, PILHA_DO_ARMAZENAMENTO);

  EstadoArmazenamento a = {};
  armazenamentoLer(a);

  // --- as grandezas ---------------------------------------------------------
  const bool medido = (a.espacoMedidoEmMs != 0);
  mostrarCampo(e, ARMAZENAMENTO_CAMPOS[0], medido, (int64_t)a.bytesLivres, nullptr,
               a.espacoMedidoEmMs);
  mostrarCampo(e, ARMAZENAMENTO_CAMPOS[1], medido, (int64_t)a.livreEmDecimasDePercentagem,
               nullptr, a.espacoMedidoEmMs);

  // --- situação ---------------------------------------------------------------
  escreverTexto(e, "situacao", armazenamentoNomeDaSituacao(a.situacao));
  escreverTexto(e, "montagem", armazenamentoNomeDaMontagem(a.montagem));
  if (configuracaoAmbitoDoArranque() == REPOR_TUDO) {
    escreverBooleano(e, "formatacao da reposicao falhou", a.formatacaoDaReposicaoFalhou);
  }
  escreverBooleano(e, "ja salvou", armazenamentoJaSalvou());
  armazenamentoEscreverHa(e, "ultima gravacao ha", a.ultimaGravacaoEmMs);

  // --- espaço -----------------------------------------------------------------
  abrirObjeto(e, "espaco");
  if (medido) {
    escreverInteiro(e, "total (B)", (int64_t)a.bytesTotais);
    escreverInteiro(e, "ocupado (B)", (int64_t)a.bytesOcupados);
    escreverInteiro(e, "livre (B)", (int64_t)a.bytesLivres);
    escreverReal(e, "ocupado (%)", (double)a.ocupadoEmDecimasDePercentagem / 10.0, 1);
    escreverReal(e, "livre (%)", (double)a.livreEmDecimasDePercentagem / 10.0, 1);
    escreverInteiro(e, "reserva (B)", (int64_t)armazenamentoReservaPara(a.bytesTotais));
    escreverBooleano(e, "abaixo da reserva", a.abaixoDaReserva);
    armazenamentoEscreverHa(e, "medido ha", a.espacoMedidoEmMs);
  } else {
    escreverAusente(e, "total (B)");
  }
  fecharObjeto(e);

  // --- fila -------------------------------------------------------------------
  abrirObjeto(e, "fila");
  escreverInteiro(e, "na fila", (int64_t)a.naFila);
  escreverInteiro(e, "maximo visto", (int64_t)a.maximoNaFila);
  escreverInteiro(e, "capacidade", (int64_t)ARMAZENAMENTO_LUGARES_DA_FILA);
  escreverInteiro(e, "descartados", (int64_t)a.descartados);
  fecharObjeto(e);

  // --- famílias ---------------------------------------------------------------
  //  Só as que já gravaram alguma coisa: as do outro mundo nunca aparecem.
  abrirObjeto(e, "familias");
  for (uint8_t f = 0; f < NUMERO_DE_FAMILIAS_DE_REGISTO; f++) {
    const GravacaoDaFamilia& g = a.familias[f];
    if (g.registos == 0) continue;
    abrirObjeto(e, ARMAZENAMENTO_FAMILIAS[f].prefixo);
    armazenamentoEscreverUtc(e, "ultima posicao", g.ultimoUtc);
    armazenamentoEscreverHa(e, "gravado ha", g.gravadoEmMs);
    escreverInteiro(e, "registos", (int64_t)g.registos);
    fecharObjeto(e);
  }
  fecharObjeto(e);

  // --- contadores -------------------------------------------------------------
  abrirObjeto(e, "desde o arranque");
  escreverInteiro(e, "ficheiros criados", (int64_t)a.ficheirosCriados);
  escreverInteiro(e, "posicoes sem dados", (int64_t)a.posicoesSemDados);
  escreverInteiro(e, "rotacoes por espaco", (int64_t)a.rotacoesPorEspaco);
  escreverInteiro(e, "ficheiros expirados", (int64_t)a.ficheirosExpirados);
  escreverInteiro(e, "recusados", (int64_t)a.recusados);
  escreverInteiro(e, "perdidos sem flash", (int64_t)a.perdidosSemFlash);
  escreverInteiro(e, "escritas falhadas", (int64_t)a.escritasFalhadas);
  fecharObjeto(e);

  // --- a última falha ---------------------------------------------------------
  if (a.ultimaFalha != 0) {
    char texto[64];
    const uint8_t     familia = (uint8_t)(a.ultimaFalha / 100);
    const char*       nome    = armazenamentoNomeDaFamilia(familia);
    snprintf(texto, sizeof(texto), "%s: %s", nome != nullptr ? nome : "?",
             armazenamentoNomeDaEtapa((uint8_t)(a.ultimaFalha % 100)));
    escreverTexto(e, "ultima falha", texto);
    armazenamentoEscreverHa(e, "ultima falha ha", a.ultimaFalhaEmMs);
  } else {
    escreverAusente(e, "ultima falha");
  }
}

// ---------------------------------------------------------------------------
//  Listar
// ---------------------------------------------------------------------------
//  A pasta inteira, cada ficheiro com o seu tamanho, e o espaço como esta
//  tarefa o mediu. Corre na tarefa de quem pede.
//
//  LISTA TODOS OS FICHEIROS, a configuração incluída: o nome e o tamanho não
//  são segredo, e ver um temporário esquecido ou uma quarentena é diagnóstico.
//  Ler é que é só os de dados.
//
//  Sai como OBJETO e não como lista: cada ficheiro é um campo nome -> tamanho,
//  porque o Escritor só escreve pares. Lê-se bem na consola e é JSON válido.
//
//  Sem tranca, como a leitura. A pasta fica aberta enquanto se escreve para o
//  escritor, que pode estar a enviar pela rede; um mês apagado nesse intervalo
//  pode faltar ou sobrar na lista, o que numa listagem não tem importância.
void armazenamentoListarFicheiros(Escritor& e) {
  if (!armazenamentoMontada) {
    escreverErro(e, 503, "flash por montar");
    return;
  }

  EstadoArmazenamento a = {};
  armazenamentoLer(a);

  abrirObjeto(e, "espaco");
  if (a.espacoMedidoEmMs != 0) {
    escreverInteiro(e, "total (B)", (int64_t)a.bytesTotais);
    escreverInteiro(e, "ocupado (B)", (int64_t)a.bytesOcupados);
    escreverInteiro(e, "livre (B)", (int64_t)a.bytesLivres);
    escreverReal(e, "livre (%)", (double)a.livreEmDecimasDePercentagem / 10.0, 1);
    escreverInteiro(e, "reserva (B)", (int64_t)armazenamentoReservaPara(a.bytesTotais));
    armazenamentoEscreverHa(e, "medido ha", a.espacoMedidoEmMs);
  } else {
    escreverAusente(e, "total (B)");
  }
  fecharObjeto(e);

  abrirObjeto(e, "ficheiros");
  File pasta = LittleFS.open("/");
  if (pasta && pasta.isDirectory()) {
    File entrada = pasta.openNextFile();
    while (entrada) {
      if (!entrada.isDirectory()) escreverInteiro(e, entrada.name(), (int64_t)entrada.size());
      entrada.close();
      entrada = pasta.openNextFile();
    }
  }
  if (pasta) pasta.close();
  fecharObjeto(e);
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  Puros: só o valor, sem estados nem trancas, porque correm na tarefa de quem
//  pede a lista. Sem acentos, que isto sai pela série.

//  família × 1000000 + AAAAMM -> "mono-eletrico 2026-10"
static void armazenamentoTraduzirMes(int32_t valor, char* destino, size_t tamanho) {
  const uint8_t familia = (uint8_t)(valor / 1000000);
  const int32_t aaaamm  = valor % 1000000;
  const char*   nome    = armazenamentoNomeDaFamilia(familia);
  if (nome != nullptr) {
    snprintf(destino, tamanho, "%s %04ld-%02ld", nome, (long)(aaaamm / 100),
             (long)(aaaamm % 100));
  } else {
    snprintf(destino, tamanho, "familia %u %04ld-%02ld", (unsigned)familia,
             (long)(aaaamm / 100), (long)(aaaamm % 100));
  }
}

//  família × 1000000 + posições -> "mono-eletrico, 2 posicoes a 0xFF
//  (+0000:00:02:00.000)". O tempo é o das posições pelo intervalo da família,
//  que é constante da tabela: o tradutor continua puro.
static void armazenamentoTraduzirPosicoes(int32_t valor, char* destino, size_t tamanho) {
  const uint8_t familia  = (uint8_t)(valor / 1000000);
  const int32_t posicoes = valor % 1000000;
  const char*   nome     = armazenamentoNomeDaFamilia(familia);
  if (nome == nullptr) {
    snprintf(destino, tamanho, "familia %u, %ld posicoes a 0xFF", (unsigned)familia,
             (long)posicoes);
    return;
  }

  char duracao[LARGURA_DA_DURACAO];
  formatarDuracao((int64_t)posicoes * ARMAZENAMENTO_FAMILIAS[familia].intervaloEmSegundos *
                      1000LL,
                  duracao, sizeof(duracao));
  snprintf(destino, tamanho, "%s, %ld posicoes a 0xFF (%s)", nome, (long)posicoes, duracao);
}

static void armazenamentoTraduzirFalha(int32_t valor, char* destino, size_t tamanho) {
  const uint8_t familia = (uint8_t)(valor / 100);
  const char*   nome    = armazenamentoNomeDaFamilia(familia);
  snprintf(destino, tamanho, "%s: %s", nome != nullptr ? nome : "?",
           armazenamentoNomeDaEtapa((uint8_t)(valor % 100)));
}

static void armazenamentoTraduzirRecusa(int32_t valor, char* destino, size_t tamanho) {
  const uint8_t familia = (uint8_t)(valor / 100);
  const char*   nome    = armazenamentoNomeDaFamilia(familia);
  if (nome != nullptr) {
    snprintf(destino, tamanho, "%s: %s", nome,
             armazenamentoNomeDoMotivo((uint8_t)(valor % 100)));
  } else {
    snprintf(destino, tamanho, "familia %u: %s", (unsigned)familia,
             armazenamentoNomeDoMotivo((uint8_t)(valor % 100)));
  }
}

static void armazenamentoTraduzirFilaCheia(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "fila de %ld cheia: sai o mais antigo", (long)valor);
}

static void armazenamentoTraduzirPerdidos(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld registos perdidos", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void armazenamentoCriar() {
  armazenamentoEstado.iniciar();
  armazenamentoTrancaDosFicheiros = xSemaphoreCreateMutex();
  memset(armazenamentoVazio, 0xFF, sizeof(armazenamentoVazio));

  //  A fila vive em PSRAM; sem PSRAM, vai para a interna, que são 5 KB.
  const size_t bytesDaFila = (size_t)ARMAZENAMENTO_LUGARES_DA_FILA * sizeof(RegistoParaGravar);
  uint8_t* armazem = (uint8_t*)heap_caps_malloc(bytesDaFila, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (armazem != nullptr) {
    armazenamentoFila = xQueueCreateStatic(ARMAZENAMENTO_LUGARES_DA_FILA, sizeof(RegistoParaGravar),
                                           armazem, &armazenamentoControloDaFila);
  } else {
    armazenamentoFila = xQueueCreate(ARMAZENAMENTO_LUGARES_DA_FILA, sizeof(RegistoParaGravar));
  }

  logsRegistarTradutor(LOG_FICHEIRO_CRIADO,      armazenamentoTraduzirMes);
  logsRegistarTradutor(LOG_POSICOES_SEM_DADOS,   armazenamentoTraduzirPosicoes);
  logsRegistarTradutor(LOG_ROTACAO_POR_ESPACO,   armazenamentoTraduzirMes);
  logsRegistarTradutor(LOG_ESCRITA_FALHOU,       armazenamentoTraduzirFalha);
  logsRegistarTradutor(LOG_REGISTOS_DESCARTADOS, armazenamentoTraduzirFilaCheia);
  logsRegistarTradutor(LOG_DESCARTES_TERMINARAM, armazenamentoTraduzirPerdidos);
  logsRegistarTradutor(LOG_FICHEIRO_EXPIRADO,    armazenamentoTraduzirMes);
  logsRegistarTradutor(LOG_REGISTO_RECUSADO,     armazenamentoTraduzirRecusa);

  xTaskCreatePinnedToCore(armazenamentoTarefa, "armazenamento", PILHA_DO_ARMAZENAMENTO,
                          nullptr, PRIORIDADE_DO_ARMAZENAMENTO, &armazenamentoHandle,
                          NUCLEO_DO_ARMAZENAMENTO);
}
