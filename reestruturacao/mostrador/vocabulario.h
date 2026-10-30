// ============================================================================
//  vocabulario.h — Nomes e números partilhados
//  Contador Inteligente · Mostrador ESP32-S3
//
//  É FOLHA: toda a gente o usa, ele não usa ninguém. Só nomes e números.
//
//  Cada nome e cada número está escrito AQUI uma vez. Quem precisa dele refere
//  a constante; nunca o mesmo valor escrito à mão em dois sítios.
// ============================================================================

#pragma once

#include <stdint.h>

// ============================================================================
//  Identidade do firmware
// ============================================================================
//  A DATA NÃO ESTÁ COLADA À VERSÃO, e é decisão: o __DATE__ é escrito pelo
//  pré-processador no ato de compilar, e não pode mentir.
#define VERSAO_DO_FIRMWARE        "0.0.1"
#define DATA_DA_COMPILACAO        __DATE__ " " __TIME__

//  Em produção, os comandos de consola marcados "só em desenvolvimento" deixam
//  de existir. Esquecer de os marcar falha para o lado seguro: por omissão um
//  comando não é só de desenvolvimento, mas a escrita de cada dado continua a
//  depender do canal SERIE estar na propriedade de escrita dele.
static const bool FIRMWARE_EM_DESENVOLVIMENTO = true;

// ============================================================================
//  As tarefas: pilha, prioridade e núcleo
// ============================================================================
//  A pilha conta-se em bytes. Prioridade: 5 é a mais alta. Núcleo: 0 tem o
//  rádio e as portas; 1 tem o trabalho sobre os dados.
//
//  A consola paga por outras: as leituras de todas as tarefas que ela mostra
//  correm na pilha dela.

static const uint32_t PILHA_DA_CONFIGURACAO      = 8192;
static const uint8_t  PRIORIDADE_DA_CONFIGURACAO = 4;
static const uint8_t  NUCLEO_DA_CONFIGURACAO     = 0;

static const uint32_t PILHA_DA_REDE              = 8192;   // mDNS e sockets
static const uint8_t  PRIORIDADE_DA_REDE         = 3;
static const uint8_t  NUCLEO_DA_REDE             = 0;

static const uint32_t PILHA_DA_CONSOLA           = 8192;
static const uint8_t  PRIORIDADE_DA_CONSOLA      = 1;
static const uint8_t  NUCLEO_DA_CONSOLA          = 0;

//  A base bloqueia no cliente HTTP, e é para isso que existe: contido nela,
//  mais ninguém sente.
static const uint32_t PILHA_DA_BASE              = 6144;
static const uint8_t  PRIORIDADE_DA_BASE         = 3;
static const uint8_t  NUCLEO_DA_BASE             = 0;

static const uint32_t PILHA_DA_SONDAGEM_MUNDO      = 6144;   // uma TramaModbus e o JSON da Base
static const uint8_t  PRIORIDADE_DA_SONDAGEM_MUNDO = 2;
static const uint8_t  NUCLEO_DA_SONDAGEM_MUNDO     = 1;

// ============================================================================
//  Blocos de números dos dados
// ============================================================================
//  O bloco é a identidade da tarefa: cada tarefa tem o seu, mesmo que ainda
//  não tenha dados, e os números dos dados e dos logs dela derivam dele.
//
//  O codec_mundo terá os blocos 0 a 3; cada outra tarefa tem um bloco, pela
//  ordem em que entrou. A lista é a das constantes abaixo.
static const uint16_t TAMANHO_DO_BLOCO = 1000;

static const uint16_t BLOCO_DA_REDE          = 4000;
static const uint16_t BLOCO_DA_BASE          = 5000;
static const uint16_t BLOCO_DA_CONFIGURACAO  = 6000;
static const uint16_t BLOCO_DO_ARMAZENAMENTO = 7000;
static const uint16_t BLOCO_DO_REINICIAR     = 8000;
static const uint16_t BLOCO_DA_SONDAGEM_MUNDO = 9000;

