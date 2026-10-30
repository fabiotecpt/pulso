// ============================================================================
//  vocabulario.h — Nomes e identificadores
//  Contador Inteligente · Mostrador ESP32-S3
//
//  É FOLHA: toda a gente o usa, ele não usa ninguém. Não inclui nada.
//
//  Cada nome é definido AQUI uma vez. O código que o serve aparece num sítio
//  só: a tabela do rotas.ino refere estas constantes e junta-lhes a função e a
//  permissão de origem; o codec_mundo refere as da Base. Não há duplicação —
//  há um sítio para o nome e outro para o comportamento, e desta lista sabe-se
//  num ecrã o que existe.
//
//  Vivem aqui também os LIMITES e as MEDIDAS que valem para todas as tarefas —
//  o comprimento dos nomes, a pilha de cada uma —, para se verem e mudarem num
//  sítio só, sem abrir o ficheiro de ninguém.
// ============================================================================

#pragma once

#include <stdint.h>

// ============================================================================
//  Medidas comuns
// ============================================================================

//  O COMPRIMENTO MÁXIMO DE UM NOME DE CAMPO, em todas as tarefas. A consola
//  alinha os ":" por ele, e um nome escrito diretamente no código que passe
//  daqui não compila (tipos.h). As chaves das grandezas também contam: são
//  verificadas pela nomesCabem, junto de cada tabela.
static const uint8_t LARGURA_DO_NOME = 36;

// --- as tarefas -------------------------------------------------------------
//  A pilha, a prioridade e o núcleo de cada uma. A pilha conta-se em bytes, e
//  o que cada tarefa já gastou no pior momento vê-se no comando "estados", ao
//  lado deste total.
//
//  AS PORTAS — consola, ligacao_local e ligacao_remota — PAGAM POR OUTRAS: as
//  funções de mostrar e de resposta de todas as tarefas correm na pilha de
//  quem pergunta. É por isso que têm a mesma medida, e é ela que sobe quando
//  uma função de mostrar crescer.
//
//  Prioridade: 5 é a mais alta (a reiniciar não pode ficar presa). Núcleo: 0
//  tem o rádio e as portas; 1 tem o trabalho sobre os dados.
static const uint32_t PILHA_DAS_PORTAS = 8192;

//  A logs grava os ficheiros dela na sua própria pilha, pelas funções de
//  ficheiro do armazenamento, e o LittleFS pede lá dentro mais do que os 3 KB
//  que chegavam ao anel.
static const uint32_t    PILHA_DOS_LOGS                = 6144;
static const uint8_t     PRIORIDADE_DOS_LOGS           = 3;
static const uint8_t     NUCLEO_DOS_LOGS               = 0;

static const uint32_t    PILHA_DA_CONFIGURACAO         = 8192;
static const uint8_t     PRIORIDADE_DA_CONFIGURACAO    = 4;
static const uint8_t     NUCLEO_DA_CONFIGURACAO        = 0;

static const uint32_t    PILHA_DA_REDE                 = 8192;   // mDNS e sockets
static const uint8_t     PRIORIDADE_DA_REDE            = 3;
static const uint8_t     NUCLEO_DA_REDE                = 0;

static const uint32_t    PILHA_DA_BASE                 = 6144;
static const uint8_t     PRIORIDADE_DA_BASE            = 3;
static const uint8_t     NUCLEO_DA_BASE                = 0;

static const uint32_t    PILHA_DO_RELOGIO              = 4096;
static const uint8_t     PRIORIDADE_DO_RELOGIO         = 2;
static const uint8_t     NUCLEO_DO_RELOGIO             = 1;

static const uint32_t    PILHA_DA_SONDAGEM             = 6144;
static const uint8_t     PRIORIDADE_DA_SONDAGEM        = 2;
static const uint8_t     NUCLEO_DA_SONDAGEM            = 1;

static const uint32_t    PILHA_DO_CODEC                = 8192;
static const uint8_t     PRIORIDADE_DO_CODEC           = 3;
static const uint8_t     NUCLEO_DO_CODEC               = 1;

static const uint32_t    PILHA_DA_ERSE                 = 6144;   // análise do JSON
static const uint8_t     PRIORIDADE_DA_ERSE            = 1;
static const uint8_t     NUCLEO_DA_ERSE                = 1;

//  A da energia leva a reconstrução, com o bloco de leitura e a repartição das
//  lacunas; a elétrica só acumula janelas.
static const uint32_t    PILHA_DA_AGREGACAO_ENERGIA      = 8192;
static const uint8_t     PRIORIDADE_DA_AGREGACAO_ENERGIA = 2;
static const uint8_t     NUCLEO_DA_AGREGACAO_ENERGIA     = 1;

static const uint32_t    PILHA_DA_AGREGACAO_ELETRICA      = 6144;
static const uint8_t     PRIORIDADE_DA_AGREGACAO_ELETRICA = 2;
static const uint8_t     NUCLEO_DA_AGREGACAO_ELETRICA     = 1;

static const uint32_t    PILHA_DO_ARMAZENAMENTO        = 8192;
static const uint8_t     PRIORIDADE_DO_ARMAZENAMENTO   = 2;
static const uint8_t     NUCLEO_DO_ARMAZENAMENTO       = 1;

static const uint32_t    PILHA_DO_ECRA                 = 8192;
static const uint8_t     PRIORIDADE_DO_ECRA            = 2;
static const uint8_t     NUCLEO_DO_ECRA                = 1;

static const uint32_t    PILHA_DA_LIGACAO_LOCAL        = PILHA_DAS_PORTAS;
static const uint8_t     PRIORIDADE_DA_LIGACAO_LOCAL   = 3;
static const uint8_t     NUCLEO_DA_LIGACAO_LOCAL       = 0;

static const uint32_t    PILHA_DA_LIGACAO_REMOTA       = PILHA_DAS_PORTAS;
static const uint8_t     PRIORIDADE_DA_LIGACAO_REMOTA  = 2;
static const uint8_t     NUCLEO_DA_LIGACAO_REMOTA      = 0;

static const uint32_t    PILHA_DA_CONSOLA              = PILHA_DAS_PORTAS;
static const uint8_t     PRIORIDADE_DA_CONSOLA         = 1;
static const uint8_t     NUCLEO_DA_CONSOLA             = 0;

static const uint32_t    PILHA_DA_REINICIAR            = 4096;
static const uint8_t     PRIORIDADE_DA_REINICIAR       = 5;
static const uint8_t     NUCLEO_DA_REINICIAR           = 0;

static const uint32_t    PILHA_DA_OTA                  = 8192;
static const uint8_t     PRIORIDADE_DA_OTA             = 2;
static const uint8_t     NUCLEO_DA_OTA                 = 0;

// ============================================================================
//  0. Identidade do firmware
// ============================================================================
//  A versão é um NOME, e por isso vive aqui: quem a mostra — a rota do estado,
//  a página, a OTA a decidir se vale a pena descarregar — não tem de conhecer
//  ficheiro nenhum para lá chegar.
//
//  A DATA NÃO ESTÁ COLADA À VERSÃO, e é decisão. Uma versão com a data escrita
//  à mão desatualiza-se em silêncio no dia em que se grave sem lhe tocar, e
//  passa a mentir com a autoridade de quem foi escrito de propósito. O __DATE__
//  não pode mentir: o pré-processador escreve-o no ato de compilar.
//
//  Funciona porque os .ino são UMA unidade de compilação — mexer em qualquer um
//  deles recompila o conjunto e a data acompanha. A cache do IDE só congela
//  bibliotecas compiladas à parte, e esta macro não vive numa.
//
//  Se um dia se quiser mesmo o campo único "0.0.1.2026.12.01", é concatenar as
//  duas na função que as mostra. Guardadas, ficam separadas.
#define VERSAO_DO_FIRMWARE        "0.0.1"
#define DATA_DA_COMPILACAO        __DATE__ " " __TIME__

