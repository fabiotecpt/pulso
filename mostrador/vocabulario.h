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
#define VERSAO_DO_FIRMWARE        "0.0.2"
#define DATA_DA_COMPILACAO        __DATE__ " " __TIME__

//  Em produção, os comandos de consola marcados "só em desenvolvimento" deixam
//  de existir. Esquecer de os marcar falha para o lado seguro: por omissão um
//  comando não é só de desenvolvimento, mas a escrita de cada dado continua a
//  depender do canal SERIE estar na propriedade de escrita dele.
static const bool FIRMWARE_EM_DESENVOLVIMENTO = true;

// ============================================================================
//  A memória
// ============================================================================
//  Um malloc até este tamanho vai primeiro à RAM interna, e acima dele à PSRAM.
//  O core traz 4096 B, mas assim a RAM interna esgota-se com a rede sob carga
//  (documentação geral, 65). Quem precisa mesmo da interna, como a memória para
//  DMA, pede-a pelas capacidades, com o heap_caps_malloc.
static const size_t LIMIAR_DA_PSRAM = 512;

// ============================================================================
//  As tarefas: pilha, prioridade e núcleo
// ============================================================================
//  A pilha conta-se em bytes. Prioridade: 5 é a mais alta. Núcleo: 0 tem o
//  rádio e as portas; 1 tem o trabalho sobre os dados.
//
//  A consola paga por outras: as leituras de todas as tarefas que ela mostra
//  correm na pilha dela.

//  A logs grava os ficheiros dela na sua própria pilha, pelas funções de
//  ficheiro do armazenamento, que correm na tarefa de quem chama.
static const uint32_t PILHA_DOS_LOGS             = 6144;
static const uint8_t  PRIORIDADE_DOS_LOGS        = 3;
static const uint8_t  NUCLEO_DOS_LOGS            = 0;

static const uint32_t PILHA_DA_CONFIGURACAO      = 6144;
static const uint8_t  PRIORIDADE_DA_CONFIGURACAO = 4;
static const uint8_t  NUCLEO_DA_CONFIGURACAO     = 0;

static const uint32_t PILHA_DA_REDE              = 6144;   // mDNS e sockets
static const uint8_t  PRIORIDADE_DA_REDE         = 3;
static const uint8_t  NUCLEO_DA_REDE             = 0;

//  Com os comandos maiores (todos os estados, 300 logs, o anel de um dia) gasta
//  3,3 KB; 6 KB deixam perto de 3 KB de folga.
static const uint32_t PILHA_DA_CONSOLA           = 6144;
static const uint8_t  PRIORIDADE_DA_CONSOLA      = 1;
static const uint8_t  NUCLEO_DA_CONSOLA          = 0;

//  A base bloqueia no cliente HTTP, e é para isso que existe: contido nela,
//  mais ninguém sente.
static const uint32_t PILHA_DA_BASE              = 6144;
static const uint8_t  PRIORIDADE_DA_BASE         = 3;
static const uint8_t  NUCLEO_DA_BASE             = 0;

//  O LittleFS pede dentro de cada operação mais do que os 3 KB do costume, e
//  a escrita de um registo tem o cabeçalho e os nomes na pilha.
static const uint32_t PILHA_DO_ARMAZENAMENTO       = 6144;
static const uint8_t  PRIORIDADE_DO_ARMAZENAMENTO  = 2;
static const uint8_t  NUCLEO_DO_ARMAZENAMENTO      = 1;

//  A fila de gravação: uma hora de registos de 5 min com folga. Cada lugar
//  são 40 B, na PSRAM. É também o valor inicial do dado lugaresDaFila.
static const uint16_t LUGARES_DA_FILA_DO_ARMAZENAMENTO = 128;

static const uint32_t PILHA_DA_SONDAGEM_MUNDO      = 6144;   // uma TramaModbus e o JSON da Base
static const uint8_t  PRIORIDADE_DA_SONDAGEM_MUNDO = 2;
static const uint8_t  NUCLEO_DA_SONDAGEM_MUNDO     = 1;

//  Uma TramaModbus na pilha; o JSON do /api/data e da lista vai para a PSRAM.
static const uint32_t PILHA_DO_CODEC_MUNDO         = 8192;
static const uint8_t  PRIORIDADE_DO_CODEC_MUNDO    = 3;
static const uint8_t  NUCLEO_DO_CODEC_MUNDO        = 1;

//  Só contas de calendário e uma leitura parcial por segundo.
static const uint32_t PILHA_DO_RELOGIO             = 4096;
static const uint8_t  PRIORIDADE_DO_RELOGIO        = 2;
static const uint8_t  NUCLEO_DO_RELOGIO            = 1;

//  Só a amostra da memória e uma fila de pedidos.
static const uint32_t PILHA_DO_SISTEMA             = 3072;
static const uint8_t  PRIORIDADE_DO_SISTEMA        = 2;
static const uint8_t  NUCLEO_DO_SISTEMA            = 1;

//  A validação e a extração analisam o JSON da tabela; os documentos vão para
//  o monte, e a tabela da flash para a PSRAM.
static const uint32_t PILHA_DA_ERSE                = 5120;
static const uint8_t  PRIORIDADE_DA_ERSE           = 1;
static const uint8_t  NUCLEO_DA_ERSE               = 1;

//  A reconstrução lê os registos aos blocos, para um buffer estático; na pilha
//  ficam as classificações da erse e as contas de uma lacuna.
static const uint32_t PILHA_DA_AGREGACAO_ENERGIA      = 8192;
static const uint8_t  PRIORIDADE_DA_AGREGACAO_ENERGIA = 2;
static const uint8_t  NUCLEO_DA_AGREGACAO_ENERGIA     = 1;

//  A reconstrução lê os registos aos blocos, para um buffer estático, e os
//  logs da sessão anterior pela logsPercorrer, que corre na pilha de quem
//  pede. Os resumos dos dias vivem na PSRAM.
static const uint32_t PILHA_DA_AGREGACAO_ELETRICA      = 8192;
static const uint8_t  PRIORIDADE_DA_AGREGACAO_ELETRICA = 2;
static const uint8_t  NUCLEO_DA_AGREGACAO_ELETRICA     = 1;

//  A ligacao_local são duas tarefas. A que vigia só arranca o servidor e o
//  anuncia, uma vez por segundo. O servidor (a tarefa "httpd" do ESP-IDF) é
//  onde as rotas correm: as funções de resposta de todas as tarefas pagam
//  nesta pilha, e os buffers grandes vão para a PSRAM. Prioridade baixa, como
//  a consola: um descarregamento longo não atrasa a rede nem a base.
static const uint32_t PILHA_DA_LIGACAO_LOCAL           = 4096;
static const uint8_t  PRIORIDADE_DA_LIGACAO_LOCAL      = 1;
static const uint8_t  NUCLEO_DA_LIGACAO_LOCAL          = 0;

static const uint32_t PILHA_DO_SERVIDOR_LOCAL          = 8192;
static const uint8_t  PRIORIDADE_DO_SERVIDOR_LOCAL     = 1;
static const uint8_t  NUCLEO_DO_SERVIDOR_LOCAL         = 0;

//  A ota: o HTTPS ao manifesto e à imagem corre na pilha dela (o handshake do
//  mbedTLS), e escreve na flash, por isso a pilha é interna. Prioridade
//  baixa: uma descarga de minutos não atrasa ninguém.
static const uint32_t PILHA_DA_OTA                     = 12288;
static const uint8_t  PRIORIDADE_DA_OTA                = 1;
static const uint8_t  NUCLEO_DA_OTA                    = 0;

//  A ligacao_remota: o túnel e as rotas que descem por ele correm na pilha
//  dela, com o handshake do mbedTLS (os buffers do TLS e da resposta vão para
//  a PSRAM). Prioridade baixa, como o servidor local. Com o wss:// do Pulso
//  gasta perto de 4,9 KB; 8 KB deixam 3 KB de folga.
static const uint32_t PILHA_DA_LIGACAO_REMOTA          = 8192;
static const uint8_t  PRIORIDADE_DA_LIGACAO_REMOTA     = 1;
static const uint8_t  NUCLEO_DA_LIGACAO_REMOTA         = 0;

//  O ecra: o sprite vive na PSRAM, e a pilha só desenha. A prioridade mais
//  baixa, no núcleo 1: o trabalho sobre os dados passa à frente, e as
//  partículas aos soluços dizem que o núcleo está ocupado.
static const uint32_t PILHA_DO_ECRA                    = 6144;
static const uint8_t  PRIORIDADE_DO_ECRA               = 1;
static const uint8_t  NUCLEO_DO_ECRA                   = 1;

//  O ambiente: o I2C do sensor e as contas de vírgula flutuante da correção.
//  A reconstrução lê os registos para um bloco na PSRAM, e os resumos dos
//  dias também vivem lá. Prioridade das agregações: as leituras são de 15 em
//  15 s, e cada transação do I2C tem prazo.
static const uint32_t PILHA_DO_AMBIENTE                = 4096;
static const uint8_t  PRIORIDADE_DO_AMBIENTE           = 2;
static const uint8_t  NUCLEO_DO_AMBIENTE               = 1;

//  O dinheiro: as contas são de inteiros e pequenas; a leitura dos ficheiros
//  dos tarifários usa o ArduinoJson, que reserva no heap (a PSRAM), e não na
//  pilha. No núcleo 0, longe do ecrã, para as contas não lhe tirarem tempo.
static const uint32_t PILHA_DO_DINHEIRO                = 4608;   // medidos 2820 B usados, com os dois ficheiros lidos
static const uint8_t  PRIORIDADE_DO_DINHEIRO           = 1;
static const uint8_t  NUCLEO_DO_DINHEIRO               = 0;