//  O arranque não é uma tarefa nem tem dados. Fica com o último bloco, para os
//  logs dele ficarem no fim e não parecerem do codec_mundo. Nenhuma tarefa usa
//  este bloco.
static const uint16_t BLOCO_DO_ARRANQUE      = 65000;

//  Quantas tarefas o registo das tabelas aceita. Uma a mais é recusada no
//  arranque e dita na consola.
static const uint8_t NUMERO_MAXIMO_DE_TAREFAS_REGISTADAS = 24;

// ============================================================================
//  A Base (contrato Base<->Mostrador)
// ============================================================================
//  A rede só usa esta rota para confirmar que um endereço é a Base: olha para
//  o código e para o tipo de conteúdo, e nunca lê o corpo.
#define ROTA_DA_BASE_DADOS        "/api/data"

//  A sonda de descoberta. O Mostrador manda a pergunta em difusão, a Base
//  responde com uma linha que começa pela palavra abaixo, e o endereço de
//  origem do pacote É a resposta.
#define PORTO_DA_SONDA_DA_BASE    50505
#define SONDA_PERGUNTA_PELA_BASE  "MOSTRADOR?"
#define SONDA_RESPOSTA_DA_BASE    "BASE"

//  Injeta uma trama Modbus no contador, com o CRC já incluído: o caminho é
//  este prefixo seguido da trama em hexadecimal. É MONTADO EM EXECUÇÃO, e quem
//  pede mantém o buffer vivo até colher ou libertar (base.h).
#define ROTA_DA_BASE_COMANDO_COM_CRC  "/api/cmd_c_crc/"

// ============================================================================
//  Os registos do contador
// ============================================================================
//  Os endereços Modbus, que são também os números das grandezas primárias do
//  codec_mundo (blocos 0 a 3). Só os que o código já usa.
enum : uint16_t {
  REGISTO_STATUS_CONTROL              = 0x0009,   // bits 5:4 = versão HAN
  REGISTO_CALENDARIO_ATIVO            = 0x000A,   // "CD3T  ", "CS3T  "
  REGISTO_POTENCIA_CONTRATADA         = 0x0012,   // VA
  REGISTO_ENERGIA_ATIVA_EXPORTADA     = 0x0017,   // A- agregado; só com exportação
  REGISTO_ENERGIA_ATIVA_IMPORTADA_L1  = 0x001C    // só trifásico
};

// ============================================================================
//  Ficheiros
// ============================================================================
//  Os valores de fábrica são código (o valor inicial de cada dado). Não há
//  ficheiro de fábrica: repor é apagar o que o utilizador gravou.
#define FICHEIRO_DE_CONFIGURACAO  "/configuracao.json"

//  A gravação atómica escreve primeiro aqui, e troca no fim.
#define SUFIXO_DO_TEMPORARIO      ".tmp"

// ============================================================================
//  Códigos de log
// ============================================================================
//  O valor de um log é int32_t para qualquer código, mesmo quando é tempo:
//  quem regista um tempo converte no ponto de chamada.
//
//  O SIGNIFICADO DO VALOR NÃO ESTÁ AQUI: quem regista um código escreve o
//  tradutor dele e entrega-o à logs no seu Iniciar(). Os comentários dizem o
//  que cada valor leva — são o contrato que o tradutor cumpre.
//
//  OS CÓDIGOS VÃO EM BLOCOS DE CEM, um por tarefa, derivados do bloco dos
//  dados dela: a rede tem o 4000, e os logs dela vão de 400 a 499. Um código
//  vive no bloco de quem o regista, e não no do assunto (a Base encontrada é
//  da rede, que é quem a descobre). Os números ficam gravados nos ficheiros
//  dos logs e, com produto em campo, não se renumeram.
static const uint16_t LOGS_DA_REDE          = BLOCO_DA_REDE / 10;
static const uint16_t LOGS_DA_BASE          = BLOCO_DA_BASE / 10;
static const uint16_t LOGS_DA_CONFIGURACAO  = BLOCO_DA_CONFIGURACAO / 10;
static const uint16_t LOGS_DO_ARMAZENAMENTO = BLOCO_DO_ARMAZENAMENTO / 10;
static const uint16_t LOGS_DO_REINICIAR     = BLOCO_DO_REINICIAR / 10;
static const uint16_t LOGS_DA_SONDAGEM_MUNDO = BLOCO_DA_SONDAGEM_MUNDO / 10;
static const uint16_t LOGS_DO_ARRANQUE      = BLOCO_DO_ARRANQUE / 10;