// ============================================================================
//  1. Rotas da Base (contrato Base<->Mostrador)
// ============================================================================
//  Usadas só pelo codec_mundo, que detém a semântica do contrato. A tarefa
//  base transporta e não sabe o que são.

//  GET devolve a lista guardada; POST altera-a (set, upsert, remove).
#define ROTA_DA_BASE_PARAMETROS   "/api/parameters"
#define ROTA_DA_BASE_DADOS        "/api/data"         // GET — o que se leu

//  Os name começados por isto pertencem ao Mostrador, por convenção do contrato. É o
//  único sítio onde o prefixo está escrito.
#define PREFIXO_DOS_PARAMETROS_DO_MOSTRADOR  "MX"

//  Injeção de comando avulso. O caminho leva a TRAMA INTEIRA em hexadecimal,
//  com o CRC já incluído — daí o "com crc" no nome. A Base tem também uma
//  variante que calcula o CRC por nós; não se usa, porque calcular o CRC uma
//  vez em compilação é de graça e poupa trabalho ao outro lado.
//
//  ATENÇÃO À POSSE: o caminho de um pedido destes é MONTADO EM EXECUÇÃO
//  (prefixo + hex), ao contrário de todos os outros, que são literais deste
//  ficheiro. Quem pede tem de manter o buffer do caminho vivo até colher() ou
//  libertar() — a mesma regra que o PedidoHttp já impõe ao corpo.
#define ROTA_DA_BASE_COMANDO_COM_CRC  "/api/cmd_c_crc/"


//  A sonda de descoberta. O Mostrador manda a pergunta em difusão, a Base
//  responde com uma linha que começa pela palavra abaixo, e o endereço de
//  origem do pacote É a resposta. Não é protocolo: são duas palavras e um
//  porto, e existe porque o mDNS falha em demasiados routers domésticos para
//  ser o único caminho.
#define PORTO_DA_SONDA_DA_BASE    50505
#define SONDA_PERGUNTA_PELA_BASE  "MOSTRADOR?"
#define SONDA_RESPOSTA_DA_BASE    "BASE"


// ============================================================================
//  2. Rotas servidas pelo Mostrador
// ============================================================================
//  A permissão de origem NÃO se declara aqui — declara-se na tabela do
//  rotas.ino, ao lado da função que responde.

// --- leitura de dados -------------------------------------------------------
#define ROTA_FICHEIROS            "/api/ficheiros"
#define ROTA_LER                  "/api/ler"
#define ROTA_CABECALHO            "/api/cabecalho"
#define ROTA_GRAFICO              "/api/grafico"

// --- estados e logs ---------------------------------------------------------
//  O estado de cada tarefa, pela função de mostrar dela: tudo na consola, só
//  o marcado para a API do outro lado. A saúde do produto é o estado da
//  reiniciar. Aceita origem remota, tal como os logs — é precisamente esta
//  informação que permite perceber a distância porque é que um produto se
//  está a comportar mal.
#define ROTA_ESTADOS              "/api/estados"
#define ROTA_LOGS                 "/api/logs"

// --- ERSE -------------------------------------------------------------------
//  A tabela dos períodos horários da ERSE, tal como está no firmware.
#define ROTA_ERSE                 "/api/erse"

// --- proxy para a Base ------------------------------------------------------
#define ROTA_PROXY_DA_BASE        "/api/base"

// --- ficheiros --------------------------------------------------------------
//  Apenas origem local: escrever dados por túnel é poder a mais.
#define ROTA_DESCARREGAR          "/descarregar"
#define ROTA_SUBSTITUIR_FICHEIRO  "/ficheiro"

// --- configuração -----------------------------------------------------------
//  Duas rotas e não uma: o PedidoDeRota não leva método, e as permissões das
//  duas são diferentes. Ler é inócuo e serve-se pela série; gravar não.
//
//  A leitura traz os valores, e com esquema=1 também os tipos e os limites,
//  para a página desenhar o formulário sozinha.
//
//  Os dois caminhos acabam no mesmo segmento, e o nome do comando da consola já
//  não sai do caminho — é coluna própria na tabela do rotas.ino.
#define ROTA_CONFIGURAR_LER       "/api/config"

// --- ações ------------------------------------------------------------------
#define ROTA_CONFIGURAR           "/config"
#define ROTA_REPOR                "/repor"
#define ROTA_REINICIAR            "/reiniciar"
#define ROTA_OTA                  "/ota"

// --- página -----------------------------------------------------------------
#define ROTA_PAGINA               "/"

// ============================================================================
//  3. Identificadores das grandezas
// ============================================================================
//  DUAS FAMÍLIAS, QUE NUNCA SE MISTURAM
//
//    PRIMÁRIAS   o que se LÊ do contador. Identificador = endereço do registo
//                Modbus, único e tirado do próprio mapa. Ninguém as reescreve:
//                o que lá está é o que o contador disse, em cru.
//
//    DERIVADAS   o que se CALCULA a partir das primárias. Gama própria, a
//                partir de 0xF000, que nunca colide com endereços de registo.
//
//  O QUE SE MOSTRA É O QUE O CONTADOR LEU. As únicas derivadas são as JUNÇÕES
//  que o catálogo de comandos define: o P, que junta o P+ e o P- num valor com
//  sinal, e o S, que soma o S+ e o S- na V1 e se calcula de V x I na V0, que
//  não tem registos de aparente. Tudo o resto — corrente, fator de potência,
//  frequência, energias — é primária e lê-se.
//
//  Cada identificador tem UMA fonte só. Quem quer o P ou o S usa a derivada, e
//  nunca tem de saber o mundo nem a versão HAN. As parcelas (P+, P-, S+, S-)
//  continuam a existir como primárias, para quem as quiser em cru.
//
//  OS NOMES SEGUEM A MESMA REGRA
//    - a primária chama-se GRANDEZA_ seguido do nome da grandeza;
//    - TODAS as derivadas começam por GRANDEZA_DERIVADA_, tenham ou não
//      primária equivalente. A família lê-se no início do nome, sem ir ver o
//      valor, como nos REGISTO_.
//
//  AS ESCALAS
//    Primárias: a do próprio registo, com o scaler implícito — tensão, corrente
//    e frequência em décimas, fator de potência em milésimos, energias em Wh,
//    potências em W e VA.
//    Derivadas: a que está escrita em cada linha.
//
//  AS GRANDEZAS DE OUTROS DONOS NÃO TÊM IDENTIFICADOR
//    Conhecem-se pela CHAVE, na tabela de DescritorDeCampo do .ino de cada
//    dono. Só as de cima têm número, porque são endereços de registos e o
//    codec_mundo trabalha com eles.
//
//  "Só trifásico" e "só com exportação" dizem em que mundos a grandeza pode
//  existir. Se existe no mundo atual, di-lo o existeNoMundo do
//  estado_codec_mundo.

// --- primárias: identificador = endereço do registo -------------------------
enum : uint16_t {
  //  O período em que o contador diz estar, no 1.º byte: 1 = vazio, 2 = ponta,
  //  3 = cheia. São os mesmos números do enum Periodo do tipos.h, de propósito:
  //  o nome escreve-se pela erseNomeDoPeriodo, e comparar com a ERSE é uma
  //  igualdade.
  //
  //  O catálogo de comandos chama a este registo "tarifa ativa". Aqui fica
  //  "período do contador", que é mais correto: diz em que período está, não
  //  que tarifa o cliente tem.
  GRANDEZA_PERIODO_CONTADOR                = 0x000B,