// ============================================================================
//  O ecrã
// ============================================================================
//  Redondo, por SPI de 4 fios (SCL, SDA, DC, CS), sem toque. O GC9A01 de
//  240×240 não tem MISO e responde pelo próprio SDA; o GC9B72 de 360×360 traz
//  o SDO à parte, e lê-se por ele. Mudar de ecrã é mudar o MODELO_DO_ECRA: o
//  desenho escala pelo raio.
enum ModeloDoEcra : uint8_t {
  ECRA_GC9A01_240 = 0,
  ECRA_GC9B72_360 = 1
};
static const ModeloDoEcra MODELO_DO_ECRA = ECRA_GC9B72_360;
static const uint16_t     LARGURA_DO_ECRA = (MODELO_DO_ECRA == ECRA_GC9B72_360) ? 360 : 240;

//  A do power_gauge, que funciona com o GC9A01. A do GC9B72 confirma-se
//  quando ele chegar.
static const uint32_t FREQUENCIA_DO_SPI_DO_ECRA = 80000000;

static const int8_t PINO_DO_ECRA_SCLK = 9;
static const int8_t PINO_DO_ECRA_MOSI = 10;    // o SDA do módulo
static const int8_t PINO_DO_ECRA_RST  = 11;
static const int8_t PINO_DO_ECRA_DC   = 12;
static const int8_t PINO_DO_ECRA_CS   = 13;
static const int8_t PINO_DO_ECRA_LUZ  = 14;    // o BL do módulo, por PWM
//  A rotação da imagem, em quartos de volta (a da LovyanGFX): no GC9B72, meia
//  volta, pela forma como o módulo fica montado.
static const uint8_t ROTACAO_DO_ECRA = (MODELO_DO_ECRA == ECRA_GC9B72_360) ? 2 : 0;

//  O SDO do módulo; sem ele (-1), a leitura volta pelo SDA (spi_3wire).
static const int8_t PINO_DO_ECRA_MISO = (MODELO_DO_ECRA == ECRA_GC9B72_360) ? 15 : -1;
//  O TE do módulo: um impulso por cada quadro que o painel varre, perto de
//  60 por segundo, enquanto está vivo e fora do sono.
static const int8_t PINO_DO_ECRA_TE   = (MODELO_DO_ECRA == ECRA_GC9B72_360) ? 16 : -1;

//  Se o painel deixa ler os registos. O GC9B72 deste vidro não deixa (o
//  fabricante confirmou-o): vigia-se pelo TE, e a configuração reenvia-se de
//  tempos a tempos, em vez de se ler.
static const bool PAINEL_DO_ECRA_LE = (MODELO_DO_ECRA == ECRA_GC9A01_240);

//  O que o painel responde pelo SDA, quando deixa ler: o identificador
//  (comando 0x04), pela ordem dos bytes, e o estado de funcionamento (comando
//  0x0A: booster ligado, fora do sono, modo normal, ecrã ligado).
static const uint32_t IDENTIFICADOR_DO_PAINEL =
    (MODELO_DO_ECRA == ECRA_GC9A01_240) ? 0x009A01u : 0u;
static const uint8_t  ESTADO_DO_PAINEL_A_FUNCIONAR = 0x9C;

//  Os botões do ecrã, entre o pino e a massa, com o pull-up interno: premido
//  lê-se a 0. O do centro está ligado, e ainda não faz nada.
static const int8_t PINO_DO_BOTAO_ESQUERDO = 1;
static const int8_t PINO_DO_BOTAO_DO_CENTRO = 2;
static const int8_t PINO_DO_BOTAO_DIREITO  = 42;

// ============================================================================
//  O sensor do ambiente
// ============================================================================
//  O SHT30 do shield da Wemos (v2.1.0), por I2C, com os pull-ups de 4,7 kΩ
//  no shield. Fora dos pinos que o N16R8 reserva (o arranque, o USB, a flash,
//  a PSRAM octal, a UART da consola) e dos do ecrã. O endereço é o de origem
//  do shield (o ADDR puxado para cima); com a ponte SJ1 fechada, 0x44.
//  O NRST ainda não está ligado (pendente no ambiente, 20): vai para o GPIO 6,
//  e até lá o reinício por hardware não existe.
static const int8_t   PINO_DO_AMBIENTE_SDA  = 4;
static const int8_t   PINO_DO_AMBIENTE_SCL  = 5;
static const int8_t   PINO_DO_AMBIENTE_NRST = -1;     // -1 = por ligar
static const uint8_t  ENDERECO_DO_SENSOR_DO_AMBIENTE = 0x45;
static const uint32_t FREQUENCIA_DO_I2C_DO_AMBIENTE  = 100000;

// ============================================================================
//  Blocos de números dos dados
// ============================================================================
//  O bloco é a identidade da tarefa: cada tarefa tem o seu, mesmo que ainda
//  não tenha dados, e os números dos dados e dos logs dela derivam dele.
//
//  O codec_mundo tem os blocos 0 a 2: as primárias no 0, com o número igual ao
//  registo do contador; as derivadas no 1; os dados da tarefa no 2. Cada outra
//  tarefa tem um bloco, pela ordem em que entrou: depois do 9000 seguem-se os
//  do 10000 para cima. A lista é a das constantes abaixo.
static const uint16_t TAMANHO_DO_BLOCO = 1000;

static const uint16_t BLOCO_DO_CODEC_MUNDO   = 0;
static const uint8_t  BLOCOS_DO_CODEC_MUNDO  = 3;

static const uint16_t BLOCO_DO_RELOGIO       = 3000;

static const uint16_t BLOCO_DA_REDE          = 4000;
static const uint16_t BLOCO_DA_BASE          = 5000;
static const uint16_t BLOCO_DA_CONFIGURACAO  = 6000;
static const uint16_t BLOCO_DO_ARMAZENAMENTO = 7000;
static const uint16_t BLOCO_DO_SISTEMA       = 8000;
static const uint16_t BLOCO_DA_SONDAGEM_MUNDO = 9000;
static const uint16_t BLOCO_DA_ERSE          = 10000;

//  A agregacao_energia tem três blocos: os dados da tarefa nos primeiros 200
//  números, e as grandezas a seguir, pela fórmula de baixo.
static const uint16_t BLOCO_DA_AGREGACAO_ENERGIA  = 11000;
static const uint8_t  BLOCOS_DA_AGREGACAO_ENERGIA = 3;

static const uint16_t BLOCO_DOS_LOGS         = 14000;

//  A agregacao_eletrica: os dados da tarefa nos primeiros 200 números, e os
//  indicadores a seguir, pela fórmula de baixo.
static const uint16_t BLOCO_DA_AGREGACAO_ELETRICA = 15000;

static const uint16_t BLOCO_DA_LIGACAO_LOCAL = 16000;

static const uint16_t BLOCO_DA_OTA           = 17000;

static const uint16_t BLOCO_DA_LIGACAO_REMOTA = 18000;

static const uint16_t BLOCO_DO_ECRA          = 19000;

//  As tarefas novas ficam do 20000 para cima, pela ordem em que entram.
//  O ambiente: os dados da tarefa nos primeiros 200 números, e os indicadores
//  a seguir, pela fórmula de baixo.
static const uint16_t BLOCO_DO_AMBIENTE      = 20000;

//  O dinheiro: os dados da tarefa até ao 21099, o mês até hoje do 21100 e a
//  estimativa do 21200, com os mesmos campos (DIN_PERIODO, no dinheiro_dados.h).
static const uint16_t BLOCO_DO_DINHEIRO      = 21000;

//  O arranque não é uma tarefa nem tem dados. Fica com o último bloco, para os
//  logs dele ficarem no fim e não parecerem do codec_mundo. Nenhuma tarefa usa
//  este bloco.
static const uint16_t BLOCO_DO_ARRANQUE      = 65000;

//  Quantas tarefas o registo das tabelas aceita. Uma a mais é recusada no
//  arranque e dita na consola.
static const uint8_t NUMERO_MAXIMO_DE_TAREFAS_REGISTADAS = 24;

//  Os dados que outro código pede pelo número. A linha da dona usa a constante.
static const uint16_t NUMERO_DA_REGIAO        = BLOCO_DO_RELOGIO + 6;          // a erse, para o rótulo nos logs
static const uint16_t NUMERO_DO_CICLO_HORARIO = BLOCO_DA_SONDAGEM_MUNDO + 6;   // a erse, para o rótulo nos logs
static const uint16_t NUMERO_DA_RAZAO_DO_RESET = BLOCO_DO_SISTEMA + 3;         // o arranque, para o rótulo nos logs

//  AS GRANDEZAS DA AGREGACAO_ENERGIA numeram-se por uma fórmula, com folga em
//  cada dimensão que pode crescer:
//
//    número = início do âmbito + série × 100 + conta × 20 + casa
//
//    âmbito   400 números cada, a partir de BLOCO + 200: hoje, mês da fatura,
//             média diária, estimativa; há lugar para mais três
//    série    o total e as três fases; não cresce
//    conta    consumo, excedente, cancelado; há lugar para uma quarta (60 a 79)
//    casa     0 o simples; no ciclo diário, o número do período; no semanal,
//             10 + o número do período. Os períodos são os da PeriodoHorario:
//             1 vazio, 2 ponta, 3 cheia, 4 a 8 os restantes do contador, 9 o
//             fora de vazio
//    de 80 a 99 de cada série ficam os indicadores, INDICADOR_*
enum AmbitoDaEnergia : uint8_t {
  AMBITO_HOJE        = 0,
  AMBITO_FATURA      = 1,   // o mês da fatura em curso
  AMBITO_MEDIA       = 2,   // um dia do dia típico: as últimas 168 h
  AMBITO_ESTIMATIVA  = 3    // a fatura até agora, mais o dia típico pelo tempo que falta
};
static const uint8_t NUMERO_DE_AMBITOS_DA_ENERGIA = 4;