enum : uint16_t {
  // --- a rede ---------------------------------------------------------------
  //  O "sem credenciais" sai uma vez por arranque: as credenciais só mudam
  //  gravando, e isso reinicia.
  //
  //  O "não ligou" sai na primeira tentativa falhada de cada episódio sem
  //  rede, e só volta a sair depois de a STA ter ligado. Valor = a razão do
  //  último desligar que o Wi-Fi deu nessa tentativa, nos números do ESP-IDF.
  //  0 = o prazo esgotou sem o Wi-Fi dar razão nenhuma.
  //
  //  O "caiu" leva a razão do desligar que derrubou a ligação.
  //
  //  O "trocou de ponto": valor = |RSSI antes| × 1000 + |RSSI depois|; "86059"
  //  é de -86 para -59 dBm.
  LOG_REDE_LIGADA                     = LOGS_DA_REDE + 1,    // valor = RSSI
  LOG_REDE_CAIU                       = LOGS_DA_REDE + 2,    // valor = razão do Wi-Fi, ou 0
  LOG_AP_NO_AR                        = LOGS_DA_REDE + 3,    // valor = canal, ou -1 se não subiu
  LOG_REDE_SEM_CREDENCIAIS            = LOGS_DA_REDE + 4,
  LOG_REDE_A_INSISTIR                 = LOGS_DA_REDE + 5,    // valor = minutos sem rede
  LOG_MDNS_FALHOU                     = LOGS_DA_REDE + 6,
  LOG_REDE_NAO_LIGOU                  = LOGS_DA_REDE + 7,    // valor = razão do Wi-Fi, ou 0
  LOG_REDE_TROCOU_DE_PONTO            = LOGS_DA_REDE + 8,    // valor = |RSSI antes| × 1000 + |RSSI depois|
  LOG_BASE_ENCONTRADA                 = LOGS_DA_REDE + 9,    // valor = grau × 1000 + último octeto do IP
  LOG_BASE_NAO_ENCONTRADA             = LOGS_DA_REDE + 10,   // valor = grau da escada que falhou

  // --- a base ---------------------------------------------------------------
  //  O "sem resposta" sai quando a Base deixa de responder, e o "recuperada"
  //  quando volta. O primeiro contacto de sempre não é uma recuperação: que a
  //  Base apareceu, di-lo o "base encontrada", da rede.
  LOG_BASE_SEM_RESPOSTA               = LOGS_DA_BASE + 1,    // valor = código com que falhou
  LOG_BASE_RECUPERADA                 = LOGS_DA_BASE + 2,    // valor = código com que voltou

  // --- a configuração -------------------------------------------------------
  //  Um valor gravado que a restrição recusa fica com o valor inicial e
  //  diz-se em todos os arranques, porque não se resolve sozinho.
  LOG_CONFIGURACAO_DE_FABRICA         = LOGS_DA_CONFIGURACAO + 1,   // não havia ficheiro utilizável
  LOG_CONFIGURACAO_GRAVADA            = LOGS_DA_CONFIGURACAO + 2,   // valor = dados gravados
  LOG_CONFIGURACAO_INCOMPLETA         = LOGS_DA_CONFIGURACAO + 3,   // valor = número do primeiro dado recusado
  LOG_CONFIGURACAO_RECUSADA           = LOGS_DA_CONFIGURACAO + 4,   // valor = 0, a gravação falhou
  LOG_REPOSICAO_PEDIDA                = LOGS_DA_CONFIGURACAO + 5,   // valor = âmbito
  LOG_REPOSICAO_EXECUTADA             = LOGS_DA_CONFIGURACAO + 6,   // valor = âmbito