  GRANDEZA_ENERGIA_ATIVA_IMPORTADA         = 0x0016,   // A+ agregado, Wh
  GRANDEZA_ENERGIA_ATIVA_EXPORTADA         = 0x0017,   // A- agregado; só com exportação

  GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L1      = 0x001C,   // só trifásico
  GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L2      = 0x001D,   // só trifásico
  GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L3      = 0x001E,   // só trifásico
  GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L1      = 0x001F,   // só trifásico, com exportação
  GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L2      = 0x0020,   // só trifásico, com exportação
  GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L3      = 0x0021,   // só trifásico, com exportação

  GRANDEZA_TENSAO_L1                       = 0x006C,   // décimas de V
  GRANDEZA_CORRENTE_L1                     = 0x006D,   // décimas de A
  GRANDEZA_TENSAO_L2                       = 0x006E,   // só trifásico
  GRANDEZA_CORRENTE_L2                     = 0x006F,   // só trifásico
  GRANDEZA_TENSAO_L3                       = 0x0070,   // só trifásico
  GRANDEZA_CORRENTE_L3                     = 0x0071,   // só trifásico
  GRANDEZA_CORRENTE_SOMA                   = 0x0072,   // só trifásico

  GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L1     = 0x0073,   // só trifásico, W
  GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L1     = 0x0074,   // só trifásico, com exportação
  GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L2     = 0x0075,   // só trifásico
  GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L2     = 0x0076,   // só trifásico, com exportação
  GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L3     = 0x0077,   // só trifásico
  GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L3     = 0x0078,   // só trifásico, com exportação

  GRANDEZA_POTENCIA_ATIVA_IMPORTADA        = 0x0079,   // P+ agregado, W
  GRANDEZA_POTENCIA_ATIVA_EXPORTADA        = 0x007A,   // P- agregado; só com exportação

  GRANDEZA_FATOR_DE_POTENCIA               = 0x007B,   // milésimos; agregado
  GRANDEZA_FATOR_DE_POTENCIA_L1            = 0x007C,   // só trifásico
  GRANDEZA_FATOR_DE_POTENCIA_L2            = 0x007D,   // só trifásico
  GRANDEZA_FATOR_DE_POTENCIA_L3            = 0x007E,   // só trifásico

  GRANDEZA_FREQUENCIA                      = 0x007F,   // décimas de Hz

  //  As aparentes só existem na V1.
  GRANDEZA_APARENTE_IMPORTADA_L1           = 0x00AB,   // S+ L1, VA; só trifásico
  GRANDEZA_APARENTE_EXPORTADA_L1           = 0x00AC,   // S- L1; só trifásico, com exportação
  GRANDEZA_APARENTE_IMPORTADA_L2           = 0x00AD,
  GRANDEZA_APARENTE_EXPORTADA_L2           = 0x00AE,
  GRANDEZA_APARENTE_IMPORTADA_L3           = 0x00AF,
  GRANDEZA_APARENTE_EXPORTADA_L3           = 0x00B0,

  GRANDEZA_APARENTE_IMPORTADA              = 0x00B1,   // S+ agregado, QI+QIV
  GRANDEZA_APARENTE_EXPORTADA              = 0x00B2    // S- agregado, QII+QIII
};

// --- registos que não são grandezas -----------------------------------------
//  Lêem-se ao contador como qualquer outro registo, mas não ocupam lugar no
//  vetor de grandezas do estado_codec_mundo: não medem nada. Os três de baixo
//  dizem o que o contador É; o relógio diz que horas são nele.
//
//  O que se lê em ciclo não é decidido por esta lista — é a tabela de cada
//  mundo, no codec_mundo, que o diz:
//
//    REGISTO_RELOGIO  lê-se EM CICLO, e vai para o campo próprio relogio do
//                     estado_codec_mundo. É a única fonte de hora do produto,
//                     e quem a interpreta é o relogio. Não é escolhível para o
//                     ecrã: a hora que o ecrã mostra é a do relogio, já
//                     convertida e já validada, nunca a do contador em bruto.
//
//    os outros três   lê-os a sondagem_mundo, uma vez. Com eles lê também o
//                     0x001C e o 0x0017 da lista de cima — esses dois pela
//                     RECUSA: um endereço que não existe devolve exceção, e é
//                     assim que se sabe se há três fases e se há exportação.
enum : uint16_t {
  REGISTO_RELOGIO                     = 0x0001,   // 12 B: hora legal + estado
  REGISTO_STATUS_CONTROL              = 0x0009,   // bits 5:4 = versão HAN
  REGISTO_CALENDARIO_ATIVO            = 0x000A,   // "CD3T  ", "CS3T  "
  REGISTO_POTENCIA_CONTRATADA         = 0x0012    // VA
};

// --- derivadas: gama própria, fora da dos registos --------------------------
//  Só as junções do catálogo de comandos. Uma derivada nasce com o instante
//  mais recente dos seus pais, e fica vazia se algum deles estiver vazio.
//
//  Um CANAL é uma fase no trifásico, ou o agregado. Por canal:
//    P  = P+ - P-       com P- = 0 onde não existe (sem exportação)
//    S  = S+ + S-       na V1, com S- = 0 onde não existe
//    S  = V x I         na V0, arredondado ao VA por excesso
//  O agregado do trifásico lê-se nos registos agregados; só o S da V0, que não
//  tem agregado nenhum, é a soma das três fases.
//
//  Os números saltam onde estavam as derivadas que saíram — corrente, fator de
//  potência e as parcelas P+, P-, S+, S- —, que agora se leem. Não se
//  reaproveitam.
enum : uint16_t {
  GRANDEZA_DERIVADA_PRIMEIRA                  = 0xF000,

  GRANDEZA_DERIVADA_POTENCIA_ATIVA            = 0xF008,   // P com sinal, W; positivo = importação
  GRANDEZA_DERIVADA_POTENCIA_ATIVA_L1         = 0xF009,   // só trifásico
  GRANDEZA_DERIVADA_POTENCIA_ATIVA_L2         = 0xF00A,   // só trifásico
  GRANDEZA_DERIVADA_POTENCIA_ATIVA_L3         = 0xF00B,   // só trifásico

  GRANDEZA_DERIVADA_APARENTE                  = 0xF00C,   // S, VA
  GRANDEZA_DERIVADA_APARENTE_L1               = 0xF00D,   // só trifásico
  GRANDEZA_DERIVADA_APARENTE_L2               = 0xF00E,   // só trifásico
  GRANDEZA_DERIVADA_APARENTE_L3               = 0xF00F    // só trifásico
};

//  Dimensiona o estado_codec_mundo, que tem a forma de todos os mundos. Hoje
//  são 45 — 37 primárias e 8 derivadas. Sobe quando for preciso; cada lugar a
//  mais custa 24 B em cada cópia inteira do estado.
static const uint8_t NUMERO_MAXIMO_DE_GRANDEZAS = 50;

//  Quantas grandezas o cliente pode escolher para o ecrã. Cada lugar custa
//  4 B na configuração: guarda-se o resumo da chave, não a chave.
static const uint8_t NUMERO_MAXIMO_DE_GRANDEZAS_NO_ECRA = 32;

