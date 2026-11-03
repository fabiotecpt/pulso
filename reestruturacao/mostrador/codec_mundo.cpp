// ============================================================================
//  codec_mundo.cpp — Onde os bytes deixam de ser bytes
//
//  PAPEL
//    Detém a definição de TODOS os mundos: as tramas Modbus, os parâmetros e
//    as regras de descodificação de cada um. Detém também a semântica do
//    contrato com a Base: que rota serve para quê e que forma tem cada
//    resposta. A base transporta e não sabe o que isto é.
//
//    É o primeiro ponto do sistema onde os dados deixam de ser bytes e passam
//    a ser grandezas. DAQUI PARA A FRENTE NINGUÉM VÊ MODBUS.
//
//  LÊ  da sondagem_mundo o retrato (apurado, fases, exportação, versão HAN), e
//      da rede o baseAlcancavel. CHAMA a base.
//
//  O MUNDO VÊ-SE UMA VEZ, NO INÍCIO. Com o retrato apurado, escolhe-se a lista
//  do mundo, marcam-se as grandezas que ele tem, acerta-se a lista na Base e
//  passa-se a ler. O mundo não muda em execução: se o apurado voltar a falso,
//  a sondagem_mundo deu pelo contador diferente e pediu o reinício. Aqui
//  para-se tudo, os valores expiram, e no arranque seguinte começa-se com o
//  mundo novo.
//
//  ---------------------------------------------------------------------------
//  O CONTRATO COM A BASE
//  ---------------------------------------------------------------------------
//  As chaves são FORMATO DE FIO e vivem só aqui:
//
//    GET  /api/parameters   version  parameters[] com  name  frame
//                                                       interval_ms  expiry_ms
//    POST /api/parameters   o mesmo, mais  action  (upsert | remove; set nunca)
//    GET  /api/data         version  now  values[] com  name  frame  response  at
//    erro                   error  message  index
//
//  Em inglês e por extenso, e o interval_ms e o expiry_ms em MILISSEGUNDOS. O
//  name é a chave de tudo, e compara-se exato. A frame compara-se pelos BYTES,
//  nunca pela string.
//
//  ---------------------------------------------------------------------------
//  TRÊS TRABALHOS
//  ---------------------------------------------------------------------------
//  CODIFICAÇÃO     garante que a Base lê o que o mundo precisa: a
//                  reconciliação, mais abaixo.
//
//  DESCODIFICAÇÃO  pede o /api/data, valida cada resposta, distingue exceção
//                  Modbus de resposta boa, descodifica para as grandezas e
//                  faz as junções.
//
//                  response a null é SILÊNCIO; response com 84 é o contador a
//                  RECUSAR. Nenhuma das duas renova a validade, nem uma
//                  resposta com CRC errado: só uma resposta válida o faz.
//
//                  O que falhou diz-se no log com a causa, e só nas
//                  transições. O silêncio de todas as tramas de uma resposta
//                  sai numa linha só, e o fim dele também.
//
//                  O RELÓGIO NÃO SE PARTE NEM SE JULGA: uma trama válida com
//                  doze bytes é uma leitura, e os bytes vão crus. O relogio é
//                  que os parte e diz que campo falhou.
//
//  EXPIRAÇÃO       esvazia os valores expirados MESMO QUANDO NÃO CHEGA NADA DE
//                  NOVO. Um valor morre quando a idade da última resposta
//                  válida da sua trama passa do expiry_ms dela.
//
//                  UMA EXPIRAÇÃO SÓ VAI AO LOG QUANDO MAIS NADA A EXPLICA: com
//                  a Base inalcançável, com o /api/data recusado, ou com a
//                  trama numa falha já dita, a causa já está no log. Diz-se só
//                  com o canal bom e a última resposta da trama válida: é a
//                  Base a deixar de a ler, e isso mais ninguém conta.
//
//  ---------------------------------------------------------------------------
//  A RECONCILIAÇÃO
//  ---------------------------------------------------------------------------
//  O Mostrador define o que precisa; a Base guarda e lê. A lista da Base é
//  PARTILHADA com terceiros (o Home Assistant, por exemplo), e por isso:
//    - só se mexe em entradas cujo name começa por MX;
//    - nunca se usa set, que apagava as dos outros;
//    - o remove vai primeiro, para libertar espaço antes de acrescentar.
//
//  Passos, todos assíncronos — nada espera dentro de uma chamada:
//    1. GET /api/parameters
//    2. compara as entradas MX com a lista do mundo, nos QUATRO campos:
//         MX que o mundo não usa                 -> remove
//         do mundo em falta, ou com algum campo  -> upsert
//         diferente (alguém pode ter mexido)
//    3. POST remove, se houver o que remover
//    4. POST upsert, se houver o que acrescentar
//    5. cada 200 traz a lista resultante, e confere-se outra vez. Só com ela
//       certa a lista fica ACERTADA.
//
//  Quando se reconcilia — e só então:
//    - uma vez por arranque, quando o mundo fica apurado;
//    - quando a descodificação der pela falta de uma entrada no /api/data, ou
//      por uma entrada nossa com a frame mudada: alguém mexeu na lista.
//  Nunca por temporizador, nunca por reinício da Base: ela guardou a lista e
//  retoma-a sozinha. Uma reconciliação que falhe volta a tentar-se: 30 s
//  depois de uma falha comum, 5 min depois de too_many_parameters.
// ============================================================================

#include "codec_mundo.h"
#include "sondagem_mundo.h"
#include "base.h"
#include "rede.h"
#include "modbus.h"
#include "registo.h"
#include "valores.h"
#include "logs.h"

#include <esp_heap_caps.h>

#define LISTA_DADOS      "codec_mundo_dados.h"
#define ESTADO           EstadoCodecMundo
#define NOME_DA_TAREFA   "codec_mundo"
#define BLOCO_DA_TAREFA  BLOCO_DO_CODEC_MUNDO
#define BLOCOS_DA_TAREFA BLOCOS_DO_CODEC_MUNDO
#include "gerar_tabela.h"

static TaskHandle_t codecHandle = nullptr;

// ---------------------------------------------------------------------------
//  O estado
// ---------------------------------------------------------------------------
//  A cópia de trabalho. A descodificação escreve aqui, e publica-se de UMA vez
//  no fim de cada ciclo. Só esta tarefa lhe toca.
static EstadoCodecMundo codecTrabalho;

void codecMundoLer(EstadoCodecMundo& destino) { estadoDaTarefa.ler(destino); }

void codecMundoConsultar(void (*funcao)(const EstadoCodecMundo& estado, void* contexto),
                         void* contexto) {
  estadoDaTarefa.consultar([&](const EstadoCodecMundo& estado) { funcao(estado, contexto); });
}

// ---------------------------------------------------------------------------
//  Os números das grandezas
// ---------------------------------------------------------------------------
//  O número de uma primária é o registo (REGISTO_*). O de uma derivada tira-se
//  da própria tabela, pelo campo: o número fica escrito só na linha.
static constexpr uint16_t codecNumeroDaPosicao(uint16_t posicao) {
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    if (TABELA_DE_DADOS[i].posicao == posicao) return TABELA_DE_DADOS[i].numero;
  }
  return 0xFFFF;
}

#define CODEC_NUMERO(nome) codecNumeroDaPosicao((uint16_t)offsetof(EstadoCodecMundo, nome.valor))

static constexpr uint16_t CODEC_POTENCIA_ATIVA    = CODEC_NUMERO(potenciaAtiva);
static constexpr uint16_t CODEC_POTENCIA_ATIVA_L1 = CODEC_NUMERO(potenciaAtivaL1);
static constexpr uint16_t CODEC_POTENCIA_ATIVA_L2 = CODEC_NUMERO(potenciaAtivaL2);
static constexpr uint16_t CODEC_POTENCIA_ATIVA_L3 = CODEC_NUMERO(potenciaAtivaL3);
static constexpr uint16_t CODEC_APARENTE          = CODEC_NUMERO(potenciaAparente);
static constexpr uint16_t CODEC_APARENTE_L1       = CODEC_NUMERO(potenciaAparenteL1);
static constexpr uint16_t CODEC_APARENTE_L2       = CODEC_NUMERO(potenciaAparenteL2);
static constexpr uint16_t CODEC_APARENTE_L3       = CODEC_NUMERO(potenciaAparenteL3);

//  As primárias e as derivadas: as grandezas, os blocos 0 e 1. O bloco 2 é a
//  tarefa.
static constexpr uint16_t CODEC_FIM_DAS_GRANDEZAS = BLOCO_DO_CODEC_MUNDO + 2 * TAMANHO_DO_BLOCO;

static constexpr bool codecEGrandeza(const LinhaDado& l) { return l.numero < CODEC_FIM_DAS_GRANDEZAS; }
static constexpr bool codecEPrimaria(const LinhaDado& l) {
  return l.numero < BLOCO_DO_CODEC_MUNDO + TAMANHO_DO_BLOCO;
}

// ---------------------------------------------------------------------------
//  Constantes do contrato e da reconciliação
// ---------------------------------------------------------------------------

static const int32_t CODEC_VERSAO_DO_CONTRATO = 1;

//  As entradas do Mostrador na lista da Base começam por aqui.
static const char CODEC_PREFIXO_DOS_PARAMETROS[] = "MX";

//  Teto da lista da Base, imposto pelo contrato. Dimensiona tudo o que tem de
//  caber uma lista inteira — incluindo o pior remove possível.
static constexpr uint8_t CODEC_MAXIMO_DA_LISTA_DA_BASE = 30;

//  Limites de cada entrada, impostos pelo contrato.
static constexpr uint8_t CODEC_COMPRIMENTO_MAXIMO_DO_NOME = 8;
static constexpr uint8_t CODEC_BYTES_MINIMOS_DA_TRAMA     = 4;
static constexpr uint8_t CODEC_BYTES_MAXIMOS_DA_TRAMA     = 20;
static constexpr int64_t CODEC_INTERVALO_MINIMO_MS        = 500LL;
static constexpr int64_t CODEC_VALIDADE_MAXIMA_MS         = 0xFFFFFFFFLL;   // 32 bits sem sinal

//  As duas cadências e as duas validades, tal como o catálogo de comandos as
//  define. A lenta é só a do relógio.
static constexpr int64_t CODEC_INTERVALO_LENTO_MS  = 60000LL;
static constexpr int64_t CODEC_INTERVALO_RAPIDO_MS = 10000LL;
static constexpr int64_t CODEC_VALIDADE_LENTA_MS   = 180000LL;
static constexpr int64_t CODEC_VALIDADE_RAPIDA_MS  = 30000LL;

//  Pausas antes de voltar a tentar a lista.
static const int64_t CODEC_PAUSA_DEPOIS_DE_FALHA_MS = 30000LL;
static const int64_t CODEC_PAUSA_COM_BASE_CHEIA_MS  = 300000LL;

//  Rede de segurança: a base responde sempre, mesmo com erro, dentro do seu
//  próprio limite. Isto só apanha o caso de ela não o fazer.
static const int64_t CODEC_PRAZO_DO_PEDIDO_MS = 15000LL;

//  A cadência da tarefa: com um pedido em voo colhe-se mais depressa; parada,
//  basta meio segundo.
static const int64_t CODEC_CADENCIA_COM_PEDIDO_MS = 50LL;
static const int64_t CODEC_CADENCIA_PARADA_MS     = 500LL;

//  O corpo de um POST. ~120 B por entrada no pior caso (trama de 20 bytes),
//  vezes as 30 do teto, dá ~3,7 KB.
static const size_t CODEC_CAPACIDADE_DO_CORPO = 4096;

//  O GET do /api/data segue a fase da Base (codecColherDados): esta é a folga
//  para a própria leitura e para o ciclo da Base.
static const int64_t CODEC_FOLGA_DA_VOLTA_MS = 500LL;

// ---------------------------------------------------------------------------
//  Catálogo — todas as tramas de todos os mundos
// ---------------------------------------------------------------------------
//  A TRAMA É A IDENTIDADE, não a grandeza: a mesma tensão vem sozinha num
//  mundo e no meio de sete valores noutro. Por isso cada entrada leva os seus
//  CAMPOS: onde começa cada grandeza nos dados da resposta, e com quantos
//  bytes.
//
//  Ou preenche TODOS os seus campos, ou não toca em nenhum: um valor antigo
//  ao lado de um novo não é detetável por quem consome. Os números são todos
//  sem sinal e em big-endian, e guardam-se em cru, na escala do registo.
//
//  O relógio não tem campos: os doze bytes vão inteiros para o dado relogio.
//
//  O name e a frame são um-para-um em todos os mundos e nas duas versões HAN
//  (catálogo de comandos): por isso o catálogo é UM só, e cada mundo diz que
//  entradas usa. TUDO ISTO SE CONFERE EM COMPILAÇÃO, mais abaixo.

struct CodecCampo {
  uint16_t numero;         // a grandeza que este pedaço preenche
  uint8_t  deslocamento;   // byte dos dados onde começa
  uint8_t  tamanho;        // 1, 2 ou 4 bytes
};