  // --- o armazenamento ------------------------------------------------------
  LOG_FLASH_FORMATADA                 = LOGS_DO_ARMAZENAMENTO + 1,  // valor = 0 a pedido, 1 por não montar
  LOG_FORMATACAO_FALHOU               = LOGS_DO_ARMAZENAMENTO + 2,

  // --- o reiniciar ----------------------------------------------------------
  LOG_REINICIO_PEDIDO                 = LOGS_DO_REINICIAR + 1,      // valor = motivo

  // --- a sondagem_mundo -----------------------------------------------------
  //  O "mundo mudou" é sempre seguido de reinício: o mundo não muda em
  //  execução.
  //
  //  As falhas das sondas saem só nas transições, por sonda. Valor = registo
  //  × 1000 + detalhe; o silêncio de todas as sondas sai numa linha só, com 0.
  LOG_MUNDO_APURADO                   = LOGS_DA_SONDAGEM_MUNDO + 1,   // valor = potência contratada (VA)
  LOG_MUNDO_NAO_APURADO               = LOGS_DA_SONDAGEM_MUNDO + 2,   // valor = registo que faltou
  LOG_MUNDO_MUDOU                     = LOGS_DA_SONDAGEM_MUNDO + 3,   // valor = máscara do que mudou
  LOG_SONDA_EM_SILENCIO               = LOGS_DA_SONDAGEM_MUNDO + 4,   // valor = registo × 1000, ou 0 = todas
  LOG_SONDA_CRC_ERRADO                = LOGS_DA_SONDAGEM_MUNDO + 5,   // valor = registo × 1000
  LOG_SONDA_COMPRIMENTO_ERRADO        = LOGS_DA_SONDAGEM_MUNDO + 6,   // valor = registo × 1000 + bytes recebidos
  LOG_SONDA_MAL_FORMADA               = LOGS_DA_SONDAGEM_MUNDO + 7,   // valor = registo × 1000 + resultado
  LOG_SONDA_EXCECAO_MODBUS            = LOGS_DA_SONDAGEM_MUNDO + 8,   // valor = registo × 1000 + código

  // --- o arranque e as tarefas ----------------------------------------------
  LOG_ARRANQUE                        = LOGS_DO_ARRANQUE + 1,       // valor = razão do reset
  LOG_TAREFA_CRIADA                   = LOGS_DO_ARRANQUE + 2,
  LOG_TAREFA_NAO_CRIADA               = LOGS_DO_ARRANQUE + 3,       // valor = bloco da tarefa
  LOG_TAREFA_NAO_REGISTADA            = LOGS_DO_ARRANQUE + 4        // valor = bloco da tarefa
};

//  O número é para a máquina, o nome é para quem lê. Ficam juntos para não
//  haver duas listas a ter de bater certo.
struct NomeDeCodigoDeLog {
  uint16_t    codigo;
  const char* nome;
};