// ============================================================================
//  4. Códigos de log
// ============================================================================
//  Só entram factos que o resto do sistema não conta. Se entrasse tudo, os
//  raros seriam empurrados para fora pelos comuns.
//
//  O valor de um log é int32_t para qualquer código, mesmo quando é tempo. É
//  uma das exceções à regra do int64_t, e quem regista um tempo aqui converte
//  no ponto de chamada.
//
//  O SIGNIFICADO DO VALOR NÃO ESTÁ AQUI. Quem regista um código escreve, no seu
//  próprio .ino, o tradutor que o põe em texto, e entrega-o à logs no
//  xxxCriar() pela logsRegistarTradutor. A logs mostra o texto ao lado do
//  número e não sabe o que nenhum dos dois quer dizer. Um código sem tradutor
//  sai só com o número, e não se perde nada.
//
//  Um código, um dono: um segundo tradutor para o mesmo código é recusado e
//  contado no diagnóstico da logs. Os comentários abaixo continuam a dizer o
//  que cada valor leva — são o contrato que o tradutor cumpre.
//
//  OS CÓDIGOS VÃO EM BLOCOS DE VINTE, um por assunto, e cada bloco tem um dono
//  só — ou dois que falam do mesmo, como a sondagem e o codec nas tramas. Um
//  código novo entra no bloco do assunto dele. Vinte deixam folga a todos: o
//  assunto mais cheio hoje leva oito.
//
//  OS NÚMEROS FICAM GRAVADOS nos ficheiros dos logs, e são eles que dão o nome
//  e o tradutor quando se leem. Com produtos em campo não se renumeram.
//
//  >>> ESTA LISTA CRESCE COM AS TAREFAS. <<<

enum : uint16_t {
  // --- 1 a 19: arranque e tarefas -------------------------------------------
  LOG_ARRANQUE                        = 1,    // valor = razão do reset
  LOG_TAREFA_CRIADA                   = 2,
  LOG_TAREFA_NAO_CRIADA               = 3,

  // --- 20 a 39: configuração, reposição e formatação ------------------------
  //  As duas maneiras de um parâmetro cair para o valor de fábrica ao ler o
  //  ficheiro. Um valor que a tabela recusa fica no ficheiro tal como está e
  //  diz-se em todos os arranques, porque não se resolve sozinho. Uma chave em
  //  falta é um firmware novo a ler um ficheiro antigo: acrescenta-se logo ao
  //  ficheiro, e diz-se uma vez.
  //
  //  Na recusa, zero é uma gravação recusada; negativo é a tabela descritora
  //  com uma entrada doente — -1 a primeira, -2 a segunda.
  //
  //  A formatação e a falha dela saem do armazenamento, que é o dono da flash.
  //  Ficam aqui, junto da reposição, porque é quase sempre ela que as provoca.
  LOG_CONFIGURACAO_DE_FABRICA         = 20,
  LOG_CONFIGURACAO_GRAVADA            = 21,
  LOG_CONFIGURACAO_INCOMPLETA         = 22,   // valor = campos com valor inválido
  LOG_CONFIGURACAO_RECUSADA           = 23,   // valor = 0, ou -(entrada doente + 1)
  LOG_CONFIGURACAO_ACRESCENTADA       = 24,   // valor = chaves acrescentadas ao ficheiro
  LOG_REPOSICAO_PEDIDA                = 25,   // valor = âmbito
  LOG_REPOSICAO_EXECUTADA             = 26,   // valor = âmbito
  LOG_FLASH_FORMATADA                 = 27,
  LOG_FORMATACAO_FALHOU               = 28,

  // --- 40 a 59: rede --------------------------------------------------------
  //  Saem todos da rede.
  //
  //  O "sem credenciais" sai uma vez por arranque: as credenciais só mudam
  //  gravando a configuração, e isso reinicia.
  //
  //  O "nao ligou" sai na primeira tentativa falhada de cada episódio sem
  //  rede — no arranque, ou depois de a rede cair — e só volta a sair depois
  //  de a STA ter ligado. A insistência fica para o "a insistir", de quinze em
  //  quinze minutos. Valor = a razão do último desligar que o Wi-Fi deu nessa
  //  tentativa, nos números do ESP-IDF: 201 rede não encontrada, 202
  //  autenticação falhou, 15 e 204 handshake, que é quase sempre password
  //  errada. 0 = o prazo esgotou sem o Wi-Fi dar razão nenhuma.
  //
  //  O "caiu" leva a mesma razão, a do desligar que derrubou a ligação: 200 é o
  //  sinal do router perdido. 0 = o Wi-Fi ainda não a tinha dado quando a rede
  //  deu pela queda.
  //
  //  O "trocou de ponto" é a sondagem de pontos a mudar a STA para um extensor
  //  melhor. Sai uma linha por troca, e a troca não gera "caiu" nem "ligada".
  //  Valor = |RSSI antes| × 1000 + |RSSI depois|: "86059" é de -86 para
  //  -59 dBm.
  LOG_REDE_LIGADA                     = 40,   // valor = RSSI
  LOG_REDE_CAIU                       = 41,   // valor = razão do Wi-Fi, ou 0
  LOG_AP_NO_AR                        = 42,   // valor = canal
  LOG_REDE_SEM_CREDENCIAIS            = 43,
  LOG_REDE_A_INSISTIR                 = 44,   // valor = minutos sem rede
  LOG_MDNS_FALHOU                     = 45,
  LOG_REDE_NAO_LIGOU                  = 46,   // valor = razão do Wi-Fi, ou 0
  LOG_REDE_TROCOU_DE_PONTO            = 47,   // valor = |RSSI antes| × 1000 + |RSSI depois|

  // --- 60 a 79: a Base ------------------------------------------------------
  LOG_BASE_SEM_RESPOSTA               = 60,
  LOG_BASE_RECUPERADA                 = 61,
  LOG_BASE_ENCONTRADA                 = 62,   // valor = grau × 1000 + último octeto do IP
  LOG_BASE_NAO_ENCONTRADA             = 63,   // valor = grau da escada que falhou

  // --- 80 a 99: o mundo -----------------------------------------------------
  //  O "mundo mudou" é sempre seguido de reinício: o mundo não muda em
  //  execução. Regista-se antes de pedir o reinício e volta a registar-se no
  //  arranque seguinte, pela linha que a reiniciar guarda na RTC.
  LOG_MUNDO_APURADO                   = 80,   // valor = potencia contratada (VA)
  LOG_MUNDO_NAO_APURADO               = 81,   // valor = registo que faltou apurar
  LOG_MUNDO_MUDOU                     = 82,   // valor = mascara do que mudou

  // --- 100 a 119: a ERSE ----------------------------------------------------
  //  Saem todos da erse.
  //
  //  A comparação com o período do contador, só nas transições e só com
  //  leituras bem dentro do quarto de hora. Valor = período da ERSE no ciclo do
  //  contador × 10 + período do contador, pelos números do enum Periodo: "31" é
  //  a ERSE a dizer cheia e o contador vazio. O "volta a bater" leva o mesmo
  //  valor, que aí tem os dois algarismos iguais.
  //
  //  A situação regista-se só na TRANSIÇÃO, incluindo a volta a "pronta". O
  //  valor é a SituacaoDaErse nova (tipos.h): 1 = pronta, o resto diz o que
  //  falta.
  //
  //  A validação da tabela da ERSE, uma vez por arranque, para todas as regiões
  //  e os dois ciclos. Uma discrepância não para nada: o produto segue com o
  //  que tem. Se tudo bater certo sai só o "validada", com valor 0.
  //
  //  Nos números, pelos enums do tipos.h: opção 1 = bi, 2 = tri; região 0 =
  //  continente, 1 = madeira, 2 = açores; ciclo 1 = semanal, 2 = diário.
  //    ramo em falta     opção × 100 + região × 10 + ciclo; "212" é o tri dos
  //                      açores no diário
  //    folha invalida    o mesmo; 0 é o cabeçalho da tabela (versão, hora
  //                      legal, resolução de 15 min) ou o JSON que não se lê
  //    bi diverge do tri (região × 10 + ciclo) × 1000 + primeiro quarto em que
  //                      os vazios não coincidem; o quarto 96 diz que as
  //                      épocas dos dois seguem regras diferentes
  LOG_PERIODO_DO_CONTADOR_DIVERGE     = 100,  // valor = período da ERSE × 10 + contador
  LOG_PERIODO_DO_CONTADOR_VOLTA       = 101,  // valor = período da ERSE × 10 + contador
  LOG_SITUACAO_DA_ERSE_MUDOU          = 102,  // valor = situação nova
  LOG_ERSE_TABELA_VALIDADA            = 103,  // valor = 0
  LOG_ERSE_RAMO_EM_FALTA              = 104,  // valor = opção × 100 + região × 10 + ciclo
  LOG_ERSE_FOLHA_INVALIDA             = 105,  // valor = o mesmo, ou 0 = cabeçalho
  LOG_ERSE_BI_DIVERGE_DO_TRI          = 106,  // valor = (região × 10 + ciclo) × 1000 + quarto