enum SerieDaEnergia : uint8_t {
  SERIE_TOTAL = 0,          // os totalizadores agregados: é o que se fatura
  SERIE_L1    = 1,          // só no trifásico; não somam ao total
  SERIE_L2    = 2,
  SERIE_L3    = 3
};
static const uint8_t NUMERO_DE_SERIES_DA_ENERGIA = 4;

enum ContaDaEnergia : uint8_t {
  CONTA_CONSUMO   = 0,      // o que se importou para lá do que se exportou, no quarto
  CONTA_EXCEDENTE = 1,      // o que se exportou para lá do que se importou, no quarto
  CONTA_CANCELADO = 2       // o que se importou e exportou no mesmo quarto, e se anulou
};
static const uint8_t NUMERO_DE_CONTAS_DA_ENERGIA = 3;

static const uint8_t CASA_DO_SIMPLES         = 0;
static const uint8_t CASAS_DO_CICLO_DIARIO   = 0;    // + o número do período
static const uint8_t CASAS_DO_CICLO_SEMANAL  = 10;   // + o número do período
static const uint8_t CASA_DO_FORA_DE_VAZIO   = 9;    // dentro de cada ciclo
static const uint8_t PERIODOS_POR_CICLO      = 9;    // de 1 a 9

enum IndicadorDaEnergia : uint8_t {
  INDICADOR_TEMPO_CONHECIDO    = 80,  // o tempo do âmbito com energia conhecida, em décimas de %
  INDICADOR_PERIODO_CERTO      = 81,  // a energia com o período certo, em décimas de %
  INDICADOR_TEMPO_CONHECIDO_MS = 82   // o mesmo tempo, em ms
};

static const uint16_t INICIO_DAS_GRANDEZAS_DA_ENERGIA = BLOCO_DA_AGREGACAO_ENERGIA + 200;
static const uint16_t NUMEROS_POR_AMBITO_DA_ENERGIA   = 400;
static const uint16_t NUMEROS_POR_SERIE_DA_ENERGIA    = 100;
static const uint16_t NUMEROS_POR_CONTA_DA_ENERGIA    = 20;

constexpr uint16_t numeroDaEnergia(uint8_t ambito, uint8_t serie, uint8_t conta, uint8_t casa) {
  return (uint16_t)(INICIO_DAS_GRANDEZAS_DA_ENERGIA + ambito * NUMEROS_POR_AMBITO_DA_ENERGIA +
                    serie * NUMEROS_POR_SERIE_DA_ENERGIA + conta * NUMEROS_POR_CONTA_DA_ENERGIA + casa);
}

constexpr uint16_t numeroDoIndicadorDaEnergia(uint8_t ambito, uint8_t serie, uint8_t indicador) {
  return (uint16_t)(INICIO_DAS_GRANDEZAS_DA_ENERGIA + ambito * NUMEROS_POR_AMBITO_DA_ENERGIA +
                    serie * NUMEROS_POR_SERIE_DA_ENERGIA + indicador);
}

//  OS INDICADORES DA AGREGACAO_ELETRICA numeram-se pela mesma ideia:
//
//    número = início do âmbito + série × 40 + indicador
//
//    âmbito     200 números cada, a partir de BLOCO + 200: hoje, desde a
//               meia-noite legal, e os últimos 30 dias, contados ao dia legal
//               com hoje incluído. O terceiro (15600 a 15799) fica reservado
//               para os últimos 365 dias, se um dia voltarem ao produto: hoje
//               são da página, porque ler um ano de ficheiros no arranque
//               demora
//    série      as da energia: o total e as três fases. A tensão não tem
//               total; no monofásico, a tensão é a L1 e a aparente o total,
//               como no codec_mundo
//    indicador  INDICADOR_ELETRICO_*, com folga entre a tensão, a aparente e
//               os tempos conhecidos
enum AmbitoEletrico : uint8_t {
  AMBITO_ELETRICO_HOJE   = 0,
  AMBITO_ULTIMOS_30_DIAS = 1
};
static const uint8_t  NUMERO_DE_AMBITOS_ELETRICOS = 2;
static const uint16_t DIAS_DOS_AMBITOS_ELETRICOS[NUMERO_DE_AMBITOS_ELETRICOS] = {1, 30};

enum IndicadorEletrico : uint8_t {
  INDICADOR_TENSAO_MINIMA                  = 0,    // das leituras, em décimas de V
  INDICADOR_TENSAO_MINIMA_ORIGEM           = 1,
  INDICADOR_TENSAO_MAXIMA                  = 2,
  INDICADOR_TENSAO_MAXIMA_ORIGEM           = 3,
  INDICADOR_TENSAO_MEDIA                   = 4,    // quadrática, das médias de 1 min
  INDICADOR_APARENTE_MAXIMA                = 10,   // das leituras, em VA
  INDICADOR_APARENTE_MAXIMA_ORIGEM         = 11,
  INDICADOR_APARENTE_MEDIA                 = 12,   // aritmética, das médias de 1 min
  INDICADOR_APARENTE_MAXIMA_SENTIDO        = 13,   // consumida ou injetada
  INDICADOR_TEMPO_CONHECIDO_TENSAO_MINIMA  = 20,   // em décimas de %
  INDICADOR_TEMPO_CONHECIDO_TENSAO_MAXIMA  = 21,
  INDICADOR_TEMPO_CONHECIDO_TENSAO_MEDIA   = 22,
  INDICADOR_TEMPO_CONHECIDO_APARENTE_MAXIMA = 23,
  INDICADOR_TEMPO_CONHECIDO_APARENTE_MEDIA = 24
};

static const uint16_t INICIO_DOS_INDICADORES_ELETRICOS = BLOCO_DA_AGREGACAO_ELETRICA + 200;
static const uint16_t NUMEROS_POR_AMBITO_ELETRICO      = 200;
static const uint16_t NUMEROS_POR_SERIE_ELETRICA       = 40;

constexpr uint16_t numeroDoIndicadorEletrico(uint8_t ambito, uint8_t serie, uint8_t indicador) {
  return (uint16_t)(INICIO_DOS_INDICADORES_ELETRICOS + ambito * NUMEROS_POR_AMBITO_ELETRICO +
                    serie * NUMEROS_POR_SERIE_ELETRICA + indicador);
}

//  OS INDICADORES DO AMBIENTE, pela mesma ideia:
//
//    número = início do âmbito + indicador
//
//    âmbito     100 números cada, a partir de BLOCO + 200: hoje e os últimos
//               30 dias, como na agregacao_eletrica (os AmbitoEletrico). O
//               terceiro (20400 a 20499) fica reservado para os 365 dias
//    indicador  INDICADOR_AMBIENTE_*: a temperatura, a humidade, e o tempo
//               conhecido, que é um só, porque as duas saem da mesma leitura
enum IndicadorDoAmbiente : uint8_t {
  INDICADOR_TEMPERATURA_MINIMA         = 0,    // das leituras, em décimas de °C
  INDICADOR_TEMPERATURA_MINIMA_ORIGEM  = 1,
  INDICADOR_TEMPERATURA_MAXIMA         = 2,
  INDICADOR_TEMPERATURA_MAXIMA_ORIGEM  = 3,
  INDICADOR_TEMPERATURA_MEDIA          = 4,    // das médias de 15 min
  INDICADOR_HUMIDADE_MINIMA            = 10,   // das leituras, em %
  INDICADOR_HUMIDADE_MINIMA_ORIGEM     = 11,
  INDICADOR_HUMIDADE_MAXIMA            = 12,
  INDICADOR_HUMIDADE_MAXIMA_ORIGEM     = 13,
  INDICADOR_HUMIDADE_MEDIA             = 14,   // das médias de 15 min
  INDICADOR_TEMPO_CONHECIDO_DO_AMBIENTE = 20   // em décimas de %
};

static const uint16_t INICIO_DOS_INDICADORES_DO_AMBIENTE = BLOCO_DO_AMBIENTE + 200;
static const uint16_t NUMEROS_POR_AMBITO_DO_AMBIENTE     = 100;
static const uint8_t  NUMEROS_POR_INDICADOR_DO_AMBIENTE  = 21;   // do 0 ao 20

constexpr uint16_t numeroDoIndicadorDoAmbiente(uint8_t ambito, uint8_t indicador) {
  return (uint16_t)(INICIO_DOS_INDICADORES_DO_AMBIENTE + ambito * NUMEROS_POR_AMBITO_DO_AMBIENTE + indicador);
}

// ============================================================================
//  A Base (contrato Base<->Mostrador)
// ============================================================================
//  A rede só usa esta rota para confirmar que um endereço é a Base: olha para
//  o código e para o tipo de conteúdo, e nunca lê o corpo.
#define ROTA_DA_BASE_DADOS        "/api/data"

//  A lista de tramas que a Base lê em ciclo. É partilhada com terceiros: o
//  codec_mundo só mexe nas entradas dele.
#define ROTA_DA_BASE_PARAMETROS   "/api/parameters"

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
//  codec_mundo (bloco 0). Só os que o código já usa.
enum : uint16_t {
  REGISTO_RELOGIO                     = 0x0001,   // data e hora legais, 12 bytes
  REGISTO_STATUS_CONTROL              = 0x0009,   // bits 5:4 = versão HAN
  REGISTO_CALENDARIO_ATIVO            = 0x000A,   // "CD3T  ", "CS3T  "
  REGISTO_PERIODO_DO_CONTADOR         = 0x000B,   // o período tarifário em curso
  REGISTO_POTENCIA_CONTRATADA         = 0x0012,   // VA