struct CodecTrama {
  const char*       nome;            // vai no campo name
  const char*       trama;           // vai no campo frame: completa, CRC incluído
  const CodecCampo* campos;          // nullptr no relógio
  uint8_t           numeroDeCampos;
  uint8_t           bytesDeDados;    // o que a resposta TEM de trazer
  int64_t           intervaloEmMs;   // vai no campo interval_ms
  int64_t           validadeEmMs;    // vai no campo expiry_ms
};

#define CODEC_TAMANHO(lista) ((uint8_t)(sizeof(lista) / sizeof(lista[0])))
#define CODEC_CAMPOS(lista)  lista, CODEC_TAMANHO(lista)

//  A posição no catálogo é o número do name menos um.
enum IndiceDaTrama : uint8_t {
  MX_01 = 0,   // relógio
  MX_02,       // período do contador
  MX_03,       // A+ agregado
  MX_04,       // A+ e A- agregados
  MX_05,       // A+ L1, L2, L3
  MX_06,       // A+ e A- das três fases
  MX_07,       // V e I L1
  MX_08,       // V e I das três fases, I soma, P+ L1
  MX_09,       // a trama grande do trifásico
  MX_10,       // P+ L2
  MX_11,       // P+ L3
  MX_12,       // P+ agregado
  MX_13,       // P+, P- e FP agregados
  MX_14,       // FP agregado
  MX_15,       // FP agregado e das três fases, frequência
  MX_16,       // frequência
  MX_17,       // S+ L1 (V1)
  MX_18,       // S+ L2 (V1)
  MX_19,       // S+ L3 (V1)
  MX_20,       // a trama do S do trifásico (V1)
  MX_21,       // S+ agregado (V1)
  MX_22,       // S+ e S- agregados (V1)
  CODEC_NUMERO_DE_TRAMAS
};

//  O relógio: doze bytes, com a data e a hora legais e o byte de estado.
static constexpr uint8_t CODEC_BYTES_DO_RELOGIO = 12;

// --- os campos de cada trama ------------------------------------------------
//  Os deslocamentos são os do catálogo de comandos, trama a trama.

//  O registo do período tem dois bytes, e só o primeiro interessa: o segundo
//  vem a zero.
static constexpr CodecCampo CODEC_CAMPOS_MX_02[] = {
    {REGISTO_PERIODO_DO_CONTADOR, 0, 1}};