  // --- 120 a 139: a hora ----------------------------------------------------
  //  Saem todos do relogio, e só nas transições.
  //
  //  O UTC é int64_t em todo o produto, e no "hora estabelecida" passa a
  //  int32_t por ser o valor de um log. Cabe até janeiro de 2038; antes disso
  //  este código tem de passar a registar outra coisa — os segundos desde uma
  //  época própria, por exemplo.
  //
  //  O salto vai em milissegundos, com sinal: positivo é o contador adiantado
  //  em relação ao que o Mostrador previa. Cabe em ±24 dias, e um salto maior
  //  do que isso sai cortado no limite — continua a dizer que foi enorme.
  //
  //  A hora não se perde em execução: sem leituras, mantém-se pelo cristal e
  //  deixa só de estar confirmada. O "hora perdida" fica reservado para o dia
  //  em que isso mudar.
  //
  //  O campo do relógio leva valor = deslocamento × 100000 + valor cru, e não
  //  × 1000 como as tramas: o ano tem dois bytes e o cru chega a 65535, que
  //  precisa de cinco dígitos. "500255" é a hora (@5) a chegar como 0xFF;
  //  "65535" sozinho é o ano (@0) a 0xFFFF; "1100255" é o byte de estado (@11)
  //  a 0xFF. Um dia da semana que não bate com a data sai como campo @4.
  //
  //  O "verao diverge da regra" diz que o bit de verão do contador não bate
  //  com a regra da mudança de hora para o UTC lido. Valor = o bit do contador.
  //
  //  O "hora legal mudou" é a mudança de hora feita pelo CONTADOR: uma leitura
  //  aceite com o bit de verão diferente do da leitura aceite anterior. Sai
  //  como EVENTO, que se grava logo. Valor = o desvio novo da hora legal em
  //  relação ao UTC, em minutos, com sinal: 60 é UTC+01:00, -60 é UTC-01:00.
  LOG_HORA_ESTABELECIDA               = 120,  // valor = UTC obtido
  LOG_HORA_SALTOU                     = 121,  // valor = salto em ms, com sinal
  LOG_HORA_PERDIDA                    = 122,  // reservado
  LOG_HORA_CONFIRMADA                 = 123,  // valor = segundos sem confirmação
  LOG_HORA_SEM_CONFIRMACAO            = 124,
  LOG_CAMPO_DO_RELOGIO_INVALIDO       = 125,  // valor = deslocamento × 100000 + cru
  LOG_VERAO_DIVERGE_DA_REGRA          = 126,  // valor = bit de verão do contador
  LOG_HORA_LEGAL_MUDOU                = 127,  // valor = desvio novo em minutos

  // --- 140 a 159: as tramas do contador -------------------------------------
  //  POR TRAMA e não por grandeza: as grandezas de uma trama nascem e morrem
  //  juntas, e uma trama com vinte grandezas daria vinte linhas a dizer o
  //  mesmo. Saem só nas transições.
  //
  //  CADA FALHA DIZ-SE UMA VEZ, PELA CAUSA. A expiração só sai quando nada
  //  mais a explica: com a Base calada (diz-o a base), com o /api/data
  //  recusado (diz-o o "dados da base recusados") ou com a trama já numa falha
  //  registada (diz-o essa falha), não sai. Fica para o caso em que a Base
  //  responde e deixou de ler a trama. O "valor voltou" só sai para uma falha
  //  que saiu.
  //
  //  O VALOR É legível em decimal: trama × 1000 + detalhe. "13002" é a trama
  //  MX_13 com exceção 02; "20061" é a MX_20 a chegar com 61 bytes. Na
  //  sondagem_mundo o número da trama dá lugar ao REGISTO, porque as tramas
  //  dela não são MX: "28002" é o 0x001C com exceção 02.
  //
  //  O detalhe é, por código:
  //    contador em silencio   0
  //    crc errado             0
  //    comprimento errado     os bytes de dados que chegaram
  //    resposta mal formada   o ResultadoDaTrama do tipos.h (3 hexadecimal,
  //                           4 curta, 5 longa, 7 comprimento incoerente,
  //                           8 endereço, 9 função)
  //    excecao modbus         o código da exceção
  //    valor expirou/voltou   0
  //
  //  O SILÊNCIO TEM UMA EXCEÇÃO: quando TODAS as tramas de uma resposta vêm em
  //  silêncio, sai uma linha só com valor 0 — o canal caiu, e uma linha por
  //  trama diria o mesmo oito vezes. O fim desse silêncio sai também numa linha
  //  só: o "valor voltou" com valor 0.
  //
  //  O tradutor destes sete é do codec_mundo e é NEUTRO: o valor sozinho não
  //  diz se veio dele ou da sondagem, e por isso o texto dá as duas leituras —
  //  "MX_28 ou reg 0x001C".
  LOG_CONTADOR_EM_SILENCIO            = 140,  // valor = trama × 1000, ou 0 = todas
  LOG_CRC_ERRADO                      = 141,  // valor = trama × 1000
  LOG_COMPRIMENTO_ERRADO              = 142,  // valor = trama × 1000 + bytes recebidos
  LOG_VALOR_EXPIROU                   = 143,  // valor = trama × 1000
  LOG_VALOR_VOLTOU                    = 144,  // valor = trama × 1000, ou 0 = fim do silêncio de todas
  LOG_RESPOSTA_MAL_FORMADA            = 145,  // valor = trama × 1000 + resultado
  LOG_EXCECAO_MODBUS                  = 146,  // valor = trama × 1000 + código

  // --- 160 a 179: a lista na Base e o /api/data -----------------------------
  //  Saem todos do codec_mundo.
  //
  //  A lista de parâmetros na Base. Regista-se só na TRANSIÇÃO: uma falha que
  //  se repete de 30 em 30 s sai uma vez, e o acerto seguinte diz que passou.
  //
  //  O /api/data da Base sem servir, só nas transições. O valor é o código
  //  HTTP, ou um dos próprios do Mostrador do tipos.h:
  //    -101 a resposta não coube          -102 sem buffer
  //    -104 corpo cortado a meio          -105 corpo parado, tempo esgotado
  //    -106 corpo em pedaços (chunked)    -203 a tarefa base não devolveu
  //    -204 JSON sem o now ou o values    -211 a -215 JSON que não se lê,
  //                                       com a causa do ArduinoJson
  //  Uma Base que nem responde (-1 a -11) ou um pedido que nem se tentou (-100)
  //  não saem aqui: é a base ou a rede que os dizem. O valor 200 é o fim: os
  //  dados voltaram a ser aceites. O -200 já não se usa; num log antigo, é o
  //  JSON que não se lia, sem causa.
  LOG_LISTA_DA_BASE_ACERTADA          = 160,  // valor = entradas removidas + acrescentadas
  LOG_LISTA_DA_BASE_CHEIA             = 161,
  LOG_LISTA_DA_BASE_RECUSADA          = 162,  // valor = codigoDaUltimaFalha
  LOG_TRAMA_DO_CATALOGO_INVALIDA      = 163,  // valor = índice no catálogo
  LOG_DADOS_DA_BASE_RECUSADOS         = 164,  // valor = código, ou 200 = aceites de novo