  REGISTO_ENERGIA_ATIVA_IMPORTADA     = 0x0016,   // A+ agregado, Wh
  REGISTO_ENERGIA_ATIVA_EXPORTADA     = 0x0017,   // A- agregado; só com exportação
  REGISTO_ENERGIA_ATIVA_IMPORTADA_L1  = 0x001C,   // só trifásico
  REGISTO_ENERGIA_ATIVA_IMPORTADA_L2  = 0x001D,
  REGISTO_ENERGIA_ATIVA_IMPORTADA_L3  = 0x001E,
  REGISTO_ENERGIA_ATIVA_EXPORTADA_L1  = 0x001F,   // só trifásico, com exportação
  REGISTO_ENERGIA_ATIVA_EXPORTADA_L2  = 0x0020,
  REGISTO_ENERGIA_ATIVA_EXPORTADA_L3  = 0x0021,

  REGISTO_TENSAO_L1                   = 0x006C,   // décimas de V
  REGISTO_CORRENTE_L1                 = 0x006D,   // décimas de A
  REGISTO_TENSAO_L2                   = 0x006E,   // só trifásico
  REGISTO_CORRENTE_L2                 = 0x006F,
  REGISTO_TENSAO_L3                   = 0x0070,
  REGISTO_CORRENTE_L3                 = 0x0071,
  REGISTO_CORRENTE_SOMA               = 0x0072,

  REGISTO_POTENCIA_ATIVA_IMPORTADA_L1 = 0x0073,   // W; só trifásico
  REGISTO_POTENCIA_ATIVA_EXPORTADA_L1 = 0x0074,   // só trifásico, com exportação
  REGISTO_POTENCIA_ATIVA_IMPORTADA_L2 = 0x0075,
  REGISTO_POTENCIA_ATIVA_EXPORTADA_L2 = 0x0076,
  REGISTO_POTENCIA_ATIVA_IMPORTADA_L3 = 0x0077,
  REGISTO_POTENCIA_ATIVA_EXPORTADA_L3 = 0x0078,
  REGISTO_POTENCIA_ATIVA_IMPORTADA    = 0x0079,   // P+ agregado, W
  REGISTO_POTENCIA_ATIVA_EXPORTADA    = 0x007A,   // P- agregado; só com exportação

  REGISTO_FATOR_DE_POTENCIA           = 0x007B,   // milésimos; agregado
  REGISTO_FATOR_DE_POTENCIA_L1        = 0x007C,   // só trifásico
  REGISTO_FATOR_DE_POTENCIA_L2        = 0x007D,
  REGISTO_FATOR_DE_POTENCIA_L3        = 0x007E,
  REGISTO_FREQUENCIA                  = 0x007F,   // décimas de Hz

  REGISTO_APARENTE_IMPORTADA_L1       = 0x00AB,   // S+ L1, VA; só trifásico, V1
  REGISTO_APARENTE_EXPORTADA_L1       = 0x00AC,   // só trifásico, com exportação
  REGISTO_APARENTE_IMPORTADA_L2       = 0x00AD,
  REGISTO_APARENTE_EXPORTADA_L2       = 0x00AE,
  REGISTO_APARENTE_IMPORTADA_L3       = 0x00AF,
  REGISTO_APARENTE_EXPORTADA_L3       = 0x00B0,
  REGISTO_APARENTE_IMPORTADA          = 0x00B1,   // S+ agregado; só V1
  REGISTO_APARENTE_EXPORTADA          = 0x00B2    // S- agregado; só V1, com exportação
};

// ============================================================================
//  Ficheiros
// ============================================================================
//  Os valores de fábrica são código (o valor inicial de cada dado). Não há
//  ficheiro de fábrica: repor é apagar o que o utilizador gravou.
#define FICHEIRO_DE_CONFIGURACAO  "/configuracao.json"

//  Uma tabela da ERSE mais recente do que a do código. O nome é fixo: a versão
//  vem dentro, no "v", e uma tabela nova substitui a anterior.
#define FICHEIRO_DA_TABELA_ERSE   "/tabela_erse.json"

//  A ota: a versão a instalar, a que falhou e quantas vezes, e de onde veio a
//  que corre. Tamanho fixo: só a última versão interessa.
#define FICHEIRO_DA_OTA           "/ota.json"
//  Os tarifários do dinheiro: os do cliente, que ele escreve, e os do servidor.
#define FICHEIRO_DOS_TARIFARIOS_LOCAIS  "/tarifarios_local.json"
#define FICHEIRO_DOS_TARIFARIOS_REMOTOS "/tarifarios_remoto.json"
//  A potência ativa mínima da agregacao_eletrica: a da última janela fechada
//  e a da em curso, para atravessarem um reinício.
#define FICHEIRO_DO_FANTASMA      "/fantasma.json"

//  A gravação atómica escreve primeiro aqui, e troca no fim.
#define SUFIXO_DO_TEMPORARIO      ".tmp"

//  Os ficheiros de registos: um por família e por mês do UTC, "/" + prefixo +
//  "-AAAA-MM.bin". O ficheiro explica-se sem o nome: o cabeçalho de 20 B leva
//  assinatura, versão, família, t0, intervalo e tamanho do registo. Um
//  ficheiro cujo cabeçalho não bate fica de lado com ".quarentena" no nome.
//
//  Quem lê registos não precisa de saber nada disto: pede-os ao armazenamento
//  pela família e pelo UTC.
#define PREFIXO_ENERGIA           "energia"
#define PREFIXO_TRI_ENERGIA       "tri-energia"
#define PREFIXO_MONO_ELETRICO     "mono-eletrico"
#define PREFIXO_TRI_ELETRICO      "tri-eletrico"
#define PREFIXO_MONO_EXTREMOS     "mono-extremos"
#define PREFIXO_TRI_EXTREMOS      "tri-extremos"
#define PREFIXO_AMBIENTE          "ambiente"

//  Os logs não são mensais: são NUMERADOS, "/" + prefixo + "-NNNNNN.bin", e
//  rodam por tamanho, porque sem hora não há mês. O formato é da logs, que é
//  a dona do conteúdo (logs.cpp).
#define PREFIXO_LOGS              "logs"

//  Quantas entradas de log se entregam num pedido, seja qual for o canal. É
//  uma macro para a consola a poder escrever no texto da ajuda.
#define MAXIMO_DE_LOGS_POR_PEDIDO 300

// ============================================================================
//  As rotas do Mostrador
// ============================================================================
//  O contrato do Mostrador para quem está do outro lado (a página, a
//  ligacao_remota, um script): documentação geral, 65. Cada tarefa regista
//  as suas no Iniciar() dela (rotas.h), com as origens que aceita.
#define ROTA_ESTADOS              "/api/estados"        // ligacao_local: os dados, pelo canal de consulta
#define ROTA_CONFIGURACAO         "/api/configuracao"   // ligacao_local: os parâmetros, pelo canal de configuração
#define ROTA_LOGS                 "/api/logs"           // logs
#define ROTA_ERSE                 "/api/erse"           // erse: a tabela da ERSE em JSON
#define ROTA_FICHEIROS            "/api/ficheiros"      // armazenamento: a lista e o espaço
#define ROTA_DESCARREGAR          "/api/descarregar"    // armazenamento: um ficheiro inteiro
#define ROTA_LER                  "/api/ler"            // armazenamento: registos de uma família, em binário
#define ROTA_REINICIAR            "/api/reiniciar"      // sistema
#define ROTA_REPOR                "/api/repor"          // configuracao; só em desenvolvimento
#define ROTA_BASE                 "/api/base"           // base: um pedido à Base, devolvido tal como vem
#define ROTA_CARREGAR             "/api/carregar"       // ota, por agora: um ficheiro para o produto (o firmware)
#define ROTA_OTA_INSTALAR         "/api/ota/instalar"   // ota: instalar a versão descarregada
#define ROTA_REMOTA               "/api/remota"         // ligacao_remota: ativar ou desativar a ligação remota
#define ROTA_ECRA_ADORMECER       "/api/ecra/adormecer" // ecra: simula um painel reiniciado; só em desenvolvimento
#define ROTA_DINHEIRO_MODELO      "/api/dinheiro/modelo"      // dinheiro: os valores de partida de um tarifário novo
#define ROTA_DINHEIRO_TARIFARIOS  "/api/dinheiro/tarifarios"  // dinheiro: gravar os tarifários do cliente
#define ROTA_DINHEIRO_REMOTOS     "/api/dinheiro/remotos"     // dinheiro: os do servidor; só em desenvolvimento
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
static const uint16_t LOGS_DO_CODEC_MUNDO   = BLOCO_DO_CODEC_MUNDO / 10;
static const uint16_t LOGS_DO_RELOGIO       = BLOCO_DO_RELOGIO / 10;
static const uint16_t LOGS_DA_REDE          = BLOCO_DA_REDE / 10;
static const uint16_t LOGS_DA_BASE          = BLOCO_DA_BASE / 10;
static const uint16_t LOGS_DA_CONFIGURACAO  = BLOCO_DA_CONFIGURACAO / 10;
static const uint16_t LOGS_DO_ARMAZENAMENTO = BLOCO_DO_ARMAZENAMENTO / 10;
static const uint16_t LOGS_DO_SISTEMA       = BLOCO_DO_SISTEMA / 10;
static const uint16_t LOGS_DA_SONDAGEM_MUNDO = BLOCO_DA_SONDAGEM_MUNDO / 10;
static const uint16_t LOGS_DA_ERSE          = BLOCO_DA_ERSE / 10;
static const uint16_t LOGS_DA_AGREGACAO_ENERGIA = BLOCO_DA_AGREGACAO_ENERGIA / 10;
static const uint16_t LOGS_DOS_LOGS         = BLOCO_DOS_LOGS / 10;
static const uint16_t LOGS_DA_AGREGACAO_ELETRICA = BLOCO_DA_AGREGACAO_ELETRICA / 10;
static const uint16_t LOGS_DA_LIGACAO_LOCAL = BLOCO_DA_LIGACAO_LOCAL / 10;
static const uint16_t LOGS_DA_OTA           = BLOCO_DA_OTA / 10;
static const uint16_t LOGS_DA_LIGACAO_REMOTA = BLOCO_DA_LIGACAO_REMOTA / 10;
static const uint16_t LOGS_DO_ECRA          = BLOCO_DO_ECRA / 10;
static const uint16_t LOGS_DO_AMBIENTE      = BLOCO_DO_AMBIENTE / 10;
static const uint16_t LOGS_DO_DINHEIRO      = BLOCO_DO_DINHEIRO / 10;
static const uint16_t LOGS_DO_ARRANQUE      = BLOCO_DO_ARRANQUE / 10;