static const NomeDeCodigoDeLog NOMES_DOS_CODIGOS_DE_LOG[] = {
    {LOG_REDE_LIGADA,               "rede ligada"},
    {LOG_REDE_CAIU,                 "rede caiu"},
    {LOG_AP_NO_AR,                  "AP no ar"},
    {LOG_REDE_SEM_CREDENCIAIS,      "rede sem credenciais"},
    {LOG_REDE_A_INSISTIR,           "rede a insistir"},
    {LOG_MDNS_FALHOU,               "mDNS falhou"},
    {LOG_REDE_NAO_LIGOU,            "rede não ligou"},
    {LOG_REDE_TROCOU_DE_PONTO,      "rede trocou de ponto"},
    {LOG_BASE_ENCONTRADA,           "base encontrada"},
    {LOG_BASE_NAO_ENCONTRADA,       "base não encontrada"},

    {LOG_BASE_SEM_RESPOSTA,         "base sem resposta"},
    {LOG_BASE_RECUPERADA,           "base recuperada"},

    {LOG_CONFIGURACAO_DE_FABRICA,   "configuração de fábrica"},
    {LOG_CONFIGURACAO_GRAVADA,      "configuração gravada"},
    {LOG_CONFIGURACAO_INCOMPLETA,   "configuração incompleta"},
    {LOG_CONFIGURACAO_RECUSADA,     "configuração recusada"},
    {LOG_REPOSICAO_PEDIDA,          "reposição pedida"},
    {LOG_REPOSICAO_EXECUTADA,       "reposição executada"},

    {LOG_FLASH_FORMATADA,           "flash formatada"},
    {LOG_FORMATACAO_FALHOU,         "formatação falhou"},

    {LOG_REINICIO_PEDIDO,           "reinício pedido"},

    {LOG_MUNDO_APURADO,             "mundo apurado"},
    {LOG_MUNDO_NAO_APURADO,         "mundo não apurado"},
    {LOG_MUNDO_MUDOU,               "mundo mudou"},
    {LOG_SONDA_EM_SILENCIO,         "sonda em silêncio"},
    {LOG_SONDA_CRC_ERRADO,          "sonda com CRC errado"},
    {LOG_SONDA_COMPRIMENTO_ERRADO,  "sonda com comprimento errado"},
    {LOG_SONDA_MAL_FORMADA,         "sonda mal formada"},
    {LOG_SONDA_EXCECAO_MODBUS,      "sonda com exceção Modbus"},

    {LOG_ARRANQUE,                  "arranque"},
    {LOG_TAREFA_CRIADA,             "tarefa criada"},
    {LOG_TAREFA_NAO_CRIADA,         "tarefa não criada"},
    {LOG_TAREFA_NAO_REGISTADA,      "tarefa não registada"}};

static const uint8_t NUMERO_DE_NOMES_DE_CODIGOS_DE_LOG =
    sizeof(NOMES_DOS_CODIGOS_DE_LOG) / sizeof(NOMES_DOS_CODIGOS_DE_LOG[0]);

// ============================================================================
//  Medidas de apresentação
// ============================================================================

//  O TAMANHO DO BUFFER de uma duração legível, ±dddd:hh:mm:ss.mmm: o sinal
//  mais dezassete caracteres, mais o terminador, com folga para os dias
//  passarem a cinco dígitos ao fim de 27 anos ligado.
static const uint8_t LARGURA_DA_DURACAO = 24;

//  OS BUFFERS DE UMA LINHA DE LOG, que quem a pede entrega à
//  logsFormatarMensagem. A logs escreve neles e quem pede guarda-os; a medida é
//  uma só, e por isso vive aqui e não em nenhum dos dois.
//    tempos   "[" + a duração + "]", mais o terminador.
//    texto    o nível, o nome, o valor cru, o valor traduzido e as repetições.
static const uint8_t TAMANHO_DOS_TEMPOS_DO_LOG = LARGURA_DA_DURACAO + 2;
static const uint8_t TAMANHO_DO_TEXTO_DO_LOG   = 192;

//  A largura da coluna do nome de um dado na consola. Um nome mais comprido
//  sai inteiro, e só essa linha desalinha.
static const uint8_t LARGURA_DO_NOME = 28;

//  A largura da coluna do valor, antes da idade.
static const uint8_t LARGURA_DO_VALOR = 26;

//  O que se mostra no lugar de um valor ofuscado. Sempre o mesmo, qualquer
//  que seja o tamanho do valor, para não se saber quantos caracteres tem.
#define TEXTO_OFUSCADO            "********"

//  O texto já formatado de um valor: cabe uma lista de seis bytes em
//  hexadecimal, um IP, um texto de 64 caracteres com acentos.
static const uint8_t TAMANHO_DO_TEXTO_DE_UM_VALOR = 160;