  // --- 180 a 199: a agregacao_energia ---------------------------------------
  //  O A+ do contador saltou: desceu, o que um totalizador nunca faz, ou subiu
  //  mais do que a potência contratada vezes o limite do fator de importação da
  //  configuração consegue no tempo entre dois registos. É a troca do
  //  contador, ou uma leitura estragada, e a energia entre os dois fica
  //  desconhecida. Valor = o salto em Wh, com sinal; um salto que não caiba
  //  sai no limite do int32_t, e continua a dizer que foi enorme.
  //
  //  O mesmo para o A-, com o limite do fator de exportação da configuração.
  //  Só com exportação.
  //
  //  A reconstrução da energia no arranque: o início diz quantos dias se vão
  //  ler, o fim quantos registos se leram.
  //
  //  O "registos lidos" conta POSIÇÕES, com dados ou sem eles. As duas linhas
  //  seguintes dizem quantas estavam vazias, e saem sempre, mesmo a zero: um
  //  zero diz que não houve buracos, e a falta da linha não diria nada.
  //
  //  Contam TUDO o que se leu: a janela e os dias antes dela, que se leem para
  //  o perfil das lacunas. Quanto falta a cada âmbito não está aqui — é a
  //  energia conhecida de hoje e do mês da fatura.
  //    sem dados      antes do primeiro poste: energia que nunca se conheceu
  //    com lacunas    entre postes: interpoladas ou repartidas. Quantas de
  //                   cada vê-se no estado da tarefa, não aqui
  LOG_TOTALIZADOR_DESCONTINUO         = 180,  // valor = salto do A+ em Wh
  LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO = 181, // valor = salto do A- em Wh
  LOG_RECONSTRUCAO_INICIADA           = 182,  // valor = dias a ler
  LOG_RECONSTRUCAO_CONCLUIDA          = 183,  // valor = registos lidos
  LOG_RECONSTRUCAO_SEM_DADOS          = 184,  // valor = posições antes do primeiro poste
  LOG_RECONSTRUCAO_COM_LACUNAS        = 185,  // valor = registos em falta entre postes

  // --- 200 a 219: a agregacao_eletrica --------------------------------------
  LOG_APARENTE_FORA_DA_GAMA           = 200,  // valor = VA

  // --- 220 a 239: os ficheiros de dados -------------------------------------
  //  Saem todos do armazenamento.
  //
  //  Um MÊS DE UMA FAMÍLIA escreve-se família × 1000000 + AAAAMM, pelos números
  //  da FamiliaDeRegisto do tipos.h: "2202610" é o mono-eletrico de outubro de
  //  2026. O mês é o do UTC, como o nome do ficheiro.
  //
  //  As POSIÇÕES SEM DADOS levam também a família, à mesma escala: família ×
  //  1000000 + posições, e "2000002" são duas posições do mono-eletrico. O
  //  enchimento faz-se dentro de um ficheiro só, portanto nunca passa das
  //  posições de um mês — 44 640 no pior caso, o de minuto —, e as 999 999 que
  //  cabem sobram. O tradutor diz também quanto tempo isso é.
  //
  //  A falha da escrita leva família × 100 + etapa, e o registo recusado
  //  família × 100 + motivo. As etapas e os motivos estão no armazenamento.ino,
  //  junto de quem os regista, e o tradutor dele escreve-os por extenso.
  //
  //  A fila de gravação descarta o registo MAIS ANTIGO quando enche, para que
  //  quem entrega nunca bloqueie. Diz-se só nas transições: o primeiro descarte
  //  de um episódio, e o fim dele com o total perdido.
  LOG_FICHEIRO_CRIADO                 = 220,  // valor = família × 1000000 + AAAAMM
  LOG_POSICOES_SEM_DADOS              = 221,  // valor = família × 1000000 + posições a 0xFF
  LOG_ROTACAO_POR_ESPACO              = 222,  // valor = família × 1000000 + AAAAMM apagado
  LOG_ESCRITA_FALHOU                  = 223,  // valor = família × 100 + etapa
  LOG_REGISTOS_DESCARTADOS            = 224,  // valor = capacidade da fila
  LOG_DESCARTES_TERMINARAM            = 225,  // valor = registos perdidos no episódio
  LOG_FICHEIRO_EXPIRADO               = 226,  // valor = família × 1000000 + AAAAMM apagado
  LOG_REGISTO_RECUSADO                = 227,  // valor = família × 100 + motivo

  // --- 240 a 259: os reinícios ----------------------------------------------
  //  O "reinicio nao anunciado": o aparelho voltou a arrancar SEM que ninguém
  //  tenha pedido — watchdog, pânico, ou um esp_restart() de fora da tarefa
  //  reiniciar. Distingue-se de uma falta de energia porque a marca na memória
  //  RTC sobreviveu — se tivesse faltado a corrente, a marca vinha com lixo e a
  //  assinatura não batia. Valor = razão do reset, tal como o
  //  esp_reset_reason() a devolve.
  //
  //  A "vida do arranque anterior", em segundos. Sem isto sabe-se que reiniciou
  //  e não se sabe se aguentou cinco minutos ou seis horas, que é a diferença
  //  entre uma avaria de arranque e uma coisa que se degrada. Só se regista
  //  quando houve arranque anterior conhecido.
  //
  //  O "reinicio anterior pedido": o arranque anterior acabou num reinício
  //  pedido, e por quem. O "reinicio pedido" desse arranque perdeu-se com o
  //  anel dos logs; este diz o mesmo depois do reinício. Se quem pediu deixou
  //  uma linha, ela sai logo a seguir.
  LOG_REINICIO_PEDIDO                 = 240,  // valor = motivo
  LOG_REINICIO_FORCADO                = 241,
  LOG_REINICIO_NAO_ANUNCIADO          = 242,  // valor = razão do reset
  LOG_VIDA_DO_ARRANQUE_ANTERIOR       = 243,  // valor = segundos
  LOG_REINICIO_ANTERIOR_PEDIDO        = 244,  // valor = motivo

  // --- 260 a 279: a OTA -----------------------------------------------------
  LOG_OTA_RECEBIDA                    = 260,
  LOG_OTA_RECUSADA                    = 261,
  LOG_VERSAO_DECLARADA_BOA            = 262,

  // --- 280 a 299: os próprios logs ------------------------------------------
  //  Saem todos da logs, que é a dona do conteúdo; o armazenamento só lhe
  //  empresta as funções de ficheiro. O número é o do ficheiro, o NNNNNN do
  //  nome.
  //
  //  A falha da gravação sai como AVISO e não como FALHA: uma FALHA pede
  //  gravação imediata, e uma gravação que falha a pedir outra gravação logo a
  //  seguir não acabava.
  //
  //  O "nao gravados" são entradas que saíram do anel antes de chegarem à flash
  //  — mais de cento e vinte e oito antes da montagem, ou com as gravações a
  //  falhar.
  LOG_FICHEIRO_DE_LOGS_CRIADO         = 280,  // valor = número do ficheiro
  LOG_FICHEIRO_DE_LOGS_APAGADO        = 281,  // valor = número do ficheiro
  LOG_GRAVACAO_DOS_LOGS_FALHOU        = 282,  // valor = número do ficheiro
  LOG_LOGS_NAO_GRAVADOS               = 283,  // valor = quantas entradas
  LOG_MENSAGENS_DESCARTADAS           = 284   // valor = quantas
};