enum : uint16_t {
  // --- o codec_mundo --------------------------------------------------------
  //  Os das tramas saem só nas transições, por trama. Valor = o nn do MX_nn
  //  × 1000 + detalhe. O silêncio de todas as tramas sai numa linha só, com 0,
  //  e o fim dele é o "valor voltou" com 0.
  //
  //  Os da lista e dos dados da Base levam o código da falha: o HTTP da Base,
  //  um CodigoDoPedido da base, ou um dos LISTA_* do codec_mundo.h.
  LOG_CONTADOR_EM_SILENCIO            = LOGS_DO_CODEC_MUNDO + 1,    // valor = trama × 1000, ou 0 = todas
  LOG_TRAMA_CRC_ERRADO                = LOGS_DO_CODEC_MUNDO + 2,    // valor = trama × 1000
  LOG_TRAMA_COMPRIMENTO_ERRADO        = LOGS_DO_CODEC_MUNDO + 3,    // valor = trama × 1000 + bytes recebidos
  LOG_VALOR_EXPIROU                   = LOGS_DO_CODEC_MUNDO + 4,    // valor = trama × 1000
  LOG_VALOR_VOLTOU                    = LOGS_DO_CODEC_MUNDO + 5,    // valor = trama × 1000, ou 0 = fim do silêncio de todas
  LOG_TRAMA_MAL_FORMADA               = LOGS_DO_CODEC_MUNDO + 6,    // valor = trama × 1000 + resultado
  LOG_TRAMA_EXCECAO_MODBUS            = LOGS_DO_CODEC_MUNDO + 7,    // valor = trama × 1000 + código
  LOG_LISTA_DA_BASE_ACERTADA          = LOGS_DO_CODEC_MUNDO + 8,    // valor = entradas removidas + acrescentadas
  LOG_LISTA_DA_BASE_CHEIA             = LOGS_DO_CODEC_MUNDO + 9,
  LOG_LISTA_DA_BASE_RECUSADA          = LOGS_DO_CODEC_MUNDO + 10,   // valor = código da falha
  LOG_DADOS_DA_BASE_RECUSADOS         = LOGS_DO_CODEC_MUNDO + 11,   // valor = código da falha, ou 200 = aceites de novo

  // --- o relogio ------------------------------------------------------------
  //  Saem só nas transições. O "corrigida" é uma correção acima da banda
  //  morta; o "saltou" é acima do salto que reinicia, e vem sempre com o
  //  pedido de reinício. O "hora legal mudou" é EVENTO: o contador mudou de
  //  horário, e isso grava-se logo.
  LOG_HORA_ESTABELECIDA               = LOGS_DO_RELOGIO + 1,   // valor = UTC, lido sem sinal
  LOG_HORA_CORRIGIDA                  = LOGS_DO_RELOGIO + 2,   // valor = diferença em ms, com sinal
  LOG_HORA_SALTOU                     = LOGS_DO_RELOGIO + 3,   // valor = salto em ms, com sinal
  LOG_HORA_CONFIRMADA                 = LOGS_DO_RELOGIO + 4,   // valor = segundos sem confirmação
  LOG_HORA_SEM_CONFIRMACAO            = LOGS_DO_RELOGIO + 5,
  LOG_LEITURA_DO_RELOGIO_RECUSADA     = LOGS_DO_RELOGIO + 6,   // valor = motivo × 100000 + cru
  LOG_VERAO_DIVERGE_DA_REGRA          = LOGS_DO_RELOGIO + 7,   // valor = bit de verão do contador
  LOG_HORA_LEGAL_MUDOU                = LOGS_DO_RELOGIO + 8,   // valor = desvio novo em minutos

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
  LOG_BASE_NAO_ENCONTRADA             = LOGS_DA_REDE + 10,   // valor = onde se procurou: 1 STA, 2 AP; mais 4 com a STA sem credenciais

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
  LOG_CONFIGURACAO_APLICADA           = LOGS_DA_CONFIGURACAO + 7,   // valor = bloco da dona que aplicou sem reiniciar

  // --- o armazenamento ------------------------------------------------------
  //  Um MÊS DE UMA FAMÍLIA escreve-se família × 1000000 + AAAAMM, pelos
  //  números da FamiliaDeRegisto: "1202610" é o tri-energia de outubro de
  //  2026. O mês é o do UTC, como o nome do ficheiro, e o valor é negativo
  //  quando o ficheiro é a quarentena desse mês.
  //
  //  As POSIÇÕES SEM DADOS levam também a família, à mesma escala: família ×
  //  1000000 + posições. A falha da escrita leva família × 100 + etapa
  //  (EtapaDaEscrita), e o registo recusado família × 100 + motivo.
  //
  //  A fila de gravação descarta o registo MAIS ANTIGO quando enche. Diz-se só
  //  nas transições: o primeiro descarte de um episódio, e o fim dele com o
  //  total perdido.
  LOG_FLASH_FORMATADA                 = LOGS_DO_ARMAZENAMENTO + 1,  // valor = motivo × 100000 + décimas de segundo
  LOG_FORMATACAO_FALHOU               = LOGS_DO_ARMAZENAMENTO + 2,  // valor = motivo × 10 + tentativa
  LOG_MONTAGEM_FALHOU                 = LOGS_DO_ARMAZENAMENTO + 3,  // valor = tentativa, mais 10 depois de formatar
  LOG_SEM_FLASH                       = LOGS_DO_ARMAZENAMENTO + 4,  // sem valor: até ao próximo reinício
  LOG_FICHEIRO_CRIADO                 = LOGS_DO_ARMAZENAMENTO + 5,  // valor = mês
  LOG_POSICOES_SEM_DADOS              = LOGS_DO_ARMAZENAMENTO + 6,  // valor = família × 1000000 + posições
  LOG_FICHEIRO_APAGADO_POR_ESPACO     = LOGS_DO_ARMAZENAMENTO + 7,  // valor = mês
  LOG_FICHEIRO_APAGADO_POR_IDADE      = LOGS_DO_ARMAZENAMENTO + 8,  // valor = mês
  LOG_ESCRITA_FALHOU                  = LOGS_DO_ARMAZENAMENTO + 9,  // valor = família × 100 + etapa
  LOG_FICHEIRO_EM_QUARENTENA          = LOGS_DO_ARMAZENAMENTO + 10, // valor = mês
  LOG_REGISTOS_DESCARTADOS            = LOGS_DO_ARMAZENAMENTO + 11, // valor = lugares da fila
  LOG_DESCARTES_TERMINARAM            = LOGS_DO_ARMAZENAMENTO + 12, // valor = registos perdidos no episódio
  LOG_REGISTO_RECUSADO                = LOGS_DO_ARMAZENAMENTO + 13, // valor = família × 100 + motivo
  LOG_TEMPORARIOS_APAGADOS            = LOGS_DO_ARMAZENAMENTO + 14, // valor = quantos

  // --- o sistema ------------------------------------------------------------
  //  O "não anunciado" é o aparelho a reiniciar com corrente e sem ninguém
  //  pedir. Os três últimos registam-se no arranque, sobre o anterior.
  LOG_REINICIO_PEDIDO                 = LOGS_DO_SISTEMA + 1,        // valor = motivo
  LOG_REINICIO_FORCADO                = LOGS_DO_SISTEMA + 2,        // valor = motivo
  LOG_REINICIO_NAO_ANUNCIADO          = LOGS_DO_SISTEMA + 3,        // valor = razão do reset
  LOG_VIDA_DO_ARRANQUE_ANTERIOR       = LOGS_DO_SISTEMA + 4,        // valor = segundos
  LOG_REINICIO_ANTERIOR_PEDIDO        = LOGS_DO_SISTEMA + 5,        // valor = motivo
  LOG_RAM_INTERNA_EM_BAIXO            = LOGS_DO_SISTEMA + 6,        // valor = mínima exata, em bytes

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