static constexpr CodecCampo CODEC_CAMPOS_MX_03[] = {
    {REGISTO_ENERGIA_ATIVA_IMPORTADA, 0, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_04[] = {
    {REGISTO_ENERGIA_ATIVA_IMPORTADA, 0, 4},
    {REGISTO_ENERGIA_ATIVA_EXPORTADA, 4, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_05[] = {
    {REGISTO_ENERGIA_ATIVA_IMPORTADA_L1, 0, 4},
    {REGISTO_ENERGIA_ATIVA_IMPORTADA_L2, 4, 4},
    {REGISTO_ENERGIA_ATIVA_IMPORTADA_L3, 8, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_06[] = {
    {REGISTO_ENERGIA_ATIVA_IMPORTADA_L1,  0, 4},
    {REGISTO_ENERGIA_ATIVA_IMPORTADA_L2,  4, 4},
    {REGISTO_ENERGIA_ATIVA_IMPORTADA_L3,  8, 4},
    {REGISTO_ENERGIA_ATIVA_EXPORTADA_L1, 12, 4},
    {REGISTO_ENERGIA_ATIVA_EXPORTADA_L2, 16, 4},
    {REGISTO_ENERGIA_ATIVA_EXPORTADA_L3, 20, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_07[] = {
    {REGISTO_TENSAO_L1,   0, 2},
    {REGISTO_CORRENTE_L1, 2, 2}};

//  Sete de dois bytes e um de quatro: 18 bytes de dados. Acaba antes do P- L1,
//  que não existe sem exportação.
static constexpr CodecCampo CODEC_CAMPOS_MX_08[] = {
    {REGISTO_TENSAO_L1,                    0, 2},
    {REGISTO_CORRENTE_L1,                  2, 2},
    {REGISTO_TENSAO_L2,                    4, 2},
    {REGISTO_CORRENTE_L2,                  6, 2},
    {REGISTO_TENSAO_L3,                    8, 2},
    {REGISTO_CORRENTE_L3,                 10, 2},
    {REGISTO_CORRENTE_SOMA,               12, 2},
    {REGISTO_POTENCIA_ATIVA_IMPORTADA_L1, 14, 4}};

//  A trama grande: sete de dois, oito de quatro, cinco de dois — 56 bytes, e
//  todas as grandezas instantâneas do mesmo instante.
static constexpr CodecCampo CODEC_CAMPOS_MX_09[] = {
    {REGISTO_TENSAO_L1,                    0, 2},
    {REGISTO_CORRENTE_L1,                  2, 2},
    {REGISTO_TENSAO_L2,                    4, 2},
    {REGISTO_CORRENTE_L2,                  6, 2},
    {REGISTO_TENSAO_L3,                    8, 2},
    {REGISTO_CORRENTE_L3,                 10, 2},
    {REGISTO_CORRENTE_SOMA,               12, 2},
    {REGISTO_POTENCIA_ATIVA_IMPORTADA_L1, 14, 4},
    {REGISTO_POTENCIA_ATIVA_EXPORTADA_L1, 18, 4},
    {REGISTO_POTENCIA_ATIVA_IMPORTADA_L2, 22, 4},
    {REGISTO_POTENCIA_ATIVA_EXPORTADA_L2, 26, 4},
    {REGISTO_POTENCIA_ATIVA_IMPORTADA_L3, 30, 4},
    {REGISTO_POTENCIA_ATIVA_EXPORTADA_L3, 34, 4},
    {REGISTO_POTENCIA_ATIVA_IMPORTADA,    38, 4},
    {REGISTO_POTENCIA_ATIVA_EXPORTADA,    42, 4},
    {REGISTO_FATOR_DE_POTENCIA,           46, 2},
    {REGISTO_FATOR_DE_POTENCIA_L1,        48, 2},
    {REGISTO_FATOR_DE_POTENCIA_L2,        50, 2},
    {REGISTO_FATOR_DE_POTENCIA_L3,        52, 2},
    {REGISTO_FREQUENCIA,                  54, 2}};

static constexpr CodecCampo CODEC_CAMPOS_MX_10[] = {
    {REGISTO_POTENCIA_ATIVA_IMPORTADA_L2, 0, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_11[] = {
    {REGISTO_POTENCIA_ATIVA_IMPORTADA_L3, 0, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_12[] = {
    {REGISTO_POTENCIA_ATIVA_IMPORTADA, 0, 4}};

//  Quatro, quatro e dois: 10 bytes de dados.
static constexpr CodecCampo CODEC_CAMPOS_MX_13[] = {
    {REGISTO_POTENCIA_ATIVA_IMPORTADA, 0, 4},
    {REGISTO_POTENCIA_ATIVA_EXPORTADA, 4, 4},
    {REGISTO_FATOR_DE_POTENCIA,        8, 2}};

static constexpr CodecCampo CODEC_CAMPOS_MX_14[] = {
    {REGISTO_FATOR_DE_POTENCIA, 0, 2}};

//  Cinco de dois: 10 bytes de dados. Só no trifásico: no monofásico os FP das
//  fases não existem, e a trama inteira daria exceção.
static constexpr CodecCampo CODEC_CAMPOS_MX_15[] = {
    {REGISTO_FATOR_DE_POTENCIA,    0, 2},
    {REGISTO_FATOR_DE_POTENCIA_L1, 2, 2},
    {REGISTO_FATOR_DE_POTENCIA_L2, 4, 2},
    {REGISTO_FATOR_DE_POTENCIA_L3, 6, 2},
    {REGISTO_FREQUENCIA,           8, 2}};

static constexpr CodecCampo CODEC_CAMPOS_MX_16[] = {
    {REGISTO_FREQUENCIA, 0, 2}};

static constexpr CodecCampo CODEC_CAMPOS_MX_17[] = {
    {REGISTO_APARENTE_IMPORTADA_L1, 0, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_18[] = {
    {REGISTO_APARENTE_IMPORTADA_L2, 0, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_19[] = {
    {REGISTO_APARENTE_IMPORTADA_L3, 0, 4}};

//  Oito de quatro: 32 bytes de dados, as fases e o agregado.
static constexpr CodecCampo CODEC_CAMPOS_MX_20[] = {
    {REGISTO_APARENTE_IMPORTADA_L1,  0, 4},
    {REGISTO_APARENTE_EXPORTADA_L1,  4, 4},
    {REGISTO_APARENTE_IMPORTADA_L2,  8, 4},
    {REGISTO_APARENTE_EXPORTADA_L2, 12, 4},
    {REGISTO_APARENTE_IMPORTADA_L3, 16, 4},
    {REGISTO_APARENTE_EXPORTADA_L3, 20, 4},
    {REGISTO_APARENTE_IMPORTADA,    24, 4},
    {REGISTO_APARENTE_EXPORTADA,    28, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_21[] = {
    {REGISTO_APARENTE_IMPORTADA, 0, 4}};

static constexpr CodecCampo CODEC_CAMPOS_MX_22[] = {
    {REGISTO_APARENTE_IMPORTADA, 0, 4},
    {REGISTO_APARENTE_EXPORTADA, 4, 4}};

// --- o catálogo -------------------------------------------------------------
static constexpr CodecTrama CODEC_CATALOGO[CODEC_NUMERO_DE_TRAMAS] = {
    {"MX_01", "01 04 00 01 00 01 60 0A", nullptr, 0, CODEC_BYTES_DO_RELOGIO,
     CODEC_INTERVALO_LENTO_MS, CODEC_VALIDADE_LENTA_MS},
    {"MX_02", "01 04 00 0B 00 01 40 08", CODEC_CAMPOS(CODEC_CAMPOS_MX_02),  2,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_03", "01 04 00 16 00 01 D0 0E", CODEC_CAMPOS(CODEC_CAMPOS_MX_03),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_04", "01 04 00 16 00 02 90 0F", CODEC_CAMPOS(CODEC_CAMPOS_MX_04),  8,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_05", "01 04 00 1C 00 03 71 CD", CODEC_CAMPOS(CODEC_CAMPOS_MX_05), 12,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_06", "01 04 00 1C 00 06 B1 CE", CODEC_CAMPOS(CODEC_CAMPOS_MX_06), 24,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_07", "01 04 00 6C 00 02 B1 D6", CODEC_CAMPOS(CODEC_CAMPOS_MX_07),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_08", "01 04 00 6C 00 08 31 D1", CODEC_CAMPOS(CODEC_CAMPOS_MX_08), 18,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_09", "01 04 00 6C 00 14 30 18", CODEC_CAMPOS(CODEC_CAMPOS_MX_09), 56,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_10", "01 04 00 75 00 01 20 10", CODEC_CAMPOS(CODEC_CAMPOS_MX_10),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_11", "01 04 00 77 00 01 81 D0", CODEC_CAMPOS(CODEC_CAMPOS_MX_11),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_12", "01 04 00 79 00 01 E0 13", CODEC_CAMPOS(CODEC_CAMPOS_MX_12),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_13", "01 04 00 79 00 03 61 D2", CODEC_CAMPOS(CODEC_CAMPOS_MX_13), 10,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_14", "01 04 00 7B 00 01 41 D3", CODEC_CAMPOS(CODEC_CAMPOS_MX_14),  2,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_15", "01 04 00 7B 00 05 40 10", CODEC_CAMPOS(CODEC_CAMPOS_MX_15), 10,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_16", "01 04 00 7F 00 01 00 12", CODEC_CAMPOS(CODEC_CAMPOS_MX_16),  2,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_17", "01 04 00 AB 00 01 40 2A", CODEC_CAMPOS(CODEC_CAMPOS_MX_17),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_18", "01 04 00 AD 00 01 A0 2B", CODEC_CAMPOS(CODEC_CAMPOS_MX_18),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_19", "01 04 00 AF 00 01 01 EB", CODEC_CAMPOS(CODEC_CAMPOS_MX_19),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_20", "01 04 00 AB 00 08 80 2C", CODEC_CAMPOS(CODEC_CAMPOS_MX_20), 32,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_21", "01 04 00 B1 00 01 61 ED", CODEC_CAMPOS(CODEC_CAMPOS_MX_21),  4,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS},
    {"MX_22", "01 04 00 B1 00 02 21 EC", CODEC_CAMPOS(CODEC_CAMPOS_MX_22),  8,
     CODEC_INTERVALO_RAPIDO_MS, CODEC_VALIDADE_RAPIDA_MS}};

// ---------------------------------------------------------------------------
//  As listas — uma por mundo e por versão HAN, explícitas
// ---------------------------------------------------------------------------
//  Cada lista confere-se linha a linha com a do Bloco B do catálogo de
//  comandos, pela mesma ordem. Uma versão HAN nova acrescenta listas, sem
//  tocar nas que existem. A V0 é a lista da V1 sem as tramas das aparentes,
//  que essa versão não tem.
//
//  Numa lista, cada grandeza vem de UMA trama só: é dela que tira a validade.
//
//  Os mundos trifásicos estão por validar em hardware: as tramas são as do
//  catálogo e o CRC está conferido, mas nenhuma resposta foi vista.

// --- Mundo 1: monofásico sem exportação -------------------------------------
static constexpr uint8_t CODEC_LISTA_MONO_SEM_EXPORTACAO_V1[] = {
    MX_01, MX_02, MX_03, MX_07, MX_12, MX_14, MX_16, MX_21};

static constexpr uint8_t CODEC_LISTA_MONO_SEM_EXPORTACAO_V0[] = {
    MX_01, MX_02, MX_03, MX_07, MX_12, MX_14, MX_16};

// --- Mundo 2: monofásico com exportação -------------------------------------
static constexpr uint8_t CODEC_LISTA_MONO_COM_EXPORTACAO_V1[] = {
    MX_01, MX_02, MX_04, MX_07, MX_13, MX_16, MX_22};

static constexpr uint8_t CODEC_LISTA_MONO_COM_EXPORTACAO_V0[] = {
    MX_01, MX_02, MX_04, MX_07, MX_13, MX_16};

// --- Mundo 3: trifásico sem exportação — por validar ------------------------
static constexpr uint8_t CODEC_LISTA_TRI_SEM_EXPORTACAO_V1[] = {
    MX_01, MX_02, MX_03, MX_05, MX_08, MX_10, MX_11, MX_12, MX_15,
    MX_17, MX_18, MX_19, MX_21};

static constexpr uint8_t CODEC_LISTA_TRI_SEM_EXPORTACAO_V0[] = {
    MX_01, MX_02, MX_03, MX_05, MX_08, MX_10, MX_11, MX_12, MX_15};

// --- Mundo 4: trifásico com exportação — por validar ------------------------
static constexpr uint8_t CODEC_LISTA_TRI_COM_EXPORTACAO_V1[] = {
    MX_01, MX_02, MX_04, MX_06, MX_09, MX_20};

static constexpr uint8_t CODEC_LISTA_TRI_COM_EXPORTACAO_V0[] = {
    MX_01, MX_02, MX_04, MX_06, MX_09};

//  Para as linhas da tabela se lerem sem ter de lembrar o que é true.
static constexpr bool CODEC_COM_EXPORTACAO = true;
static constexpr bool CODEC_SEM_EXPORTACAO = false;

//  A versaoHan da sondagem_mundo é o valor CRU dos bits 5:4: 0 é a V0.
static constexpr uint8_t CODEC_HAN_V0 = 0;
static constexpr uint8_t CODEC_HAN_V1 = 1;

struct CodecListaDoMundo {
  NumeroDeFases  fases;
  bool           temExportacao;
  uint8_t        versaoHan;
  const uint8_t* entradas;
  uint8_t        numeroDeEntradas;
};

#define CODEC_ENTRADAS(lista) lista, CODEC_TAMANHO(lista)

static constexpr CodecListaDoMundo CODEC_LISTAS_DOS_MUNDOS[] = {
    {FASES_MONOFASICO, CODEC_SEM_EXPORTACAO, CODEC_HAN_V1, CODEC_ENTRADAS(CODEC_LISTA_MONO_SEM_EXPORTACAO_V1)},
    {FASES_MONOFASICO, CODEC_SEM_EXPORTACAO, CODEC_HAN_V0, CODEC_ENTRADAS(CODEC_LISTA_MONO_SEM_EXPORTACAO_V0)},
    {FASES_MONOFASICO, CODEC_COM_EXPORTACAO, CODEC_HAN_V1, CODEC_ENTRADAS(CODEC_LISTA_MONO_COM_EXPORTACAO_V1)},
    {FASES_MONOFASICO, CODEC_COM_EXPORTACAO, CODEC_HAN_V0, CODEC_ENTRADAS(CODEC_LISTA_MONO_COM_EXPORTACAO_V0)},
    {FASES_TRIFASICO,  CODEC_SEM_EXPORTACAO, CODEC_HAN_V1, CODEC_ENTRADAS(CODEC_LISTA_TRI_SEM_EXPORTACAO_V1)},
    {FASES_TRIFASICO,  CODEC_SEM_EXPORTACAO, CODEC_HAN_V0, CODEC_ENTRADAS(CODEC_LISTA_TRI_SEM_EXPORTACAO_V0)},
    {FASES_TRIFASICO,  CODEC_COM_EXPORTACAO, CODEC_HAN_V1, CODEC_ENTRADAS(CODEC_LISTA_TRI_COM_EXPORTACAO_V1)},
    {FASES_TRIFASICO,  CODEC_COM_EXPORTACAO, CODEC_HAN_V0, CODEC_ENTRADAS(CODEC_LISTA_TRI_COM_EXPORTACAO_V0)}};

static constexpr uint8_t CODEC_NUMERO_DE_LISTAS = CODEC_TAMANHO(CODEC_LISTAS_DOS_MUNDOS);

static constexpr uint8_t CODEC_SEM_LISTA = 0xFF;

// ---------------------------------------------------------------------------
//  Hexadecimal
// ---------------------------------------------------------------------------
//  A entrada aceita tudo, como manda o contrato: o que não seja dígito
//  hexadecimal é ignorado. Devolve o número de bytes, ou zero se o número de
//  dígitos for ímpar ou não couber. Serve a verificação do catálogo, em
//  compilação, e a comparação das tramas, em execução.
static constexpr uint8_t codecHexParaBytes(const char* texto, uint8_t* destino,
                                           uint8_t capacidade) {
  if (texto == nullptr) return 0;
  uint8_t total = 0;
  int8_t  alto  = -1;
  for (const char* p = texto; *p != '\0'; p++) {
    const int8_t valor = modbusDigitoHexadecimal(*p);
    if (valor < 0) continue;
    if (alto < 0) {
      alto = valor;
      continue;
    }
    if (total >= capacidade) return 0;
    destino[total++] = (uint8_t)(((uint8_t)alto << 4) | (uint8_t)valor);
    alto             = -1;
  }
  if (alto >= 0) return 0;
  return total;
}

//  Duas tramas são a mesma se tiverem os mesmos bytes, como manda o contrato.
static bool codecMesmaTrama(const char* a, const char* b) {
  uint8_t       bytesA[CODEC_BYTES_MAXIMOS_DA_TRAMA] = {};
  uint8_t       bytesB[CODEC_BYTES_MAXIMOS_DA_TRAMA] = {};
  const uint8_t na = codecHexParaBytes(a, bytesA, sizeof(bytesA));
  const uint8_t nb = codecHexParaBytes(b, bytesB, sizeof(bytesB));
  return na > 0 && na == nb && memcmp(bytesA, bytesB, na) == 0;
}

// ---------------------------------------------------------------------------
//  A verificação do catálogo, em compilação
// ---------------------------------------------------------------------------
//  Um erro de cópia numa trama ou num name não chega à Base: não compila. O
//  erro diz qual e porquê, num número só, como o das tabelas:
//
//      trama × 100 + motivo       "CatalogoDoCodec<905>" é a MX_09, motivo 5
//
//  Os motivos:
//     1  o name não é MX_nn, com nn = a posição + 1, ou passa dos 8 carateres
//     2  a trama não é hexadecimal, ou não tem de 4 a 20 bytes
//     3  o CRC escrito não bate com o resto da trama
//     4  o intervalo ou a validade fora dos limites do contrato
//     5  o relógio com campos ou sem doze bytes, ou outra trama sem campos
//     6  um campo sem 1, 2 ou 4 bytes, ou que não cabe nos dados
//     7  um campo que não aponta para uma primária com instante próprio, ou
//        maior do que ela
//
//  E as listas, lista × 100 + motivo, em "ListaDoCodec<N>":
//     1  uma entrada fora do catálogo, ou a lista maior do que o teto da Base
//     2  uma grandeza trazida por duas tramas da mesma lista
//     3  sem a trama do relógio

static constexpr int32_t CODEC_CATALOGO_COERENTE = -1;

static constexpr const LinhaDado* codecLinhaDoNumero(uint16_t numero) {
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    if (TABELA_DE_DADOS[i].numero == numero) return &TABELA_DE_DADOS[i];
  }
  return nullptr;
}

static constexpr int32_t codecPrimeiraTramaDoente() {
  for (uint8_t i = 0; i < CODEC_NUMERO_DE_TRAMAS; i++) {
    const CodecTrama& t = CODEC_CATALOGO[i];
    const int32_t     e = (int32_t)(i + 1) * 100;

    const char* nome = t.nome;
    if (nome == nullptr || comprimentoDoTexto(nome) > CODEC_COMPRIMENTO_MAXIMO_DO_NOME ||
        nome[0] != 'M' || nome[1] != 'X' || nome[2] != '_' ||
        nome[3] != (char)('0' + (i + 1) / 10) || nome[4] != (char)('0' + (i + 1) % 10) ||
        nome[5] != '\0') {
      return e + 1;
    }

    uint8_t       bytes[CODEC_BYTES_MAXIMOS_DA_TRAMA] = {};
    const uint8_t n = codecHexParaBytes(t.trama, bytes, CODEC_BYTES_MAXIMOS_DA_TRAMA);
    if (n < CODEC_BYTES_MINIMOS_DA_TRAMA) return e + 2;
    const uint16_t crcEscrito = (uint16_t)bytes[n - 2] | ((uint16_t)bytes[n - 1] << 8);
    if (modbusCrc(bytes, n - 2) != crcEscrito) return e + 3;

    if (t.intervaloEmMs < CODEC_INTERVALO_MINIMO_MS) return e + 4;
    if (t.validadeEmMs < 0LL || t.validadeEmMs > CODEC_VALIDADE_MAXIMA_MS) return e + 4;

    if (i == MX_01) {
      if (t.campos != nullptr || t.numeroDeCampos != 0) return e + 5;
      if (t.bytesDeDados != CODEC_BYTES_DO_RELOGIO) return e + 5;
      continue;
    }
    if (t.campos == nullptr || t.numeroDeCampos == 0 || t.bytesDeDados == 0) return e + 5;

    for (uint8_t c = 0; c < t.numeroDeCampos; c++) {
      const CodecCampo& campo = t.campos[c];
      if (campo.tamanho != 1 && campo.tamanho != 2 && campo.tamanho != 4) return e + 6;
      if ((uint16_t)campo.deslocamento + campo.tamanho > t.bytesDeDados) return e + 6;

      const LinhaDado* l = codecLinhaDoNumero(campo.numero);
      if (l == nullptr || !codecEPrimaria(*l) || !l->p.nascimento || l->elementos != 1 ||
          (l->tipo != TIPO_INTEIRO && l->tipo != TIPO_OPCAO) ||
          l->tamanhoDoElemento < campo.tamanho) {
        return e + 7;
      }
    }
  }
  return CODEC_CATALOGO_COERENTE;
}

//  Uma grandeza trazida por mais do que uma trama da lista: falso.
static constexpr bool codecCadaGrandezaDeUmaTrama(const CodecListaDoMundo& l) {
  for (uint8_t a = 0; a < l.numeroDeEntradas; a++) {
    const CodecTrama& ta = CODEC_CATALOGO[l.entradas[a]];
    for (uint8_t ca = 0; ca < ta.numeroDeCampos; ca++) {
      for (uint8_t b = a + 1; b < l.numeroDeEntradas; b++) {
        const CodecTrama& tb = CODEC_CATALOGO[l.entradas[b]];
        for (uint8_t cb = 0; cb < tb.numeroDeCampos; cb++) {
          if (ta.campos[ca].numero == tb.campos[cb].numero) return false;
        }
      }
    }
  }
  return true;
}

static constexpr int32_t codecPrimeiraListaDoente() {
  for (uint8_t i = 0; i < CODEC_NUMERO_DE_LISTAS; i++) {
    const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[i];
    const int32_t            e = (int32_t)i * 100;
    if (l.numeroDeEntradas > CODEC_MAXIMO_DA_LISTA_DA_BASE) return e + 1;
    bool temRelogio = false;
    for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
      if (l.entradas[k] >= CODEC_NUMERO_DE_TRAMAS) return e + 1;
      if (l.entradas[k] == MX_01) temRelogio = true;
    }
    if (!codecCadaGrandezaDeUmaTrama(l)) return e + 2;
    if (!temRelogio) return e + 3;
  }
  return CODEC_CATALOGO_COERENTE;
}

//  E o .existeSe das grandezas contra as listas, em "ExistenciaDoCodec<N>":
//
//      lista × 1000 + número      "ExistenciaDoCodec<4171>" é a 4.ª lista e a
//                                 grandeza 171
//
//  com a lista contada a partir de 1, pela ordem de CODEC_LISTAS_DOS_MUNDOS.
//  Uma primária existe no mundo de uma lista se e só se uma trama da lista a
//  traz. Com a lista 0, a grandeza (primária ou derivada) é INDEPENDENTE: um
//  dado do contador escreve as opções todas, para ser revisto numa opção nova.

static constexpr bool codecListaTraz(const CodecListaDoMundo& l, uint16_t numero) {
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    if (l.entradas[k] == MX_01) {
      if (numero == REGISTO_RELOGIO) return true;
      continue;
    }
    const CodecTrama& t = CODEC_CATALOGO[l.entradas[k]];
    for (uint8_t c = 0; c < t.numeroDeCampos; c++) {
      if (t.campos[c].numero == numero) return true;
    }
  }
  return false;
}

static constexpr int32_t codecPrimeiraExistenciaDoente() {
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    const LinhaDado& l = TABELA_DE_DADOS[i];
    if (codecEGrandeza(l) && l.p.existeSe == INDEPENDENTE) return l.numero;
  }
  for (uint8_t k = 0; k < CODEC_NUMERO_DE_LISTAS; k++) {
    const CodecListaDoMundo& lista = CODEC_LISTAS_DOS_MUNDOS[k];
    const uint8_t mundo = mundoDe(lista.fases == FASES_TRIFASICO, lista.temExportacao, lista.versaoHan);
    for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
      const LinhaDado& l = TABELA_DE_DADOS[i];
      if (!codecEPrimaria(l)) continue;
      if (existeNoMundo(l.p.existeSe, mundo) != codecListaTraz(lista, l.numero)) {
        return (int32_t)(k + 1) * 1000 + l.numero;
      }
    }
  }
  return CODEC_CATALOGO_COERENTE;
}

template <int32_t TRAMA_E_MOTIVO>
struct CatalogoDoCodec {
  static_assert(TRAMA_E_MOTIVO == CODEC_CATALOGO_COERENTE,
                "trama do catálogo incoerente: o número entre <> é trama x 100 + motivo "
                "(ver a verificação do catálogo no codec_mundo.cpp)");
  static constexpr bool coerente = true;
};

template <int32_t LISTA_E_MOTIVO>
struct ListaDoCodec {
  static_assert(LISTA_E_MOTIVO == CODEC_CATALOGO_COERENTE,
                "lista do mundo incoerente: o número entre <> é lista x 100 + motivo "
                "(ver a verificação do catálogo no codec_mundo.cpp)");
  static constexpr bool coerente = true;
};

static_assert(CatalogoDoCodec<codecPrimeiraTramaDoente()>::coerente, "catálogo incoerente");
static_assert(ListaDoCodec<codecPrimeiraListaDoente()>::coerente, "lista incoerente");

template <int32_t LISTA_E_NUMERO>
struct ExistenciaDoCodec {
  static_assert(LISTA_E_NUMERO == CODEC_CATALOGO_COERENTE,
                ".existeSe que não bate com as listas: o número entre <> é lista x 1000 + "
                "número da grandeza (ver a verificação do catálogo no codec_mundo.cpp)");
  static constexpr bool coerente = true;
};

static_assert(ExistenciaDoCodec<codecPrimeiraExistenciaDoente()>::coerente, ".existeSe incoerente");

//  As derivadas que o código usa têm de existir na tabela.
static_assert(CODEC_POTENCIA_ATIVA != 0xFFFF && CODEC_APARENTE_L3 != 0xFFFF,
              "uma derivada do codec_mundo não está na tabela");

// ---------------------------------------------------------------------------
//  Memória para o ArduinoJson
// ---------------------------------------------------------------------------
//  Uma lista de 30 entradas, analisada, ocupa uns quantos KB, e um /api/data
//  no pior caso dezenas. Vai à PSRAM, e só se ela faltar cai na interna.
struct CodecAlocadorPsram : ArduinoJson::Allocator {
  void* allocate(size_t tamanho) override {
    void* p = heap_caps_malloc(tamanho, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return (p != nullptr) ? p : malloc(tamanho);
  }
  void deallocate(void* p) override { heap_caps_free(p); }
  void* reallocate(void* p, size_t tamanho) override {
    void* q = heap_caps_realloc(p, tamanho, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return (q != nullptr) ? q : realloc(p, tamanho);
  }
};

static CodecAlocadorPsram codecAlocador;

// ---------------------------------------------------------------------------
//  O mundo
// ---------------------------------------------------------------------------

struct CodecMundo {
  bool          apurado;
  NumeroDeFases fases;
  bool          temExportacao;
  uint8_t       versaoHan;
};

static void codecCopiarMundo(const EstadoSondagemMundo& sondagem, void* contexto) {
  CodecMundo& m = *static_cast<CodecMundo*>(contexto);
  m.apurado     = sondagem.mundoApurado.valorJaExisteFuncao() && sondagem.mundoApurado.valor;
  if (!m.apurado) return;
  m.fases         = sondagem.numeroDeFases.valor;
  m.temExportacao = sondagem.temExportacao.valor;
  m.versaoHan     = sondagem.versaoHan.valor;
}

static void codecCopiarAlcancavel(const EstadoRede& rede, void* contexto) {
  *static_cast<bool*>(contexto) = rede.baseAlcancavel.valorJaExisteFuncao() && rede.baseAlcancavel.valor;
}

//  Sem Base alcançável não se pergunta nada, e não é falha: a ausência da
//  Base já a dizem a rede e a base.
static bool codecBaseAlcancavel() {
  bool alcancavel = false;
  redeConsultar(codecCopiarAlcancavel, &alcancavel);
  return alcancavel;
}

//  O mundo foi visto e preparado: a lista está escolhida e as grandezas
//  marcadas. Acontece uma vez por arranque.
static bool    codecMundoPreparado = false;

//  O apurado voltou a falso depois de o mundo estar preparado: o contador é
//  outro, e o reinício está pedido. Não se pergunta mais nada.
static bool    codecParado = false;

static bool    codecTrifasico     = false;
static uint8_t codecIndiceDaLista = CODEC_SEM_LISTA;

//  Que trama preenche cada linha da tabela, no mundo em vigor. É daqui que a
//  expiração tira a validade, e o log o número da trama. As derivadas e as
//  grandezas fora do mundo ficam SEM_TRAMA: não expiram por tempo.
static const uint8_t CODEC_SEM_TRAMA = 0xFF;
static uint8_t       codecTramaDaLinha[NUMERO_DE_DADOS];

//  O mínimo dos interval_ms da lista em uso: perguntar mais vezes do que a
//  Base lê não traz nada de novo.
static int64_t codecCadenciaDosDadosMs = CODEC_INTERVALO_RAPIDO_MS;

// ---------------------------------------------------------------------------
//  As grandezas da cópia de trabalho, pelo número
// ---------------------------------------------------------------------------
//  Lê-se e escreve-se SEMPRE pelo número, através da tabela. Uma grandeza que
//  não exista no mundo não se lê nem se escreve: o codecObter dá falso, o
//  codecDefinir ignora. É isso que permite às derivadas serem escritas uma vez
//  para todos os mundos.

static uint8_t* codecBase() { return reinterpret_cast<uint8_t*>(&codecTrabalho); }

static int16_t codecIndiceDaLinha(uint16_t numero) {
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    if (TABELA_DE_DADOS[i].numero == numero) return (int16_t)i;
  }
  return -1;
}

static bool codecExiste(uint16_t numero) {
  const int16_t i = codecIndiceDaLinha(numero);
  return i >= 0 && registoExisteNoContador(TABELA_DE_DADOS[i], codecBase());
}

//  Falso se não existir no mundo, ou se estiver sem valor.
static bool codecObter(uint16_t numero, int64_t& valor, int64_t& instante) {
  const int16_t i = codecIndiceDaLinha(numero);
  if (i < 0) return false;
  const LinhaDado& l = TABELA_DE_DADOS[i];
  if (!registoExisteNoContador(l, codecBase()) || !registoValorJaExiste(l, codecBase())) return false;
  valor    = valorLerInteiro(l, codecBase() + l.posicao, 0);
  instante = registoNascimento(l, codecBase());
  return true;
}

static void codecEsvaziarLinha(const LinhaDado& l) {
  memset(codecBase() + l.posicao, 0, l.tamanho);
  codecBase()[l.posicaoDoValorJaExiste] = 0;
  if (l.p.nascimento) memset(codecBase() + l.posicaoDoNascimento, 0, sizeof(int64_t));
}

static void codecDefinir(uint16_t numero, int64_t valor, int64_t instante) {
  const int16_t i = codecIndiceDaLinha(numero);
  if (i < 0) return;
  const LinhaDado& l = TABELA_DE_DADOS[i];
  if (!registoExisteNoContador(l, codecBase())) return;
  valorEscreverInteiro(l, codecBase() + l.posicao, 0, valor);
  codecBase()[l.posicaoDoValorJaExiste] = 1;
  memcpy(codecBase() + l.posicaoDoNascimento, &instante, sizeof(instante));
}

static void codecEsvaziar(uint16_t numero) {
  const int16_t i = codecIndiceDaLinha(numero);
  if (i >= 0) codecEsvaziarLinha(TABELA_DE_DADOS[i]);
}

//  Os instantes podem ser negativos: a comparação é a de sempre.
static int64_t codecMaisRecente(int64_t a, int64_t b) { return (a > b) ? a : b; }

// ---------------------------------------------------------------------------
//  Preparar o mundo — uma vez por arranque
// ---------------------------------------------------------------------------

//  Devolve o índice na tabela dos mundos, ou CODEC_SEM_LISTA.
static uint8_t codecProcurarLista(const CodecMundo& mundo) {
  for (uint8_t t = 0; t < CODEC_NUMERO_DE_LISTAS; t++) {
    const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[t];
    if (l.fases == mundo.fases && l.temExportacao == mundo.temExportacao &&
        l.versaoHan == mundo.versaoHan) {
      return t;
    }
  }
  return CODEC_SEM_LISTA;
}

//  O que existe vem do .existeSe de cada linha, que a verificação em
//  compilação confere com as listas; de cada trama da lista tira-se só que
//  grandezas preenche, pelos seus campos, e o relógio pela sua.
static void codecPrepararMundo(const CodecMundo& mundo) {
  codecTrifasico     = (mundo.fases == FASES_TRIFASICO);
  codecIndiceDaLista = codecProcurarLista(mundo);

  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    codecTramaDaLinha[i] = CODEC_SEM_TRAMA;
    if (codecEGrandeza(TABELA_DE_DADOS[i])) codecEsvaziarLinha(TABELA_DE_DADOS[i]);
  }
  marcarExistenciaNoMundo(TABELA_DE_DADOS, NUMERO_DE_DADOS, codecBase(),
                          mundoDe(codecTrifasico, mundo.temExportacao, mundo.versaoHan));

  if (codecIndiceDaLista == CODEC_SEM_LISTA) return;

  const CodecListaDoMundo& l        = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];
  int64_t                  cadencia = 0;
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    const uint8_t     t = l.entradas[k];
    const CodecTrama& d = CODEC_CATALOGO[t];
    if (cadencia == 0 || d.intervaloEmMs < cadencia) cadencia = d.intervaloEmMs;

    if (t == MX_01) {
      const int16_t i = codecIndiceDaLinha(REGISTO_RELOGIO);
      if (i >= 0) codecTramaDaLinha[i] = t;
      continue;
    }
    for (uint8_t c = 0; c < d.numeroDeCampos; c++) {
      const int16_t i = codecIndiceDaLinha(d.campos[c].numero);
      if (i >= 0) codecTramaDaLinha[i] = t;
    }
  }
  codecCadenciaDosDadosMs = (cadencia > 0) ? cadencia : CODEC_INTERVALO_RAPIDO_MS;
}

// ---------------------------------------------------------------------------
//  A reconciliação — o estado
// ---------------------------------------------------------------------------

//  Em que passo está o pedido em voo.
enum PassoDaReconciliacao : uint8_t {
  PASSO_LIVRE         = 0,
  PASSO_A_LER         = 1,   // GET /api/parameters
  PASSO_A_REMOVER     = 2,   // POST remove
  PASSO_A_ACRESCENTAR = 3    // POST upsert
};

static PassoDaReconciliacao codecPasso         = PASSO_LIVRE;
static Bilhete              codecBilheteEmVoo  = BILHETE_RECUSADO;
static int64_t              codecPedidoFeitoEm = 0;

//  Aceso quando há razão para reconciliar; apaga-se quando a lista fica certa.
static bool    codecPedidoDeReconciliacao = false;
static int64_t codecProximaTentativaEmMs  = 0;

//  Quantas entradas se removeram e acrescentaram nesta reconciliação.
static uint8_t codecAlteracoes = 0;

//  Por posição na lista do mundo: falta, ou está diferente, e vai no upsert.
static bool codecPrecisaDeUpsert[CODEC_MAXIMO_DA_LISTA_DA_BASE];

static SituacaoDaListaDaBase codecSituacao            = LISTA_A_ESPERA_DO_MUNDO;
static int32_t               codecCodigoDaUltimaFalha = 0;   // 0 = sem falha

//  POSSE DO CORPO: a caixa da base copia o PedidoHttp, não o texto. Este
//  buffer é da tarefa, nunca sai de âmbito, e só se reescreve depois de o
//  pedido anterior ter sido colhido — ou abandonado e seguido de um GET já
//  respondido. A base serve um pedido de cada vez, por ordem.
static char* codecCorpo = nullptr;

//  A primeira lista acertada de cada arranque vai ao log mesmo sem alterações,
//  para os logs de um arranque dizerem que a lista foi conferida.
static bool codecJaAcertouNesteArranque = false;

// ---------------------------------------------------------------------------
//  A descodificação — o estado
// ---------------------------------------------------------------------------

//  O desfecho da última resposta de cada trama. Serve os logs, que só saem nas
//  transições. Um desfecho por causa, para o log dizer qual foi.
enum DesfechoDaTrama : uint8_t {
  DESFECHO_NENHUM      = 0,
  DESFECHO_VALIDA      = 1,
  DESFECHO_SILENCIO    = 2,
  DESFECHO_EXCECAO     = 3,
  DESFECHO_CRC         = 4,
  DESFECHO_MAL_FORMADA = 5,
  DESFECHO_COMPRIMENTO = 6
};

//  Por trama, indexado pelo catálogo:
//    ultimoAt       o at da última entrada tratada. Um at igual é a mesma
//                   leitura da Base, e salta-se.
//    desfecho       o da última resposta tratada, e o detalhe que foi ao log.
//    falhaDita      há no log uma falha desta trama que ainda não teve volta.
//    silencioDito   o silêncio desta trama já saiu no log, sozinho.
static int64_t         codecUltimoAt[CODEC_NUMERO_DE_TRAMAS];
static bool            codecTemAt[CODEC_NUMERO_DE_TRAMAS];
static DesfechoDaTrama codecDesfecho[CODEC_NUMERO_DE_TRAMAS];
static int32_t         codecDetalhe[CODEC_NUMERO_DE_TRAMAS];
static bool            codecFalhaDita[CODEC_NUMERO_DE_TRAMAS];
static bool            codecSilencioDito[CODEC_NUMERO_DE_TRAMAS];

//  Todas as tramas da última resposta vieram em silêncio, e já se disse.
static bool codecContadorEmSilencio  = false;
static bool codecSilencioConhecido   = false;   // houve pelo menos uma resposta tratada

//  O GET do /api/data, com bilhete PRÓPRIO: corre ao lado da reconciliação.
static Bilhete codecBilheteDosDados        = BILHETE_RECUSADO;
static int64_t codecDadosPedidosEm         = 0;
static int64_t codecProximoPedidoDeDadosEm = 0;

static uint32_t codecDadosRespondidos      = 0;
static uint32_t codecDadosFalhados         = 0;
static int32_t  codecUltimoCodigoDosDados  = 0;
static bool     codecTemCodigoDosDados     = false;

//  O canal dos dados. A recusa diz-se nas transições: uma recusa com o código
//  de antes não se repete, mesmo depois de uma passagem por sem transação. O
//  fim dela diz-se quando o canal volta a bom.
static bool          codecCanalConhecido = false;
static CanalDosDados codecCanal          = CANAL_SEM_TRANSACAO;
static bool          codecRecusaDita     = false;
static int32_t       codecCodigoDaRecusa = 0;

// ---------------------------------------------------------------------------
//  A reconciliação — desfechos
// ---------------------------------------------------------------------------
//  Os logs saem só nas TRANSIÇÕES: uma falha que se repete de 30 em 30 s
//  aparece uma vez, e o acerto seguinte diz que passou.

static void codecFalhar(int32_t codigo) {
  codecPasso = PASSO_LIVRE;
  if (codecSituacao != LISTA_FALHOU || codecCodigoDaUltimaFalha != codigo) {
    registarLog(LOG_AVISO, LOG_LISTA_DA_BASE_RECUSADA, codigo);
  }
  codecSituacao             = LISTA_FALHOU;
  codecCodigoDaUltimaFalha  = codigo;
  codecProximaTentativaEmMs = agoraEmMs() + CODEC_PAUSA_DEPOIS_DE_FALHA_MS;
}

static void codecBaseCheia() {
  codecPasso = PASSO_LIVRE;
  if (codecSituacao != LISTA_BASE_CHEIA) registarLog(LOG_AVISO, LOG_LISTA_DA_BASE_CHEIA, 0);
  codecSituacao             = LISTA_BASE_CHEIA;
  codecCodigoDaUltimaFalha  = 400;
  codecProximaTentativaEmMs = agoraEmMs() + CODEC_PAUSA_COM_BASE_CHEIA_MS;
}

//  Três casos com log, e só estes:
//    - houve alterações                            NOTA, valor = alterações
//    - voltou a ficar certa depois de uma falha    NOTA, valor = alterações
//    - a primeira do arranque, mesmo sem nada      DETALHE, valor = 0
static void codecAcertada() {
  codecPasso = PASSO_LIVRE;
  const bool vinhaDeFalha = (codecSituacao == LISTA_FALHOU || codecSituacao == LISTA_BASE_CHEIA);
  if (codecAlteracoes > 0 || vinhaDeFalha) {
    registarLog(LOG_NOTA, LOG_LISTA_DA_BASE_ACERTADA, (int32_t)codecAlteracoes);
  } else if (!codecJaAcertouNesteArranque) {
    registarLog(LOG_DETALHE, LOG_LISTA_DA_BASE_ACERTADA, 0);
  }
  codecJaAcertouNesteArranque = true;
  codecSituacao               = LISTA_ACERTADA;
  codecCodigoDaUltimaFalha    = 0;
  codecPedidoDeReconciliacao  = false;
}

// ---------------------------------------------------------------------------
//  A reconciliação — conversa com a Base
// ---------------------------------------------------------------------------

//  Desistir é libertar: a base pode ainda estar a trabalhar o pedido, e o
//  lugar só se larga quando ela responder.
static void codecAbandonarPedido() {
  if (codecBilheteEmVoo != BILHETE_RECUSADO) baseLibertar(codecBilheteEmVoo);
  codecBilheteEmVoo = BILHETE_RECUSADO;
  codecPasso        = PASSO_LIVRE;
}

static void codecAbandonarPedidoDeDados() {
  if (codecBilheteDosDados != BILHETE_RECUSADO) baseLibertar(codecBilheteDosDados);
  codecBilheteDosDados = BILHETE_RECUSADO;
}

static bool codecGarantirCorpo() {
  if (codecCorpo != nullptr) return true;
  codecCorpo = (char*)heap_caps_malloc(CODEC_CAPACIDADE_DO_CORPO, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (codecCorpo == nullptr) codecCorpo = (char*)malloc(CODEC_CAPACIDADE_DO_CORPO);
  return codecCorpo != nullptr;
}

//  Um corpo que não caiba não se trunca: JSON truncado é pior do que nenhum.
static bool codecSerializar(JsonDocument& documento, size_t& tamanho) {
  if (documento.overflowed() || !codecGarantirCorpo() ||
      measureJson(documento) + 1 > CODEC_CAPACIDADE_DO_CORPO) {
    codecFalhar(LISTA_NAO_COUBE);
    return false;
  }
  tamanho = serializeJson(documento, codecCorpo, CODEC_CAPACIDADE_DO_CORPO);
  return true;
}

//  Entrega o pedido e sai. O resultado colhe-se nos ciclos seguintes.
static void codecPedir(MetodoHttp metodo, size_t tamanhoDoCorpo, PassoDaReconciliacao passo) {
  PedidoHttp pedido     = {};
  pedido.metodo         = metodo;
  pedido.caminho        = ROTA_DA_BASE_PARAMETROS;   // literal: vive sempre
  pedido.corpo          = (metodo == METODO_POST) ? codecCorpo : nullptr;
  pedido.tamanhoDoCorpo = (metodo == METODO_POST) ? tamanhoDoCorpo : 0;
  pedido.limiteEmMs     = 0;                         // o da base

  const Bilhete bilhete = basePedir(pedido);
  if (bilhete == BILHETE_RECUSADO) {
    //  Caixa da base cheia: nem se tentou.
    codecFalhar(BASE_NAO_TENTADO);
    return;
  }
  codecBilheteEmVoo  = bilhete;
  codecPasso         = passo;
  codecPedidoFeitoEm = agoraEmMs();
}

//  Posição de um name na lista em uso, ou -1.
static int16_t codecPosicaoNaLista(const char* nome) {
  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    if (strcmp(nome, CODEC_CATALOGO[l.entradas[k]].nome) == 0) return (int16_t)k;
  }
  return -1;
}

static bool codecEDoMostrador(const char* nome) {
  return strncmp(nome, CODEC_PREFIXO_DOS_PARAMETROS, sizeof(CODEC_PREFIXO_DOS_PARAMETROS) - 1) == 0;
}

//  Os quatro campos (o name já se sabe igual). Campo em falta ou com tipo
//  errado conta como diferente: o upsert repõe-no.
static bool codecEntradaIgual(JsonObjectConst entrada, uint8_t indiceNoCatalogo) {
  const CodecTrama& d = CODEC_CATALOGO[indiceNoCatalogo];
  if (!entrada["frame"].is<const char*>())   return false;
  if (!entrada["interval_ms"].is<int64_t>()) return false;
  if (!entrada["expiry_ms"].is<int64_t>())   return false;
  if (!codecMesmaTrama(entrada["frame"].as<const char*>(), d.trama)) return false;
  if (entrada["interval_ms"].as<int64_t>() != d.intervaloEmMs)       return false;
  if (entrada["expiry_ms"].as<int64_t>()   != d.validadeEmMs)        return false;
  return true;
}

//  Compara a lista da Base com a do mundo. Só olha para as entradas MX.
//    numeroARemover      MX que o mundo não usa; se aRemover não for nulo,
//                        copia-as para lá completas, como o remove exige
//    numeroAAcrescentar  do mundo em falta ou diferentes; ficam marcadas no
//                        codecPrecisaDeUpsert
static void codecComparar(JsonArrayConst parametros, JsonArray* aRemover, uint8_t& numeroARemover,
                          uint8_t& numeroAAcrescentar) {
  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];

  bool igual[CODEC_MAXIMO_DA_LISTA_DA_BASE] = {};
  numeroARemover = 0;

  for (JsonObjectConst entrada : parametros) {
    if (!entrada["name"].is<const char*>()) continue;   // não é nosso saber o que é
    const char* nome = entrada["name"].as<const char*>();
    if (!codecEDoMostrador(nome)) continue;             // de terceiros: não se toca

    const int16_t k = codecPosicaoNaLista(nome);
    if (k < 0) {
      if (numeroARemover < 0xFF) numeroARemover++;
      if (aRemover != nullptr) aRemover->add(entrada);
      continue;
    }
    if (codecEntradaIgual(entrada, l.entradas[k])) igual[k] = true;
  }

  numeroAAcrescentar = 0;
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    codecPrecisaDeUpsert[k] = !igual[k];
    if (!igual[k]) numeroAAcrescentar++;
  }
}

static void codecEnviarAcrescento() {
  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];

  JsonDocument documento(&codecAlocador);
  documento["version"] = CODEC_VERSAO_DO_CONTRATO;
  documento["action"]  = "upsert";
  JsonArray lista      = documento["parameters"].to<JsonArray>();

  uint8_t quantas = 0;
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    if (!codecPrecisaDeUpsert[k]) continue;
    const CodecTrama& d    = CODEC_CATALOGO[l.entradas[k]];
    JsonObject entrada     = lista.add<JsonObject>();
    entrada["name"]        = d.nome;
    entrada["frame"]       = d.trama;
    entrada["interval_ms"] = d.intervaloEmMs;
    entrada["expiry_ms"]   = d.validadeEmMs;
    quantas++;
  }

  size_t tamanho = 0;
  if (!codecSerializar(documento, tamanho)) return;
  codecAlteracoes += quantas;
  codecPedir(METODO_POST, tamanho, PASSO_A_ACRESCENTAR);
}

//  O remove leva as entradas tal como a Base as devolveu: o contrato exige os
//  quatro campos, e quem os conhece é a Base, não o catálogo.
static void codecEnviarRemocao(JsonDocument& remocao, uint8_t quantas) {
  size_t tamanho = 0;
  if (!codecSerializar(remocao, tamanho)) return;
  codecAlteracoes += quantas;
  codecPedir(METODO_POST, tamanho, PASSO_A_REMOVER);
}

//  O código de falha de um JSON que não se analisa, com a causa dentro. Serve
//  a lista e os dados.
static int32_t codecCodigoDoJson(DeserializationError erro) {
  return LISTA_JSON_ILEGIVEL - (int32_t)erro.code();
}

//  Colhe o pedido em voo e decide o passo seguinte. Todas as respostas 200 —
//  do GET e dos dois POST — trazem a lista no mesmo formato, e por isso a
//  mesma comparação serve as três.
static void codecTratarResposta() {
  RespostaHttp resposta = {};
  if (!baseColher(codecBilheteEmVoo, resposta)) {
    if ((agoraEmMs() - codecPedidoFeitoEm) >= CODEC_PRAZO_DO_PEDIDO_MS) {
      codecAbandonarPedido();
      codecFalhar(LISTA_SEM_RESPOSTA);
    }
    return;
  }

  const Bilhete              bilhete = codecBilheteEmVoo;
  const PassoDaReconciliacao passo   = codecPasso;
  codecBilheteEmVoo                  = BILHETE_RECUSADO;
  codecPasso                         = PASSO_LIVRE;

  //  O corpo vive na PSRAM do lugar da base. Analisa-se primeiro e liberta-se
  //  logo a seguir: com a entrada em const char*, o ArduinoJson copia as
  //  strings para o documento.
  JsonDocument         documento(&codecAlocador);
  DeserializationError erro = DeserializationError::EmptyInput;
  if (resposta.corpo != nullptr) erro = deserializeJson(documento, resposta.corpo, resposta.tamanho);
  const bool lido = (erro == DeserializationError::Ok);
  baseLibertar(bilhete);

  if (resposta.codigo != 200) {
    const bool cheia = lido && resposta.codigo == 400 && documento["error"].is<const char*>() &&
                       strcmp(documento["error"].as<const char*>(), "too_many_parameters") == 0;
    if (cheia) codecBaseCheia();
    else       codecFalhar(resposta.codigo);
    return;
  }
  if (!lido) {
    codecFalhar(codecCodigoDoJson(erro));
    return;
  }
  if (!documento["parameters"].is<JsonArrayConst>()) {
    codecFalhar(LISTA_FORMA_INESPERADA);
    return;
  }
  JsonArrayConst parametros = documento["parameters"].as<JsonArrayConst>();

  uint8_t aRemover = 0, aAcrescentar = 0;

  if (passo == PASSO_A_LER) {
    JsonDocument remocao(&codecAlocador);
    remocao["version"] = CODEC_VERSAO_DO_CONTRATO;
    remocao["action"]  = "remove";
    JsonArray lista    = remocao["parameters"].to<JsonArray>();

    codecComparar(parametros, &lista, aRemover, aAcrescentar);

    if (aRemover > 0)          codecEnviarRemocao(remocao, aRemover);
    else if (aAcrescentar > 0) codecEnviarAcrescento();
    else                       codecAcertada();
    return;
  }

  //  Depois de um POST: a lista devolvida é a que está a valer.
  codecComparar(parametros, nullptr, aRemover, aAcrescentar);
  if (aRemover > 0) {
    codecFalhar(LISTA_NAO_CONFERE);
    return;
  }
  if (aAcrescentar > 0) {
    if (passo == PASSO_A_REMOVER) codecEnviarAcrescento();
    else                          codecFalhar(LISTA_NAO_CONFERE);
    return;
  }
  codecAcertada();
}

//  Uma vez por ciclo, com o mundo preparado e lista; nunca espera.
static void codecReconciliar() {
  if (codecPasso != PASSO_LIVRE) {
    codecTratarResposta();
    return;
  }
  if (!codecPedidoDeReconciliacao) return;
  if (agoraEmMs() < codecProximaTentativaEmMs) return;

  //  Sem Base alcançável não há tentativa, logo não há falha a contar.
  if (!codecBaseAlcancavel()) return;

  //  Numa nova tentativa depois de falhar, a situação continua a ser a falha
  //  até haver desfecho: o ecrã não pisca para "a reconciliar" de 30 em 30 s.
  if (codecSituacao != LISTA_FALHOU && codecSituacao != LISTA_BASE_CHEIA) {
    codecSituacao = LISTA_A_RECONCILIAR;
  }
  codecAlteracoes = 0;
  codecPedir(METODO_GET, 0, PASSO_A_LER);
}

//  Para a descodificação: falta no /api/data uma entrada que o mundo precisa,
//  ou uma nossa tem a frame mudada. Se já estiver a reconciliar ou à espera
//  de nova tentativa, não muda nada.
static void codecPedirReconciliacao() {
  if (codecPedidoDeReconciliacao) return;
  codecPedidoDeReconciliacao = true;
  codecProximaTentativaEmMs  = 0;
}

// ---------------------------------------------------------------------------
//  A descodificação de uma resposta
// ---------------------------------------------------------------------------

//  Sem sinal e big-endian, como todos os registos numéricos do contador.
static int64_t codecLerSemSinal(const uint8_t* dados, uint8_t tamanho) {
  int64_t valor = 0;
  for (uint8_t i = 0; i < tamanho; i++) valor = (valor << 8) | (int64_t)dados[i];
  return valor;
}

//  Todos os campos da trama, com o mesmo instante. O comprimento já foi
//  conferido por quem chama, portanto todos cabem.
static void codecDescodificarCampos(uint8_t trama, const uint8_t* dados, int64_t instante) {
  const CodecTrama& d = CODEC_CATALOGO[trama];
  for (uint8_t c = 0; c < d.numeroDeCampos; c++) {
    const CodecCampo& campo = d.campos[c];
    codecDefinir(campo.numero, codecLerSemSinal(dados + campo.deslocamento, campo.tamanho),
                 instante);
  }
}

//  Os doze bytes do relógio, tal como vieram.
static void codecGuardarRelogio(const uint8_t* dados, int64_t instante) {
  codecTrabalho.relogioDoContadorCru.definir(dados, instante);
}

//  Uma entrada do values[], já correlacionada com a sua trama e com o at novo.
//  Valida, descodifica, e regista as transições — todas exceto as do
//  silêncio, que dependem do resto da resposta. Por isso devolve o desfecho.
//
//  O endereço e a função esperados tiram-se da própria trama do catálogo: é a
//  resposta àquela pergunta que se espera, e mais nenhuma.
//
//  A VOLTA A VÁLIDA diz-se só para uma falha que se disse. O fim do silêncio
//  de todas as tramas diz-se numa linha só, pela codecRegistarSilencio.
static DesfechoDaTrama codecTratarLeitura(uint8_t trama, const char* texto, int64_t instante) {
  const CodecTrama& d = CODEC_CATALOGO[trama];

  uint8_t pergunta[CODEC_BYTES_MAXIMOS_DA_TRAMA] = {};
  codecHexParaBytes(d.trama, pergunta, sizeof(pergunta));   // conferida em compilação

  TramaModbus            resposta;
  const ResultadoDaTrama resultado = modbusValidarTrama(texto, pergunta[0], pergunta[1], resposta);

  DesfechoDaTrama desfecho = DESFECHO_VALIDA;
  int32_t         detalhe  = 0;
  switch (resultado) {
    case TRAMA_SEM_TEXTO:
      desfecho = DESFECHO_SILENCIO;
      break;
    case TRAMA_EXCECAO:
      desfecho = DESFECHO_EXCECAO;
      detalhe  = (int32_t)resposta.codigoDeExcecao;
      break;
    case TRAMA_CRC_INVALIDO:
      desfecho = DESFECHO_CRC;
      break;
    case TRAMA_VALIDA:
      if (resposta.numeroDeBytes != d.bytesDeDados) {
        desfecho = DESFECHO_COMPRIMENTO;
        detalhe  = (int32_t)resposta.numeroDeBytes;
      } else if (trama == MX_01) {
        codecGuardarRelogio(resposta.dados, instante);
      } else {
        codecDescodificarCampos(trama, resposta.dados, instante);
      }
      break;
    default:
      //  Hexadecimal, curta, longa, comprimento incoerente, endereço ou função:
      //  o próprio resultado vai no detalhe.
      desfecho = DESFECHO_MAL_FORMADA;
      detalhe  = (int32_t)resultado;
      break;
  }

  const DesfechoDaTrama anterior = codecDesfecho[trama];
  const bool            mudou    = (desfecho != anterior) || (detalhe != codecDetalhe[trama]);
  codecDesfecho[trama]           = desfecho;
  codecDetalhe[trama]            = detalhe;
  if (desfecho != DESFECHO_SILENCIO) codecSilencioDito[trama] = false;

  const int32_t valor = (int32_t)(trama + 1) * 1000 + detalhe;

  if (mudou) {
    uint16_t codigo = 0;
    switch (desfecho) {
      case DESFECHO_EXCECAO:     codigo = LOG_TRAMA_EXCECAO_MODBUS;     break;
      case DESFECHO_CRC:         codigo = LOG_TRAMA_CRC_ERRADO;         break;
      case DESFECHO_MAL_FORMADA: codigo = LOG_TRAMA_MAL_FORMADA;        break;
      case DESFECHO_COMPRIMENTO: codigo = LOG_TRAMA_COMPRIMENTO_ERRADO; break;
      default:                   break;
    }
    if (codigo != 0) {
      registarLog(LOG_AVISO, codigo, valor);
      codecFalhaDita[trama] = true;
    }
  }

  if (desfecho == DESFECHO_VALIDA) {
    const bool doSilencioGeral = (anterior == DESFECHO_SILENCIO) && codecContadorEmSilencio;
    if (doSilencioGeral) {
      codecFalhaDita[trama] = false;
    } else if (codecFalhaDita[trama]) {
      codecFalhaDita[trama] = false;
      registarLog(LOG_NOTA, LOG_VALOR_VOLTOU, (int32_t)(trama + 1) * 1000);
    }
  }
  return desfecho;
}

// ---------------------------------------------------------------------------
//  O canal dos dados
// ---------------------------------------------------------------------------

//  A Base não falou, ou nem se tentou: são as duas gamas que outros já dizem —
//  a do HTTPClient e o "não tentado" da base. Todos os outros negativos são do
//  próprio Mostrador, e ninguém mais os conta.
static bool codecSemTransacao(int32_t codigo) {
  return (codigo >= -11 && codigo <= -1) || codigo == BASE_NAO_TENTADO;
}

static void codecDefinirCanal(CanalDosDados canal) {
  codecCanal          = canal;
  codecCanalConhecido = true;
}

static void codecCanalRecusado(int32_t codigo) {
  if (!codecRecusaDita || codecCodigoDaRecusa != codigo) {
    registarLog(LOG_AVISO, LOG_DADOS_DA_BASE_RECUSADOS, codigo);
    codecRecusaDita     = true;
    codecCodigoDaRecusa = codigo;
  }
  codecDefinirCanal(CANAL_RECUSADO);
}

static void codecCanalBom() {
  if (codecRecusaDita) {
    registarLog(LOG_NOTA, LOG_DADOS_DA_BASE_RECUSADOS, 200);
    codecRecusaDita     = false;
    codecCodigoDaRecusa = 0;
  }
  codecDefinirCanal(CANAL_BOM);
}

static void codecCanalFalhou(int32_t codigo) {
  codecDadosFalhados++;
  codecUltimoCodigoDosDados = codigo;
  codecTemCodigoDosDados    = true;
  if (codecSemTransacao(codigo)) codecDefinirCanal(CANAL_SEM_TRANSACAO);
  else                           codecCanalRecusado(codigo);
}

// ---------------------------------------------------------------------------
//  O pedido do /api/data
// ---------------------------------------------------------------------------

//  Sem Base alcançável não há pedido, e não é falha. Conta como canal sem
//  transação, para as expirações que se seguirem já terem causa. Caixa cheia
//  também não é falha: tenta-se no ciclo seguinte.
static void codecPedirDados() {
  if (!codecBaseAlcancavel()) {
    codecDefinirCanal(CANAL_SEM_TRANSACAO);
    return;
  }

  PedidoHttp pedido     = {};
  pedido.metodo         = METODO_GET;
  pedido.caminho        = ROTA_DA_BASE_DADOS;   // literal: vive sempre
  pedido.corpo          = nullptr;
  pedido.tamanhoDoCorpo = 0;
  pedido.limiteEmMs     = 0;                    // o da base

  const Bilhete bilhete = basePedir(pedido);
  if (bilhete == BILHETE_RECUSADO) return;

  codecBilheteDosDados = bilhete;
  codecDadosPedidosEm  = agoraEmMs();

  //  Provisório: vale se a resposta falhar ou não trouxer previsão. Uma
  //  resposta boa substitui-o pelo que a fase da Base disser.
  codecProximoPedidoDeDadosEm = codecDadosPedidosEm + codecCadenciaDosDadosMs;
}

//  O silêncio da resposta inteira sai numa linha só, com valor 0: o canal
//  caiu, e uma linha por trama diria o mesmo oito vezes. Silêncio de algumas
//  sai trama a trama, com o número dela.
//
//  Quando o silêncio geral acaba, diz-se também numa linha só — o "valor
//  voltou" com valor 0 — e esquece-se o que já fora dito por trama.
static void codecRegistarSilencio(const bool* caladaAgora, uint8_t tratadas, uint8_t caladas) {
  if (tratadas == 0) return;
  codecSilencioConhecido = true;

  if (caladas == tratadas) {
    if (!codecContadorEmSilencio) {
      registarLog(LOG_AVISO, LOG_CONTADOR_EM_SILENCIO, 0);
      codecContadorEmSilencio = true;
    }
    return;
  }

  if (codecContadorEmSilencio) {
    codecContadorEmSilencio = false;
    registarLog(LOG_NOTA, LOG_VALOR_VOLTOU, 0);
    for (uint8_t t = 0; t < CODEC_NUMERO_DE_TRAMAS; t++) codecSilencioDito[t] = false;
  }

  for (uint8_t t = 0; t < CODEC_NUMERO_DE_TRAMAS; t++) {
    if (!caladaAgora[t] || codecSilencioDito[t]) continue;
    codecSilencioDito[t] = true;
    codecFalhaDita[t]    = true;
    registarLog(LOG_AVISO, LOG_CONTADOR_EM_SILENCIO, (int32_t)(t + 1) * 1000);
  }
}

//  Colhe o /api/data e trata cada entrada nossa.
//
//  O INSTANTE DE CADA LEITURA
//    A Base dá o tempo dela quando respondeu (now) e quando leu (at). O now
//    corresponde, no nosso relógio, a algures entre o envio e a chegada da
//    resposta; assume-se o meio, e o erro fica em metade da duração do pedido.
//
//        instante = chegada - duração / 2 - (now - at)
//
//    Pode sair negativo — a Base não reinicia quando o Mostrador reinicia — e
//    não se descarta nem se corta: é a idade verdadeira.
//
//  O GET SEGUE A FASE DA BASE, em vez de um período fixo. Com dois relógios
//  independentes a ler de 10 em 10 s, a fase fica quase parada, e o GET pode
//  cair logo antes de a Base renovar as tramas. Cada resposta traz o at de
//  cada trama, e daí sai quando a Base a volta a ler: at + interval_ms, no
//  nosso relógio. O GET seguinte marca-se para logo depois da última dessas
//  renovações, mais uma folga. Só contam as tramas da cadência mínima: o
//  relógio, de 60 em 60 s, puxaria o pedido para longe das outras. O chão em
//  metade da cadência e o teto numa cadência guardam os casos em que a
//  previsão não serve.
//
//  O QUE PEDE RECONCILIAÇÃO: uma entrada da lista do mundo que não venha, ou
//  uma nossa com a frame mudada. Só com a lista já acertada: até lá, faltar é
//  o normal.
static void codecColherDados() {
  RespostaHttp resposta = {};
  if (!baseColher(codecBilheteDosDados, resposta)) {
    if ((agoraEmMs() - codecDadosPedidosEm) >= CODEC_PRAZO_DO_PEDIDO_MS) {
      codecAbandonarPedidoDeDados();
      codecCanalFalhou(LISTA_SEM_RESPOSTA);
    }
    return;
  }

  const Bilhete bilhete = codecBilheteDosDados;
  codecBilheteDosDados  = BILHETE_RECUSADO;

  //  Só os campos que se usam: as entradas de terceiros vêm na mesma, mas sem
  //  nada a mais.
  JsonDocument filtro;
  filtro["now"]                   = true;
  filtro["values"][0]["name"]     = true;
  filtro["values"][0]["frame"]    = true;
  filtro["values"][0]["response"] = true;
  filtro["values"][0]["at"]       = true;

  JsonDocument         documento(&codecAlocador);
  DeserializationError erro = DeserializationError::EmptyInput;
  if (resposta.codigo == 200 && resposta.corpo != nullptr) {
    erro = deserializeJson(documento, resposta.corpo, resposta.tamanho,
                           DeserializationOption::Filter(filtro));
  }
  baseLibertar(bilhete);

  //  Três causas diferentes, cada uma com o seu código: a Base não serviu, o
  //  JSON não se analisa, ou analisa-se e falta o que o contrato garante.
  int32_t falha = 0;
  if (resposta.codigo != 200) {
    falha = resposta.codigo;
  } else if (erro != DeserializationError::Ok) {
    falha = codecCodigoDoJson(erro);
  } else if (!documento["now"].is<int64_t>() || !documento["values"].is<JsonArrayConst>()) {
    falha = LISTA_FORMA_INESPERADA;
  }
  if (falha != 0) {
    codecCanalFalhou(falha);
    return;
  }
  codecDadosRespondidos++;
  codecUltimoCodigoDosDados = 200;
  codecTemCodigoDosDados    = true;
  codecCanalBom();

  const int64_t agoraDaBase = documento["now"].as<int64_t>();
  const int64_t referencia  = resposta.chegadaEmMs - resposta.duracaoEmMs / 2LL;

  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];

  bool presente[CODEC_MAXIMO_DA_LISTA_DA_BASE] = {};
  bool divergente                              = false;

  bool    temPrevisao     = false;
  int64_t ultimaRenovacao = 0;

  //  Para o silêncio: que tramas se trataram nesta resposta, e quais vieram
  //  caladas. Só contam as tratadas — uma com o at de antes não diz nada novo.
  bool    caladaAgora[CODEC_NUMERO_DE_TRAMAS] = {};
  uint8_t tratadas = 0;
  uint8_t caladas  = 0;

  for (JsonObjectConst entrada : documento["values"].as<JsonArrayConst>()) {
    if (!entrada["name"].is<const char*>()) continue;
    const char* nome = entrada["name"].as<const char*>();
    if (!codecEDoMostrador(nome)) continue;   // de terceiros

    const int16_t k = codecPosicaoNaLista(nome);
    if (k < 0) continue;                      // MX que o mundo não usa
    presente[k]         = true;
    const uint8_t trama = l.entradas[k];

    if (!entrada["frame"].is<const char*>() ||
        !codecMesmaTrama(entrada["frame"].as<const char*>(), CODEC_CATALOGO[trama].trama)) {
      divergente = true;
      continue;
    }

    if (!entrada["at"].is<int64_t>()) continue;
    const int64_t at = entrada["at"].as<int64_t>();

    //  A previsão conta também com as tramas que não mudaram: o at delas diz
    //  na mesma quando a Base as vai reler.
    if (CODEC_CATALOGO[trama].intervaloEmMs == codecCadenciaDosDadosMs) {
      const int64_t renovacao = referencia - (agoraDaBase - at) + CODEC_CATALOGO[trama].intervaloEmMs;
      if (!temPrevisao || renovacao > ultimaRenovacao) ultimaRenovacao = renovacao;
      temPrevisao = true;
    }

    if (codecTemAt[trama] && codecUltimoAt[trama] == at) continue;
    codecTemAt[trama]    = true;
    codecUltimoAt[trama] = at;

    const char* texto =
        entrada["response"].is<const char*>() ? entrada["response"].as<const char*>() : nullptr;
    const DesfechoDaTrama desfecho = codecTratarLeitura(trama, texto, referencia - (agoraDaBase - at));
    tratadas++;
    if (desfecho == DESFECHO_SILENCIO) {
      caladaAgora[trama] = true;
      caladas++;
    }
  }

  codecRegistarSilencio(caladaAgora, tratadas, caladas);

  bool falta = divergente;
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    if (!presente[k]) falta = true;
  }
  if (falta && codecSituacao == LISTA_ACERTADA) codecPedirReconciliacao();

  if (temPrevisao) {
    const int64_t agora  = agoraEmMs();
    const int64_t chao   = agora + codecCadenciaDosDadosMs / 2LL;
    const int64_t teto   = agora + codecCadenciaDosDadosMs + CODEC_FOLGA_DA_VOLTA_MS;
    int64_t       quando = ultimaRenovacao + CODEC_FOLGA_DA_VOLTA_MS;
    if (quando < chao) quando = chao;
    if (quando > teto) quando = teto;
    codecProximoPedidoDeDadosEm = quando;
  }
}

//  Uma vez por ciclo: colhe se houver pedido em voo; senão, pede quando chegar
//  a altura.
static void codecTratarDados() {
  if (codecBilheteDosDados != BILHETE_RECUSADO) {
    codecColherDados();
    return;
  }
  if (agoraEmMs() < codecProximoPedidoDeDadosEm) return;
  codecPedirDados();
}

// ---------------------------------------------------------------------------
//  Expiração
// ---------------------------------------------------------------------------

//  Uma expiração vai ao log só quando mais nada a explica: com o canal bom e a
//  última resposta da trama válida, a Base deixou de a ler. Uma expiração que
//  se disse fica como falha dita, e a volta diz-se.
static void codecRegistarExpiracao(uint8_t trama) {
  if (codecFalhaDita[trama]) return;
  if (!codecCanalConhecido || codecCanal != CANAL_BOM) return;
  if (codecDesfecho[trama] != DESFECHO_VALIDA) return;
  codecFalhaDita[trama] = true;
  registarLog(LOG_AVISO, LOG_VALOR_EXPIROU, (int32_t)(trama + 1) * 1000);
}

//  Esvazia o que apodreceu, mesmo sem chegar nada de novo. A validade é a da
//  trama que preenche a grandeza; as da mesma trama expiram juntas. As
//  derivadas não expiram por tempo: recalculam-se a seguir.
static void codecExpirar() {
  const int64_t agora = agoraEmMs();
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) {
    const uint8_t trama = codecTramaDaLinha[i];
    if (trama == CODEC_SEM_TRAMA) continue;
    const LinhaDado& l = TABELA_DE_DADOS[i];
    if (!registoValorJaExiste(l, codecBase())) continue;
    if ((agora - registoNascimento(l, codecBase())) <= CODEC_CATALOGO[trama].validadeEmMs) continue;
    codecEsvaziarLinha(l);
    codecRegistarExpiracao(trama);
  }
}

// ---------------------------------------------------------------------------
//  Derivadas
// ---------------------------------------------------------------------------
//  Só as junções do catálogo de comandos (ver o codec_mundo_dados.h). Quem
//  decide a forma é o existe de cada parcela, e não a versão HAN nem a
//  exportação: as listas do mundo já dizem o que se lê.
//
//  NÃO HÁ CORREÇÕES: o que se mostra é o que o contador leu. Na V0 o S pode
//  ficar abaixo do |P|, porque a corrente só tem uma casa decimal.

//  O P de um canal.
static void codecDerivarPotenciaAtiva(uint16_t importada, uint16_t exportada, uint16_t destino) {
  int64_t mais = 0, instante = 0;
  if (!codecObter(importada, mais, instante)) {
    codecEsvaziar(destino);
    return;
  }
  int64_t menos = 0;
  if (codecExiste(exportada)) {
    int64_t instanteDoMenos = 0;
    if (!codecObter(exportada, menos, instanteDoMenos)) {
      codecEsvaziar(destino);
      return;
    }
    instante = codecMaisRecente(instante, instanteDoMenos);
  }
  codecDefinir(destino, mais - menos, instante);
}

//  O S de um canal: soma das parcelas lidas, ou V x I quando não as há.
//  Décimas de V vezes décimas de A dão centésimos de VA, e arredonda-se ao VA
//  POR EXCESSO: 972,01 VA é 973.
static void codecDerivarAparente(uint16_t importada, uint16_t exportada, uint16_t tensao,
                                 uint16_t corrente, uint16_t destino) {
  if (codecExiste(importada)) {
    int64_t mais = 0, instante = 0;
    if (!codecObter(importada, mais, instante)) {
      codecEsvaziar(destino);
      return;
    }
    int64_t menos = 0;
    if (codecExiste(exportada)) {
      int64_t instanteDoMenos = 0;
      if (!codecObter(exportada, menos, instanteDoMenos)) {
        codecEsvaziar(destino);
        return;
      }
      instante = codecMaisRecente(instante, instanteDoMenos);
    }
    codecDefinir(destino, mais + menos, instante);
    return;
  }

  int64_t v = 0, instanteDoV = 0, i = 0, instanteDoI = 0;
  if (!codecObter(tensao, v, instanteDoV) || !codecObter(corrente, i, instanteDoI)) {
    codecEsvaziar(destino);
    return;
  }
  codecDefinir(destino, (v * i + 99LL) / 100LL, codecMaisRecente(instanteDoV, instanteDoI));
}

//  Soma de três, com o instante mais recente; sem valor se algum faltar.
static void codecDefinirSoma(uint16_t a, uint16_t b, uint16_t c, uint16_t destino) {
  int64_t va = 0, ia = 0, vb = 0, ib = 0, vc = 0, ic = 0;
  if (!codecObter(a, va, ia) || !codecObter(b, vb, ib) || !codecObter(c, vc, ic)) {
    codecEsvaziar(destino);
    return;
  }
  codecDefinir(destino, va + vb + vc, codecMaisRecente(ia, codecMaisRecente(ib, ic)));
}

static void codecDerivarMonofasico() {
  codecDerivarPotenciaAtiva(REGISTO_POTENCIA_ATIVA_IMPORTADA, REGISTO_POTENCIA_ATIVA_EXPORTADA,
                            CODEC_POTENCIA_ATIVA);
  codecDerivarAparente(REGISTO_APARENTE_IMPORTADA, REGISTO_APARENTE_EXPORTADA, REGISTO_TENSAO_L1,
                       REGISTO_CORRENTE_L1, CODEC_APARENTE);
}

static void codecDerivarTrifasico() {
  // --- por fase ------------------------------------------------------------
  codecDerivarPotenciaAtiva(REGISTO_POTENCIA_ATIVA_IMPORTADA_L1, REGISTO_POTENCIA_ATIVA_EXPORTADA_L1,
                            CODEC_POTENCIA_ATIVA_L1);
  codecDerivarPotenciaAtiva(REGISTO_POTENCIA_ATIVA_IMPORTADA_L2, REGISTO_POTENCIA_ATIVA_EXPORTADA_L2,
                            CODEC_POTENCIA_ATIVA_L2);
  codecDerivarPotenciaAtiva(REGISTO_POTENCIA_ATIVA_IMPORTADA_L3, REGISTO_POTENCIA_ATIVA_EXPORTADA_L3,
                            CODEC_POTENCIA_ATIVA_L3);

  codecDerivarAparente(REGISTO_APARENTE_IMPORTADA_L1, REGISTO_APARENTE_EXPORTADA_L1,
                       REGISTO_TENSAO_L1, REGISTO_CORRENTE_L1, CODEC_APARENTE_L1);
  codecDerivarAparente(REGISTO_APARENTE_IMPORTADA_L2, REGISTO_APARENTE_EXPORTADA_L2,
                       REGISTO_TENSAO_L2, REGISTO_CORRENTE_L2, CODEC_APARENTE_L2);
  codecDerivarAparente(REGISTO_APARENTE_IMPORTADA_L3, REGISTO_APARENTE_EXPORTADA_L3,
                       REGISTO_TENSAO_L3, REGISTO_CORRENTE_L3, CODEC_APARENTE_L3);

  // --- totais: lidos dos agregados -----------------------------------------
  codecDerivarPotenciaAtiva(REGISTO_POTENCIA_ATIVA_IMPORTADA, REGISTO_POTENCIA_ATIVA_EXPORTADA,
                            CODEC_POTENCIA_ATIVA);

  //  Na V0 não há S agregado: soma das fases, cada uma já arredondada, para o
  //  total bater com o que se mostra por fase.
  if (codecExiste(REGISTO_APARENTE_IMPORTADA)) {
    codecDerivarAparente(REGISTO_APARENTE_IMPORTADA, REGISTO_APARENTE_EXPORTADA, 0, 0,
                         CODEC_APARENTE);
  } else {
    codecDefinirSoma(CODEC_APARENTE_L1, CODEC_APARENTE_L2, CODEC_APARENTE_L3, CODEC_APARENTE);
  }
}

static void codecCalcularDerivadas() {
  if (!codecMundoPreparado || codecIndiceDaLista == CODEC_SEM_LISTA) return;
  if (codecTrifasico) codecDerivarTrifasico();
  else                codecDerivarMonofasico();
}

// ---------------------------------------------------------------------------
//  Publicar
// ---------------------------------------------------------------------------

static void codecPublicar(int64_t cadencia) {
  EstadoCodecMundo& d = codecTrabalho;

  d.situacaoDaLista.definir(codecSituacao);

  if (codecCodigoDaUltimaFalha != 0) d.codigoDaUltimaFalha.definir(codecCodigoDaUltimaFalha);
  else                               d.codigoDaUltimaFalha.semValor();

  const bool aEsperar = (codecSituacao == LISTA_FALHOU || codecSituacao == LISTA_BASE_CHEIA) &&
                        codecPasso == PASSO_LIVRE && codecPedidoDeReconciliacao;
  if (aEsperar) d.proximaTentativaDaListaEmMs.definir(codecProximaTentativaEmMs);
  else          d.proximaTentativaDaListaEmMs.semValor();

  if (codecCanalConhecido) d.canalDosDados.definir(codecCanal);
  else                     d.canalDosDados.semValor();

  d.pedidosDeDadosRespondidos.definir(codecDadosRespondidos);
  d.pedidosDeDadosFalhados.definir(codecDadosFalhados);

  if (codecTemCodigoDosDados) d.ultimoCodigoDosDados.definir(codecUltimoCodigoDosDados);
  else                        d.ultimoCodigoDosDados.semValor();

  if (codecSilencioConhecido) d.contadorEmSilencio.definir(codecContadorEmSilencio);
  else                        d.contadorEmSilencio.semValor();

  d.pilhaMinimaLivre.definir(pilhaMinimaLivreDestaTarefa());
  d.pilhaTotal.definir(PILHA_DO_CODEC_MUNDO);
  d.cadenciaMs.definir(cadencia);
  d.estadoAtualizadoEmMs.definir(agoraEmMs());

  estadoDaTarefa.publicar(d);
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

//  O mundo vê-se uma vez: com o retrato apurado, prepara-se e pede-se a
//  reconciliação. Se o apurado cair depois disso, para-se tudo.
static void codecAcompanharMundo() {
  CodecMundo mundo = {};
  sondagemMundoConsultar(codecCopiarMundo, &mundo);

  if (!codecMundoPreparado) {
    if (!mundo.apurado) {
      codecSituacao = LISTA_A_ESPERA_DO_MUNDO;
      return;
    }
    codecPrepararMundo(mundo);
    codecMundoPreparado = true;
    if (codecIndiceDaLista == CODEC_SEM_LISTA) {
      codecSituacao = LISTA_MUNDO_SEM_LISTA;
      return;
    }
    codecPedidoDeReconciliacao = true;
    codecProximaTentativaEmMs  = 0;
    return;
  }

  if (!mundo.apurado && !codecParado) {
    //  O contador é outro e o reinício está pedido: larga-se o que estiver em
    //  voo e não se pergunta mais nada. Os valores expiram sozinhos.
    codecAbandonarPedido();
    codecAbandonarPedidoDeDados();
    codecParado   = true;
    codecSituacao = LISTA_A_ESPERA_DO_MUNDO;
  }
}

static void codecTarefa(void* /*parametro*/) {
  for (;;) {
    //  1. o mundo: uma vez, no início; e a paragem, se o mundo mudar.
    codecAcompanharMundo();

    //  2. a lista da Base, e o /api/data: pede ou colhe e descodifica.
    if (codecMundoPreparado && !codecParado && codecIndiceDaLista != CODEC_SEM_LISTA) {
      codecReconciliar();
      codecTratarDados();
    }

    //  3. expirar o que apodreceu — mesmo quando o 2 falha.
    codecExpirar();

    //  4. as derivadas, DEPOIS da expiração, para ficarem sem valor logo que
    //     um pai morra.
    codecCalcularDerivadas();

    //  5. publicar de UMA VEZ, sempre.
    const bool    comPedido = (codecPasso != PASSO_LIVRE) || (codecBilheteDosDados != BILHETE_RECUSADO);
    const int64_t cadencia  = comPedido ? CODEC_CADENCIA_COM_PEDIDO_MS : CODEC_CADENCIA_PARADA_MS;
    codecPublicar(cadencia);

    vTaskDelay(pdMS_TO_TICKS(cadencia));
  }
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  São puros: só o valor, sem estados nem trancas, porque correm na tarefa de
//  quem pede a lista. A tabela da base e o registo não mudam depois do
//  setup(), e leem-se sem tranca.

//  O início comum dos das tramas: o nome da trama.
static void codecEscreverTrama(int32_t numero, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "MX_%02ld", (long)numero);
}

//  Só trama × 1000. No silêncio, o zero é todas as tramas.
static void codecTraduzirTrama(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 0) {
    snprintf(destino, tamanho, "todas as tramas");
    return;
  }
  codecEscreverTrama(valor / 1000, destino, tamanho);
}

//  Só trama × 1000. Na volta, o zero é o fim do silêncio de todas as tramas.
static void codecTraduzirVoltou(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 0) {
    snprintf(destino, tamanho, "o contador voltou a responder");
    return;
  }
  codecEscreverTrama(valor / 1000, destino, tamanho);
}

static void codecTraduzirComprimento(int32_t valor, char* destino, size_t tamanho) {
  char trama[16];
  codecEscreverTrama(valor / 1000, trama, sizeof(trama));
  snprintf(destino, tamanho, "%s, %ld B", trama, (long)(valor % 1000));
}

static void codecTraduzirMalFormada(int32_t valor, char* destino, size_t tamanho) {
  char trama[16];
  codecEscreverTrama(valor / 1000, trama, sizeof(trama));
  snprintf(destino, tamanho, "%s, %s", trama, modbusNomeDoResultado(valor % 1000));
}

static void codecTraduzirExcecao(int32_t valor, char* destino, size_t tamanho) {
  char trama[16];
  codecEscreverTrama(valor / 1000, trama, sizeof(trama));
  snprintf(destino, tamanho, "%s, %02ld %s", trama, (long)(valor % 1000),
           modbusNomeDaExcecao(valor % 1000));
}

static void codecTraduzirAcertada(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 0) snprintf(destino, tamanho, "conferida, sem alterações");
  else            snprintf(destino, tamanho, "%ld entradas mudadas", (long)valor);
}

//  Um código de falha, por gama (codec_mundo.h). Os do transporte têm o
//  rótulo na lista CodigoDoPedido da base, lida pela tabela dela.
static void codecTraduzirFalha(int32_t valor, char* destino, size_t tamanho) {
  const char* nome = nullptr;
  switch (valor) {
    case 400:                    nome = "pedido inválido"; break;
    case 500:                    nome = "erro de armazenamento na Base"; break;
    case LISTA_NAO_CONFERE:      nome = "a lista não confere"; break;
    case LISTA_NAO_COUBE:        nome = "o corpo não coube"; break;
    case LISTA_SEM_RESPOSTA:     nome = "a base não devolveu a tempo"; break;
    case LISTA_FORMA_INESPERADA: nome = "o JSON sem o que o contrato garante"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::EmptyInput:      nome = "JSON vazio"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::IncompleteInput: nome = "JSON incompleto"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::InvalidInput:    nome = "JSON inválido"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::NoMemory:        nome = "JSON sem memória"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::TooDeep:         nome = "JSON demasiado fundo"; break;
    default: {
      const RegistoDeTarefa* base  = registoPorNome("base");
      const LinhaDado*       linha = (base != nullptr) ? registoLinhaPorNome(*base, "ultimoCodigo")
                                                       : nullptr;
      const Opcao* opcao = (linha != nullptr) ? opcaoDoValor(linha->opcoes, valor) : nullptr;
      if (opcao != nullptr) nome = opcao->rotulo;
      break;
    }
  }
  if (nome != nullptr) snprintf(destino, tamanho, "%s", nome);
  else if (valor > 0)  snprintf(destino, tamanho, "HTTP %ld", (long)valor);
}

//  Os mesmos códigos da lista; o 200 é o fim da recusa.
static void codecTraduzirDadosRecusados(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 200) {
    snprintf(destino, tamanho, "voltaram a ser aceites");
    return;
  }
  codecTraduzirFalha(valor, destino, tamanho);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void codecMundoIniciar() {
  estadoDaTarefa.iniciar();
  REGISTO_DA_TAREFA.aplicarIniciais(&codecTrabalho);
  for (uint16_t i = 0; i < NUMERO_DE_DADOS; i++) codecTramaDaLinha[i] = CODEC_SEM_TRAMA;

  if (!registoRegistar(REGISTO_DA_TAREFA)) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_REGISTADA, (int32_t)BLOCO_DO_CODEC_MUNDO);
  }

  LOGS_REGISTAR_TRADUTOR(LOG_CONTADOR_EM_SILENCIO,     codecTraduzirTrama);
  LOGS_REGISTAR_TRADUTOR(LOG_TRAMA_CRC_ERRADO,         codecTraduzirTrama);
  LOGS_REGISTAR_TRADUTOR(LOG_TRAMA_COMPRIMENTO_ERRADO, codecTraduzirComprimento);
  LOGS_REGISTAR_TRADUTOR(LOG_VALOR_EXPIROU,            codecTraduzirTrama);
  LOGS_REGISTAR_TRADUTOR(LOG_VALOR_VOLTOU,             codecTraduzirVoltou);
  LOGS_REGISTAR_TRADUTOR(LOG_TRAMA_MAL_FORMADA,        codecTraduzirMalFormada);
  LOGS_REGISTAR_TRADUTOR(LOG_TRAMA_EXCECAO_MODBUS,     codecTraduzirExcecao);
  LOGS_REGISTAR_TRADUTOR(LOG_LISTA_DA_BASE_ACERTADA,   codecTraduzirAcertada);
  LOGS_REGISTAR_TRADUTOR(LOG_LISTA_DA_BASE_RECUSADA,   codecTraduzirFalha);
  LOGS_REGISTAR_TRADUTOR(LOG_DADOS_DA_BASE_RECUSADOS,  codecTraduzirDadosRecusados);

  if (xTaskCreatePinnedToCore(codecTarefa, "codec_mundo", PILHA_DO_CODEC_MUNDO, nullptr,
                              PRIORIDADE_DO_CODEC_MUNDO, &codecHandle,
                              NUCLEO_DO_CODEC_MUNDO) != pdPASS) {
    registarLog(LOG_FALHA, LOG_TAREFA_NAO_CRIADA, (int32_t)BLOCO_DO_CODEC_MUNDO);
  }
}