//  Todos os códigos ficam abaixo disto. É o tamanho da tabela dos tradutores na
//  logs, indexada pelo próprio código — 1,25 KB de RAM. Um código acima não
//  parte nada: o tradutor dele é recusado e a linha sai só com o número.
//
//  São dezasseis blocos de vinte: os quinze de hoje e um livre para o assunto
//  seguinte. Um assunto novo a seguir a esse sobe isto mais vinte, a 80 B
//  cada um.
static const uint16_t LIMITE_DOS_CODIGOS_DE_LOG = 320;

// --- e os nomes, ao lado dos números ----------------------------------------
//  O número é para a máquina, o nome é para quem lê a consola. Ficam JUNTOS de
//  propósito: duas listas em ficheiros diferentes teriam de bater certo uma com
//  a outra, e mais cedo ou mais tarde não bateriam. Acrescentar um código é
//  acrescentar duas linhas vizinhas, e o compilador não deixa esquecer nenhuma
//  porque estão à vista.
//
//  Sem acentos: isto sai pela porta série.
//
//  Custo: ~2 KB de flash para os nomes todos. Contra 3 MB de partição de
//  aplicação, não é motivo de preocupação nenhuma.
//
//  Um código que não esteja aqui não parte nada — a linha sai com o número.

struct NomeDeCodigoDeLog {
  uint16_t    codigo;
  const char* nome;
};

//  Máximo de 26 caracteres: é a largura da coluna na consola. O mais comprido
//  hoje é "trama do catalogo invalida", com 26 — no limite.
static const NomeDeCodigoDeLog NOMES_DOS_CODIGOS_DE_LOG[] = {
    {LOG_ARRANQUE,                  "arranque"},
    {LOG_TAREFA_CRIADA,             "tarefa criada"},
    {LOG_TAREFA_NAO_CRIADA,         "tarefa nao criada"},

    {LOG_CONFIGURACAO_DE_FABRICA,   "configuracao de fabrica"},
    {LOG_CONFIGURACAO_GRAVADA,      "configuracao gravada"},
    {LOG_CONFIGURACAO_INCOMPLETA,   "configuracao incompleta"},
    {LOG_CONFIGURACAO_RECUSADA,     "configuracao recusada"},
    {LOG_CONFIGURACAO_ACRESCENTADA, "configuracao acrescentada"},
    {LOG_REPOSICAO_PEDIDA,          "reposicao pedida"},
    {LOG_REPOSICAO_EXECUTADA,       "reposicao executada"},
    {LOG_FLASH_FORMATADA,           "flash formatada"},
    {LOG_FORMATACAO_FALHOU,         "formatacao falhou"},

    {LOG_REDE_LIGADA,               "rede ligada"},
    {LOG_REDE_CAIU,                 "rede caiu"},
    {LOG_AP_NO_AR,                  "ap no ar"},
    {LOG_REDE_SEM_CREDENCIAIS,      "rede sem credenciais"},
    {LOG_REDE_A_INSISTIR,           "rede a insistir"},
    {LOG_MDNS_FALHOU,               "mdns falhou"},
    {LOG_REDE_NAO_LIGOU,            "rede nao ligou"},
    {LOG_REDE_TROCOU_DE_PONTO,      "rede trocou de ponto"},

    {LOG_BASE_SEM_RESPOSTA,         "base sem resposta"},
    {LOG_BASE_RECUPERADA,           "base recuperada"},
    {LOG_BASE_ENCONTRADA,           "base encontrada"},
    {LOG_BASE_NAO_ENCONTRADA,       "base nao encontrada"},

    {LOG_MUNDO_APURADO,             "mundo apurado"},
    {LOG_MUNDO_NAO_APURADO,         "mundo nao apurado"},
    {LOG_MUNDO_MUDOU,               "mundo mudou"},

    {LOG_PERIODO_DO_CONTADOR_DIVERGE, "contador diverge da erse"},
    {LOG_PERIODO_DO_CONTADOR_VOLTA, "contador volta a bater"},
    {LOG_SITUACAO_DA_ERSE_MUDOU,    "situacao da erse mudou"},
    {LOG_ERSE_TABELA_VALIDADA,      "tabela erse validada"},
    {LOG_ERSE_RAMO_EM_FALTA,        "ramo da erse em falta"},
    {LOG_ERSE_FOLHA_INVALIDA,       "folha da erse invalida"},
    {LOG_ERSE_BI_DIVERGE_DO_TRI,    "bi diverge do tri"},

    {LOG_HORA_ESTABELECIDA,         "hora estabelecida"},
    {LOG_HORA_SALTOU,               "hora saltou"},
    {LOG_HORA_PERDIDA,              "hora perdida"},
    {LOG_HORA_CONFIRMADA,           "hora confirmada"},
    {LOG_HORA_SEM_CONFIRMACAO,      "hora sem confirmacao"},
    {LOG_CAMPO_DO_RELOGIO_INVALIDO, "campo do relogio invalido"},
    {LOG_VERAO_DIVERGE_DA_REGRA,    "verao diverge da regra"},
    {LOG_HORA_LEGAL_MUDOU,          "hora legal mudou"},

    {LOG_CONTADOR_EM_SILENCIO,      "contador em silencio"},
    {LOG_CRC_ERRADO,                "crc errado"},
    {LOG_COMPRIMENTO_ERRADO,        "comprimento errado"},
    {LOG_VALOR_EXPIROU,             "valor expirou"},
    {LOG_VALOR_VOLTOU,              "valor voltou"},
    {LOG_RESPOSTA_MAL_FORMADA,      "resposta mal formada"},
    {LOG_EXCECAO_MODBUS,            "excecao modbus"},

    {LOG_LISTA_DA_BASE_ACERTADA,    "lista da base acertada"},
    {LOG_LISTA_DA_BASE_CHEIA,       "lista da base cheia"},
    {LOG_LISTA_DA_BASE_RECUSADA,    "lista da base recusada"},
    {LOG_TRAMA_DO_CATALOGO_INVALIDA, "trama do catalogo invalida"},
    {LOG_DADOS_DA_BASE_RECUSADOS,   "dados da base recusados"},

    {LOG_TOTALIZADOR_DESCONTINUO,   "totalizador descontinuo"},
    {LOG_TOTALIZADOR_EXPORTADO_DESCONTINUO, "totalizador A- descontinuo"},
    {LOG_RECONSTRUCAO_INICIADA,     "reconstrucao iniciada"},
    {LOG_RECONSTRUCAO_CONCLUIDA,    "reconstrucao concluida"},
    {LOG_RECONSTRUCAO_SEM_DADOS,    "reconstrucao sem dados"},
    {LOG_RECONSTRUCAO_COM_LACUNAS,  "reconstrucao com lacunas"},

    {LOG_APARENTE_FORA_DA_GAMA,     "aparente fora da gama"},

    {LOG_FICHEIRO_CRIADO,           "ficheiro criado"},
    {LOG_POSICOES_SEM_DADOS,        "posicoes sem dados"},
    {LOG_ROTACAO_POR_ESPACO,        "rotacao por espaco"},
    {LOG_ESCRITA_FALHOU,            "escrita falhou"},
    {LOG_REGISTOS_DESCARTADOS,      "registos descartados"},
    {LOG_DESCARTES_TERMINARAM,      "descartes terminaram"},
    {LOG_FICHEIRO_EXPIRADO,         "ficheiro expirado"},
    {LOG_REGISTO_RECUSADO,          "registo recusado"},

    {LOG_REINICIO_PEDIDO,           "reinicio pedido"},
    {LOG_REINICIO_FORCADO,          "reinicio forcado"},
    {LOG_REINICIO_NAO_ANUNCIADO,    "reinicio nao anunciado"},
    {LOG_VIDA_DO_ARRANQUE_ANTERIOR, "vida do arranque anterior"},
    {LOG_REINICIO_ANTERIOR_PEDIDO,  "reinicio anterior pedido"},

    {LOG_OTA_RECEBIDA,              "ota recebida"},
    {LOG_OTA_RECUSADA,              "ota recusada"},
    {LOG_VERSAO_DECLARADA_BOA,      "versao declarada boa"},

    {LOG_FICHEIRO_DE_LOGS_CRIADO,   "ficheiro de logs criado"},
    {LOG_FICHEIRO_DE_LOGS_APAGADO,  "ficheiro de logs apagado"},
    {LOG_GRAVACAO_DOS_LOGS_FALHOU,  "gravacao dos logs falhou"},
    {LOG_LOGS_NAO_GRAVADOS,         "logs nao gravados"},
    {LOG_MENSAGENS_DESCARTADAS,     "mensagens descartadas"}};