  // --- a erse ---------------------------------------------------------------
  //  A comparação com o contador só sai nas transições, e só com leituras bem
  //  dentro do quarto de hora. Valor = período da ERSE × 1000 + período do
  //  contador, pelos números da PeriodoHorario: "3001" é a ERSE a dizer cheia e
  //  o contador vazio.
  //
  //  A validação da tabela corre uma vez por arranque, sobre todas as regiões.
  //  Um ramo é região × 100 + ciclo × 10 + opção, pelos números da Regiao, do
  //  CicloHorario e da OpcaoTarifaria; o bi a divergir leva o ramo sem a opção
  //  × 1000 + o quarto, e o quarto 96 diz que as épocas seguem regras
  //  diferentes.
  //
  //  A versão de uma tabela não cabe num int32_t: os logs da tabela da flash
  //  levam só a data dela, AAAAMMDD.
  LOG_CONTADOR_DIVERGE_DA_ERSE        = LOGS_DA_ERSE + 1,    // valor = ERSE × 1000 + contador
  LOG_CONTADOR_VOLTA_A_BATER          = LOGS_DA_ERSE + 2,    // valor = ERSE × 1000 + contador
  LOG_SITUACAO_DA_ERSE_MUDOU          = LOGS_DA_ERSE + 3,    // valor = situação nova
  LOG_TABELA_ERSE_VALIDADA            = LOGS_DA_ERSE + 4,    // valor = origem
  LOG_TABELA_ERSE_CABECALHO_INVALIDO  = LOGS_DA_ERSE + 5,    // valor = origem
  LOG_TABELA_ERSE_RAMO_EM_FALTA       = LOGS_DA_ERSE + 6,    // valor = ramo com a opção
  LOG_TABELA_ERSE_FOLHA_INVALIDA      = LOGS_DA_ERSE + 7,    // valor = ramo com a opção
  LOG_TABELA_ERSE_BI_DIVERGE_DO_TRI   = LOGS_DA_ERSE + 8,    // valor = ramo sem a opção × 1000 + quarto
  LOG_TABELA_ERSE_DA_FLASH_EM_USO     = LOGS_DA_ERSE + 9,    // valor = AAAAMMDD da versão
  LOG_TABELA_ERSE_DA_FLASH_IGNORADA   = LOGS_DA_ERSE + 10,   // valor = AAAAMMDD da versão
  LOG_TABELA_ERSE_DA_FLASH_RECUSADA   = LOGS_DA_ERSE + 11,   // valor = resultado da validação
  LOG_TABELA_ERSE_SEM_FLASH           = LOGS_DA_ERSE + 12,   // valor = montagem da flash

  // --- a agregacao_energia --------------------------------------------------
  //  Os saltos são só os da série total, que é a que se fatura: os das fases
  //  contam-se e não vão ao registo. O valor é o salto em Wh, com sinal.
  //  A lacuna repartida diz quanto tempo a Base faltou.
  LOG_TOTALIZADOR_DESCONTINUO         = LOGS_DA_AGREGACAO_ENERGIA + 1,   // valor = salto do A+, Wh
  LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO = LOGS_DA_AGREGACAO_ENERGIA + 2, // valor = salto do A−, Wh
  LOG_RECONSTRUCAO_INICIADA           = LOGS_DA_AGREGACAO_ENERGIA + 3,   // valor = dias a ler, ou 0 sem ficheiros
  LOG_RECONSTRUCAO_CONCLUIDA          = LOGS_DA_AGREGACAO_ENERGIA + 4,   // valor = registos lidos
  LOG_RECONSTRUCAO_SEM_DADOS          = LOGS_DA_AGREGACAO_ENERGIA + 5,   // valor = posições antes do primeiro poste
  LOG_RECONSTRUCAO_COM_LACUNAS        = LOGS_DA_AGREGACAO_ENERGIA + 6,   // valor = posições em falta
  LOG_LACUNA_REPARTIDA                = LOGS_DA_AGREGACAO_ENERGIA + 7,   // valor = segundos da lacuna

  // --- a agregacao_eletrica -------------------------------------------------
  //  O ICP simulado pela curva do DEF-C44-506 (anexo B1). Valor = série ×
  //  1000000 + o resto, com a série da energia (0 o total, 1 a 3 as fases).
  //  O excesso e o fim dele são EVENTO: têm de chegar à flash antes de o ICP
  //  abrir, porque o disparo corta a corrente ao Mostrador. Um excesso sem
  //  fim no log é um corte possível; julgá-lo é da página, com as médias dos
  //  ficheiros. O +3 está livre.
  LOG_EXCESSO_NO_ICP                  = LOGS_DA_AGREGACAO_ELETRICA + 1,  // valor = série × 1000000 + VA
  LOG_EXCESSO_NO_ICP_TERMINOU         = LOGS_DA_AGREGACAO_ELETRICA + 2,  // valor = série × 1000000 + segundos
  LOG_RECONSTRUCAO_ELETRICA_CONCLUIDA = LOGS_DA_AGREGACAO_ELETRICA + 4,  // valor = registos lidos
  LOG_RECONSTRUCAO_ELETRICA_FALHOU    = LOGS_DA_AGREGACAO_ELETRICA + 5,  // valor = família

  // --- a ligacao_local ------------------------------------------------------
  //  O servidor arranca uma vez por arranque; se falhar, tenta-se de 5 em 5 s
  //  e o "falhou" sai só na primeira falha de cada episódio.
  LOG_SERVIDOR_LOCAL_NO_AR            = LOGS_DA_LIGACAO_LOCAL + 1,   // valor = tentativas até subir
  LOG_SERVIDOR_LOCAL_FALHOU           = LOGS_DA_LIGACAO_LOCAL + 2,   // valor = esp_err_t do httpd_start

  // --- a ota ----------------------------------------------------------------
  //  As versões vão codificadas: a × 10000 + b × 100 + c (otaCodificarVersao).
  LOG_OTA_VERIFICADA                  = LOGS_DA_OTA + 1,    // valor = ResultadoDaOta
  LOG_OTA_DESCARREGADA                = LOGS_DA_OTA + 2,    // valor = versão
  LOG_OTA_A_INSTALAR                  = LOGS_DA_OTA + 3,    // valor = versão
  LOG_OTA_CONFIRMADA                  = LOGS_DA_OTA + 4,    // valor = versão
  LOG_OTA_REVERTIDA                   = LOGS_DA_OTA + 5,    // valor = versão que falhou
  LOG_OTA_NAO_CONFIRMADA              = LOGS_DA_OTA + 6,    // valor = CriterioDaConfirmacao em falta
  LOG_OTA_VERSAO_RECUSADA             = LOGS_DA_OTA + 7,    // valor = versão
  LOG_OTA_CARREGADA                   = LOGS_DA_OTA + 8,    // valor = versão
  LOG_OTA_CARREGAMENTO_RECUSADO       = LOGS_DA_OTA + 9,    // valor = ResultadoDaOta
  LOG_OTA_REINICIO_ANTES_DA_CONFIRMACAO = LOGS_DA_OTA + 10, // valor = CriterioDaConfirmacao em falta

  // --- a ligacao_remota -----------------------------------------------------
  //  A falha sai só na primeira de uma série: as seguintes contam-se na
  //  tentativasFalhadasSeguidas (18004), e o túnel aberto diz quantas foram.
  LOG_TUNEL_ABERTO                    = LOGS_DA_LIGACAO_REMOTA + 1,  // valor = tentativas até abrir
  LOG_TUNEL_FALHOU                    = LOGS_DA_LIGACAO_REMOTA + 2,  // valor = codigoDaUltimaFalha (18005)
  LOG_TUNEL_FECHADO                   = LOGS_DA_LIGACAO_REMOTA + 3,  // valor = RazaoDoFechoDoTunel
  LOG_CHAVE_DO_TUNEL_CRIADA           = LOGS_DA_LIGACAO_REMOTA + 4,
  LOG_CHAVE_DO_TUNEL_APAGADA          = LOGS_DA_LIGACAO_REMOTA + 5,
  LOG_TUNEL_ASSOCIADO                 = LOGS_DA_LIGACAO_REMOTA + 6,
  //  EVENTO, para a gravação ser imediata: a chave apaga-se logo a seguir, e o
  //  produto volta ao estado de fábrica sem mais nenhum sinal de que foi removido.
  LOG_TUNEL_REMOVIDO                  = LOGS_DA_LIGACAO_REMOTA + 7,
  //  EVENTO, pela mesma razão: uma hora sem conta, e a chave apaga-se.
  LOG_EMPARELHAMENTO_EXPIROU          = LOGS_DA_LIGACAO_REMOTA + 8,
  //  A validade da subscrição mudou, pelo servidor: valor = os dias desde 1970
  //  (UTC) do último dia em que vale, ou 0 sem subscrição.
  LOG_SUBSCRICAO_ALTERADA             = LOGS_DA_LIGACAO_REMOTA + 9,
  //  A validade nova não se gravou: fica a antiga, e a ligação seguinte repete.
  LOG_SUBSCRICAO_NAO_GRAVADA          = LOGS_DA_LIGACAO_REMOTA + 10,

  // --- o ecra ---------------------------------------------------------------
  LOG_ECRA_INICIADO                   = LOGS_DO_ECRA + 1,   // valor = largura do painel
  LOG_PAINEL_DESCONFIGURADO           = LOGS_DO_ECRA + 2,   // valor = estado | orientação << 8 | pixel << 16
  LOG_PAINEL_SEM_RESPOSTA             = LOGS_DO_ECRA + 3,   // valor = identificador lido (0x04); sem leitura, 0 (o TE parou)
  LOG_PAINEL_VOLTOU                   = LOGS_DO_ECRA + 4,

  // --- o ambiente -----------------------------------------------------------
  //  O sensor: só nas transições. Os degraus da recuperação saem só na
  //  primeira volta de cada episódio; os seguintes contam-se nos dados.
  LOG_SENSOR_SEM_RESPOSTA             = LOGS_DO_AMBIENTE + 1,   // valor = esp_err_t da última falha
  LOG_SENSOR_VOLTOU                   = LOGS_DO_AMBIENTE + 2,   // valor = leituras falhadas seguidas
  LOG_RECUPERACAO_DO_SENSOR           = LOGS_DO_AMBIENTE + 3,   // valor = degrau, de 1 a 4
  LOG_AQUECEDOR_DO_SENSOR_LIGADO      = LOGS_DO_AMBIENTE + 4,
  LOG_SENSOR_REINICIOU_SOZINHO        = LOGS_DO_AMBIENTE + 5,
  LOG_RECONSTRUCAO_DO_AMBIENTE_CONCLUIDA = LOGS_DO_AMBIENTE + 6,   // valor = registos lidos
  LOG_RECONSTRUCAO_DO_AMBIENTE_FALHOU = LOGS_DO_AMBIENTE + 7,
  LOG_BARRAMENTO_DO_SENSOR_FALHOU     = LOGS_DO_AMBIENTE + 8,   // valor = esp_err_t

  // --- o dinheiro -----------------------------------------------------------
  //  O ficheiro é 1 o local e 2 o remoto.
  LOG_TARIFARIOS_LIDOS                = LOGS_DO_DINHEIRO + 1,   // valor = ficheiro × 100 + tarifários aceites
  LOG_TARIFARIOS_RECUSADOS            = LOGS_DO_DINHEIRO + 2,   // valor = ficheiro × 10000 + tarifário (do 1; 0 = o ficheiro) × 100 + motivo
  LOG_TARIFARIOS_GRAVADOS             = LOGS_DO_DINHEIRO + 3,   // valor = ficheiro × 100 + tarifários
  LOG_GRAVACAO_DOS_TARIFARIOS_FALHOU  = LOGS_DO_DINHEIRO + 4,   // valor = ficheiro