static const uint8_t NUMERO_DE_NOMES_DE_CODIGOS_DE_LOG =
    sizeof(NOMES_DOS_CODIGOS_DE_LOG) / sizeof(NOMES_DOS_CODIGOS_DE_LOG[0]);

// Largura da coluna do nome na linha de log, e da própria linha.
static const uint8_t LARGURA_DO_NOME_DO_CODIGO_DE_LOG = 26;

//  O TAMANHO DO BUFFER de uma duração legível, não a largura com que ela se
//  escreve. A forma é ±dddd:hh:mm:ss.mmm — o sinal mais dezassete caracteres,
//  dezoito ao todo, mais o terminador. O texto escrito ocupa só o que precisa,
//  portanto a folga daqui não acrescenta espaços a linha nenhuma: os logs e a
//  consola ficam exatamente como estavam.
//
//  Vinte e quatro deixa cinco caracteres de margem. Os dias passam a cinco
//  dígitos ao fim de 27 anos ligado, e mesmo aí sobram quatro.
//
//  Quatro dígitos de dias, de largura mínima e não fixa: a base de tempo não dá
//  a volta, e um campo de três dígitos ficava preso nos 049 dias e deixava de
//  dizer a verdade a partir daí.
static const uint8_t LARGURA_DA_DURACAO = 24;

//  A LARGURA COM QUE UMA DURAÇÃO SE ESCREVE, enquanto os dias couberem em
//  quatro dígitos: o sinal e os dezassete de ±dddd:hh:mm:ss.mmm. É por ela que
//  se alinham as colunas onde uma duração aparece.
static const uint8_t LARGURA_ESCRITA_DA_DURACAO = 18;

static_assert(LARGURA_DA_DURACAO > LARGURA_ESCRITA_DA_DURACAO,
              "a duracao escrita nao cabe no buffer LARGURA_DA_DURACAO");

//  A LARGURA DE UMA HORA LEGAL EM ISO, com o desvio: "2026-10-25T01:30:00+00:00".
//  É a forma da relogioFormatarIsoLegal, e é por ela que se alinham as colunas
//  onde uma hora aparece — os logs, o valor das grandezas na consola.
static const uint8_t LARGURA_DA_HORA_LEGAL = 25;

//  OS TEMPOS DE UMA LINHA DE LOG: "[" + a hora legal + "] [" + a duração + "]".
//  É a largura que a logs escreve, e a coluna que a consola tem de lhe dar.
static const uint8_t LARGURA_DOS_TEMPOS_DO_LOG =
    1 + LARGURA_DA_HORA_LEGAL + 3 + LARGURA_ESCRITA_DA_DURACAO + 1;

//  OS BUFFERS DE UMA LINHA DE LOG, que quem a pede entrega à
//  logsFormatarMensagem. A logs escreve neles e quem pede guarda-os; a medida é
//  uma só, e por isso vive aqui e não em nenhum dos dois.
//
//    tempos   a largura de cima, mais o terminador, mais margem para os dias da
//             duração crescerem.
//    texto    o nível, o nome, o valor cru, o valor traduzido e as repetições.
//             A tradução pode passar dos 36 caracteres da coluna, e cabe.
//
//  Um buffer mais curto não rebenta nada: a linha sai cortada no fim.
static const uint8_t TAMANHO_DOS_TEMPOS_DO_LOG = LARGURA_DOS_TEMPOS_DO_LOG + 8;
static const uint8_t TAMANHO_DO_TEXTO_DO_LOG   = 128;

// ============================================================================
//  5. Ficheiros de dados
// ============================================================================
//  O ficheiro explica-se sem o nome: o cabeçalho de 20 B leva assinatura,
//  versão, tipo, t0, intervalo e tamanho do registo.
//
//  O nome é "/" + prefixo + "-AAAA-MM.bin", com o mês do UTC. Um ficheiro
//  cujo cabeçalho não bate fica de lado com ".quarentena" acrescentado ao
//  nome, e morre com o mês dele. Uma gravação atómica escreve primeiro em
//  nome + ".tmp" e troca no fim.
//
//  Quem lê registos não precisa de saber nada disto: pede-os ao armazenamento
//  pela família e pelo UTC.

#define PREFIXO_ENERGIA           "energia"
#define PREFIXO_TRI_ENERGIA       "tri-energia"
#define PREFIXO_MONO_ELETRICO     "mono-eletrico"
#define PREFIXO_TRI_ELETRICO      "tri-eletrico"
#define PREFIXO_MONO_EXTREMOS     "mono-extremos"
#define PREFIXO_TRI_EXTREMOS      "tri-extremos"

//  Os logs não são mensais: são NUMERADOS, "/" + prefixo + "-NNNNNN.bin", com
//  o número sempre a crescer. Rodam por tamanho e não pelo calendário, porque
//  sem hora não há mês. O formato está no logs.ino, que é o dono deles.
#define PREFIXO_LOGS              "logs"

#define FICHEIRO_DE_CONFIGURACAO  "/configuracao.json"
#define FICHEIRO_DE_VERSOES_OTA   "/versoes-ota.bin"

// NÃO HÁ FICHEIRO DE FÁBRICA. Os valores de fábrica são código, tal como os
// tarifários: um ficheiro de fábrica que faltasse ou se corrompesse deixaria o
// sistema sem último recurso, e a promessa é que quem lê recebe SEMPRE valor
// válido. Reset de fábrica = apagar o ficheiro do utilizador.

// ============================================================================
//  6. Parâmetros de configuração — NÃO ESTÃO AQUI
// ============================================================================
//  As chaves do ficheiro de configuração vivem na TABELA DESCRITORA, dentro do
//  configuracao.ino. Não estão neste ficheiro por decisão, e a decisão tem
//  motivo: um nome só se separa do comportamento quando é usado em mais do que
//  um sítio — é o caso das rotas e das grandezas. As chaves da configuração são
//  usadas num sítio só, e nesse sítio o nome, o tipo, os limites, o valor de
//  fábrica e o destino no EstadoConfiguracao estão TODOS na mesma linha.
//  Separá-los aqui não daria nada e criaria duas listas para manter de acordo.
//
//  Para saber que parâmetros existem: abrir o configuracao.ino na tabela
//  CONFIGURACAO_PARAMETROS. É a única fonte — dela saem a leitura, a validação,
//  a gravação, o que a rota /api/config serve e o formulário que a página
//  desenha.