  // --- os logs --------------------------------------------------------------
  //  Saem todos da logs, que é a dona do conteúdo dos ficheiros dela; o
  //  armazenamento só lhe empresta as funções de ficheiro. O tradutor recusado
  //  é também dela: é a logsRegistarTradutor quem o regista.
  LOG_FICHEIRO_DE_LOGS_CRIADO         = LOGS_DOS_LOGS + 1,   // valor = número do ficheiro
  LOG_FICHEIRO_DE_LOGS_APAGADO        = LOGS_DOS_LOGS + 2,   // valor = número do ficheiro
  LOG_GRAVACAO_DOS_LOGS_FALHOU        = LOGS_DOS_LOGS + 3,   // valor = número do ficheiro
  LOG_LOGS_NAO_GRAVADOS               = LOGS_DOS_LOGS + 4,   // valor = entradas perdidas
  LOG_MENSAGENS_DESCARTADAS           = LOGS_DOS_LOGS + 5,   // valor = mensagens perdidas com a fila cheia
  LOG_TRADUTOR_RECUSADO               = LOGS_DOS_LOGS + 6,   // valor = código com o segundo tradutor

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

static constexpr NomeDeCodigoDeLog NOMES_DOS_CODIGOS_DE_LOG[] = {
    {LOG_CONTADOR_EM_SILENCIO,      "Contador em silêncio"},
    {LOG_TRAMA_CRC_ERRADO,          "Trama com CRC errado"},
    {LOG_TRAMA_COMPRIMENTO_ERRADO,  "Trama com comprimento errado"},
    {LOG_VALOR_EXPIROU,             "Valor expirou"},
    {LOG_VALOR_VOLTOU,              "Valor voltou"},
    {LOG_TRAMA_MAL_FORMADA,         "Trama mal formada"},
    {LOG_TRAMA_EXCECAO_MODBUS,      "Trama com exceção Modbus"},
    {LOG_LISTA_DA_BASE_ACERTADA,    "Lista da Base acertada"},
    {LOG_LISTA_DA_BASE_CHEIA,       "Lista da Base cheia"},
    {LOG_LISTA_DA_BASE_RECUSADA,    "Lista da Base recusada"},
    {LOG_DADOS_DA_BASE_RECUSADOS,   "Dados da Base recusados"},

    {LOG_HORA_ESTABELECIDA,         "Hora estabelecida"},
    {LOG_HORA_CORRIGIDA,            "Hora corrigida"},
    {LOG_HORA_SALTOU,               "Hora saltou"},
    {LOG_HORA_CONFIRMADA,           "Hora confirmada"},
    {LOG_HORA_SEM_CONFIRMACAO,      "Hora sem confirmação"},
    {LOG_LEITURA_DO_RELOGIO_RECUSADA, "Leitura do relógio recusada"},
    {LOG_VERAO_DIVERGE_DA_REGRA,    "Verão diverge da regra"},
    {LOG_HORA_LEGAL_MUDOU,          "Hora legal mudou"},

    {LOG_REDE_LIGADA,               "Rede ligada"},
    {LOG_REDE_CAIU,                 "Rede caiu"},
    {LOG_AP_NO_AR,                  "AP no ar"},
    {LOG_REDE_SEM_CREDENCIAIS,      "Rede sem credenciais"},
    {LOG_REDE_A_INSISTIR,           "Rede a insistir"},
    {LOG_MDNS_FALHOU,               "mDNS falhou"},
    {LOG_REDE_NAO_LIGOU,            "Rede não ligou"},
    {LOG_REDE_TROCOU_DE_PONTO,      "Rede trocou de ponto"},
    {LOG_BASE_ENCONTRADA,           "Base encontrada"},
    {LOG_BASE_NAO_ENCONTRADA,       "Base não encontrada"},

    {LOG_BASE_SEM_RESPOSTA,         "Base sem resposta"},
    {LOG_BASE_RECUPERADA,           "Base recuperada"},

    {LOG_CONFIGURACAO_DE_FABRICA,   "Configuração de fábrica"},
    {LOG_CONFIGURACAO_GRAVADA,      "Configuração gravada"},
    {LOG_CONFIGURACAO_INCOMPLETA,   "Configuração incompleta"},
    {LOG_CONFIGURACAO_RECUSADA,     "Configuração recusada"},
    {LOG_REPOSICAO_PEDIDA,          "Reposição pedida"},
    {LOG_REPOSICAO_EXECUTADA,       "Reposição executada"},
    {LOG_CONFIGURACAO_APLICADA,     "Configuração aplicada"},

    {LOG_FLASH_FORMATADA,           "Flash formatada"},
    {LOG_FORMATACAO_FALHOU,         "Formatação falhou"},
    {LOG_MONTAGEM_FALHOU,           "Montagem falhou"},
    {LOG_SEM_FLASH,                 "Sem flash até reiniciar"},
    {LOG_FICHEIRO_CRIADO,           "Ficheiro criado"},
    {LOG_POSICOES_SEM_DADOS,        "Posições sem dados"},
    {LOG_FICHEIRO_APAGADO_POR_ESPACO, "Ficheiro apagado por espaço"},
    {LOG_FICHEIRO_APAGADO_POR_IDADE,  "Ficheiro apagado por idade"},
    {LOG_ESCRITA_FALHOU,            "Escrita de registo falhou"},
    {LOG_FICHEIRO_EM_QUARENTENA,    "Ficheiro em quarentena"},
    {LOG_REGISTOS_DESCARTADOS,      "Registos descartados"},
    {LOG_DESCARTES_TERMINARAM,      "Descartes terminaram"},
    {LOG_REGISTO_RECUSADO,          "Registo recusado"},
    {LOG_TEMPORARIOS_APAGADOS,      "Temporários apagados"},

    {LOG_REINICIO_PEDIDO,           "Reinício pedido"},
    {LOG_REINICIO_FORCADO,          "Reinício forçado"},
    {LOG_REINICIO_NAO_ANUNCIADO,    "Reinício não anunciado"},
    {LOG_VIDA_DO_ARRANQUE_ANTERIOR, "Vida do arranque anterior"},
    {LOG_REINICIO_ANTERIOR_PEDIDO,  "Reinício anterior pedido"},
    {LOG_RAM_INTERNA_EM_BAIXO,      "RAM interna em baixo"},

    {LOG_MUNDO_APURADO,             "Mundo apurado"},
    {LOG_MUNDO_NAO_APURADO,         "Mundo não apurado"},
    {LOG_MUNDO_MUDOU,               "Mundo mudou"},
    {LOG_SONDA_EM_SILENCIO,         "Sonda em silêncio"},
    {LOG_SONDA_CRC_ERRADO,          "Sonda com CRC errado"},
    {LOG_SONDA_COMPRIMENTO_ERRADO,  "Sonda com comprimento errado"},
    {LOG_SONDA_MAL_FORMADA,         "Sonda mal formada"},
    {LOG_SONDA_EXCECAO_MODBUS,      "Sonda com exceção Modbus"},

    {LOG_CONTADOR_DIVERGE_DA_ERSE,  "Contador diverge da ERSE"},
    {LOG_CONTADOR_VOLTA_A_BATER,    "Contador volta a bater com a ERSE"},
    {LOG_SITUACAO_DA_ERSE_MUDOU,    "Situação da ERSE mudou"},
    {LOG_TABELA_ERSE_VALIDADA,      "Tabela ERSE validada"},
    {LOG_TABELA_ERSE_CABECALHO_INVALIDO, "Tabela ERSE com cabeçalho inválido"},
    {LOG_TABELA_ERSE_RAMO_EM_FALTA, "Tabela ERSE com ramo em falta"},
    {LOG_TABELA_ERSE_FOLHA_INVALIDA, "Tabela ERSE com folha inválida"},
    {LOG_TABELA_ERSE_BI_DIVERGE_DO_TRI, "Tabela ERSE: bi diverge do tri"},
    {LOG_TABELA_ERSE_DA_FLASH_EM_USO, "Tabela ERSE da flash em uso"},
    {LOG_TABELA_ERSE_DA_FLASH_IGNORADA, "Tabela ERSE da flash ignorada"},
    {LOG_TABELA_ERSE_DA_FLASH_RECUSADA, "Tabela ERSE da flash recusada"},
    {LOG_TABELA_ERSE_SEM_FLASH,     "Tabela ERSE sem flash"},

    {LOG_TOTALIZADOR_DESCONTINUO,   "Totalizador A+ descontínuo"},
    {LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO, "Totalizador A− descontínuo"},
    {LOG_RECONSTRUCAO_INICIADA,     "Reconstrução da energia iniciada"},
    {LOG_RECONSTRUCAO_CONCLUIDA,    "Reconstrução da energia concluída"},
    {LOG_RECONSTRUCAO_SEM_DADOS,    "Reconstrução sem dados no início"},
    {LOG_RECONSTRUCAO_COM_LACUNAS,  "Reconstrução com lacunas"},
    {LOG_LACUNA_REPARTIDA,          "Lacuna de energia repartida"},

    {LOG_EXCESSO_NO_ICP,            "Excesso de potência no ICP"},
    {LOG_EXCESSO_NO_ICP_TERMINOU,   "Excesso de potência no ICP terminou"},
    {LOG_RECONSTRUCAO_ELETRICA_CONCLUIDA, "Reconstrução elétrica concluída"},
    {LOG_RECONSTRUCAO_ELETRICA_FALHOU, "Reconstrução elétrica falhou"},

    {LOG_SERVIDOR_LOCAL_NO_AR,      "Servidor local no ar"},
    {LOG_SERVIDOR_LOCAL_FALHOU,     "Servidor local falhou"},
    {LOG_OTA_VERIFICADA,            "Atualizações verificadas"},
    {LOG_OTA_DESCARREGADA,          "Versão nova descarregada"},
    {LOG_OTA_A_INSTALAR,            "A instalar versão nova"},
    {LOG_OTA_CONFIRMADA,            "Versão nova confirmada"},
    {LOG_OTA_REVERTIDA,             "Versão nova revertida"},
    {LOG_OTA_NAO_CONFIRMADA,        "Versão nova não confirmada a tempo"},
    {LOG_OTA_VERSAO_RECUSADA,       "Versão posta de parte"},
    {LOG_OTA_CARREGADA,             "Firmware carregado"},
    {LOG_OTA_CARREGAMENTO_RECUSADO, "Firmware carregado recusado"},
    {LOG_OTA_REINICIO_ANTES_DA_CONFIRMACAO, "Confirmação interrompida"},
    {LOG_TUNEL_ABERTO,              "Túnel aberto"},
    {LOG_TUNEL_FALHOU,              "Túnel não abriu"},
    {LOG_TUNEL_FECHADO,             "Túnel fechado"},
    {LOG_CHAVE_DO_TUNEL_CRIADA,     "Chave do túnel criada"},
    {LOG_CHAVE_DO_TUNEL_APAGADA,    "Chave do túnel apagada"},
    {LOG_TUNEL_ASSOCIADO,           "Associado a uma conta"},
    {LOG_TUNEL_REMOVIDO,            "Removido da conta pelo servidor"},
    {LOG_EMPARELHAMENTO_EXPIROU,    "Emparelhamento expirou: a ligação remota desativou-se"},
    {LOG_SUBSCRICAO_ALTERADA,       "Subscrição alterada pelo servidor"},
    {LOG_SUBSCRICAO_NAO_GRAVADA,    "Subscrição recebida e não gravada"},
    {LOG_ECRA_INICIADO,             "Ecrã iniciado"},
    {LOG_PAINEL_DESCONFIGURADO,     "Painel desconfigurado"},
    {LOG_PAINEL_SEM_RESPOSTA,       "Painel sem resposta"},
    {LOG_PAINEL_VOLTOU,             "Painel voltou a responder"},

    {LOG_SENSOR_SEM_RESPOSTA,       "Sensor do ambiente sem resposta"},
    {LOG_SENSOR_VOLTOU,             "Sensor do ambiente voltou a responder"},
    {LOG_RECUPERACAO_DO_SENSOR,     "Recuperação do sensor do ambiente"},
    {LOG_AQUECEDOR_DO_SENSOR_LIGADO, "Aquecedor do sensor encontrado ligado"},
    {LOG_SENSOR_REINICIOU_SOZINHO,  "Sensor do ambiente reiniciou sozinho"},
    {LOG_RECONSTRUCAO_DO_AMBIENTE_CONCLUIDA, "Reconstrução do ambiente concluída"},
    {LOG_RECONSTRUCAO_DO_AMBIENTE_FALHOU, "Reconstrução do ambiente falhou"},
    {LOG_BARRAMENTO_DO_SENSOR_FALHOU, "Barramento do sensor não iniciado"},
    {LOG_TARIFARIOS_LIDOS,          "Tarifários lidos"},
    {LOG_TARIFARIOS_RECUSADOS,      "Tarifários recusados"},
    {LOG_TARIFARIOS_GRAVADOS,       "Tarifários gravados"},
    {LOG_GRAVACAO_DOS_TARIFARIOS_FALHOU, "Gravação dos tarifários falhou"},

    {LOG_FICHEIRO_DE_LOGS_CRIADO,   "Ficheiro de logs criado"},
    {LOG_FICHEIRO_DE_LOGS_APAGADO,  "Ficheiro de logs apagado"},
    {LOG_GRAVACAO_DOS_LOGS_FALHOU,  "Gravação dos logs falhou"},
    {LOG_LOGS_NAO_GRAVADOS,         "Logs não gravados"},
    {LOG_MENSAGENS_DESCARTADAS,     "Mensagens de log descartadas"},
    {LOG_TRADUTOR_RECUSADO,         "Tradutor recusado"},

    {LOG_ARRANQUE,                  "Arranque"},
    {LOG_TAREFA_CRIADA,             "Tarefa criada"},
    {LOG_TAREFA_NAO_CRIADA,         "Tarefa não criada"},
    {LOG_TAREFA_NAO_REGISTADA,      "Tarefa não registada"}};

static_assert(sizeof(NOMES_DOS_CODIGOS_DE_LOG) / sizeof(NOMES_DOS_CODIGOS_DE_LOG[0]) <= 255,
              "mais de 255 codigos de log: o NUMERO_DE_NOMES_DE_CODIGOS_DE_LOG passa a uint16_t");

static constexpr uint8_t NUMERO_DE_NOMES_DE_CODIGOS_DE_LOG =
    sizeof(NOMES_DOS_CODIGOS_DE_LOG) / sizeof(NOMES_DOS_CODIGOS_DE_LOG[0]);

//  A posição de um código na tabela dos nomes, ou -1 sem nome. É também o
//  lugar do tradutor dele (logs.cpp), e o que a LOGS_REGISTAR_TRADUTOR confere
//  ao compilar.
constexpr int16_t posicaoDoNomeDoCodigoDeLog(uint16_t codigo) {
  for (uint8_t i = 0; i < NUMERO_DE_NOMES_DE_CODIGOS_DE_LOG; i++) {
    if (NOMES_DOS_CODIGOS_DE_LOG[i].codigo == codigo) return i;
  }
  return -1;
}

// ============================================================================
//  Medidas de apresentação
// ============================================================================

//  O TAMANHO DO BUFFER de uma duração legível, ±dddd:hh:mm:ss.mmm: o sinal
//  mais dezassete caracteres, mais o terminador, com folga para os dias
//  passarem a cinco dígitos ao fim de 27 anos ligado.
static const uint8_t LARGURA_DA_DURACAO = 24;

//  A LARGURA DE UMA HORA LEGAL EM ISO, com o desvio: "2026-10-25T01:30:00+00:00".
//  É a forma da relogioFormatarIsoLegal, e é por ela que se alinham as colunas
//  onde uma hora aparece. A UTC, com o "Z", é mais curta.
static const uint8_t LARGURA_DA_HORA_LEGAL = 25;

//  O buffer de uma hora ISO, com o terminador e folga.
static const uint8_t TAMANHO_DA_HORA_ISO = 32;

//  OS BUFFERS DE UMA LINHA DE LOG, que quem a pede entrega à
//  logsFormatarMensagem. A logs escreve neles e quem pede guarda-os; a medida é
//  uma só, e por isso vive aqui e não em nenhum dos dois.
//    tempos   "[" + a hora legal + "] [" + a duração + "]", mais o terminador.
//    texto    o nível, o nome, o valor cru, o valor traduzido e as repetições.
static const uint8_t TAMANHO_DOS_TEMPOS_DO_LOG = 1 + LARGURA_DA_HORA_LEGAL + 3 + LARGURA_DA_DURACAO + 1;
static const uint8_t TAMANHO_DO_TEXTO_DO_LOG   = 192;

//  A largura da coluna do nome de um dado na consola. Um nome mais comprido
//  sai inteiro, e só essa linha desalinha.
static const uint8_t LARGURA_DO_NOME = 44;

//  A largura da coluna do valor, antes da idade.
static const uint8_t LARGURA_DO_VALOR = 26;

//  O que se mostra no lugar de um valor ofuscado. Sempre o mesmo, qualquer
//  que seja o tamanho do valor, para não se saber quantos caracteres tem.
#define TEXTO_OFUSCADO            "********"

//  O texto já formatado de um valor: cabe uma lista de seis bytes em
//  hexadecimal, um IP, um texto de 64 caracteres com acentos.
static const uint8_t TAMANHO_DO_TEXTO_DE_UM_VALOR = 160;
