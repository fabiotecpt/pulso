// ============================================================================
//  codec_mundo.ino — Onde os bytes deixam de ser bytes
//
//  PAPEL
//    Detém a definição de TODOS os mundos: as tramas Modbus, os parâmetros e
//    as regras de descodificação de cada um. Lê o estado_mundo para saber em
//    qual está.
//
//    Detém também A SEMÂNTICA DO CONTRATO — que rota serve para quê e que
//    forma tem cada resposta —, usando os nomes de rota do vocabulario.h.
//    A tarefa base transporta e não sabe o que isto é.
//
//    É o primeiro ponto do sistema onde os dados deixam de ser bytes e passam
//    a ser grandezas. DAQUI PARA A FRENTE NINGUÉM VÊ MODBUS.
//
//  ESCREVE   estado_codec_mundo
//  LÊ        estado_mundo, e o estado_rede para saber se há para onde perguntar
//  CHAMA     base
//
//  ---------------------------------------------------------------------------
//  ATENÇÃO AOS IDENTIFICADORES DO CONTRATO
//  ---------------------------------------------------------------------------
//  As chaves do contrato são FORMATO DE FIO e vivem só aqui:
//
//    GET  /api/parameters   version  parameters[] com  name  frame
//                                                       interval_ms  expiry_ms
//    POST /api/parameters   o mesmo, mais  action  (upsert | remove; set nunca)
//    GET  /api/data         version  now  values[] com  name  frame  response  at
//    erro                   error  message  index
//
//  Em inglês e por extenso, e o interval_ms e o expiry_ms estão em
//  MILISSEGUNDOS. Cá dentro os nomes são portugueses e descritivos, e a
//  conversão faz-se neste ficheiro e em mais nenhum.
//
//  O name é a chave de tudo, e compara-se exato, carácter a carácter. A frame
//  compara-se pelos BYTES, nunca pela string. Ambas as regras são do contrato.
//
//  ---------------------------------------------------------------------------
//  TRÊS TRABALHOS
//  ---------------------------------------------------------------------------
//  CODIFICAÇÃO  garante que a Base lê o que o mundo precisa. É a reconciliação
//               do contrato, e está escrita mais abaixo.
//
//  DESCODIFICAÇÃO  pede o /api/data, valida cada resposta, distingue exceção
//               Modbus de resposta boa, descodifica para as grandezas e
//               faz as junções. Atualiza o estado_codec_mundo.
//
//               response a null é SILÊNCIO; response com 84 é o contador a
//               RECUSAR. São coisas diferentes e o contrato foi feito para as
//               distinguir. Nenhuma das duas renova a validade, nem uma
//               resposta com CRC errado: só uma resposta válida o faz.
//
//               O que falhou diz-se no log com a causa — silêncio, CRC,
//               comprimento, trama mal formada ou exceção, cada uma com o seu
//               código —, e só nas transições. O silêncio de todas as tramas
//               de uma resposta sai numa linha só, e o fim dele também.
//
//               Um /api/data que a Base devolve sem servir — código diferente
//               de 200, JSON que não se lê — diz-se também, numa linha só e só
//               nas transições. Uma Base que nem responde não se diz aqui: é a
//               base que o regista.
//
//               O RELÓGIO PARTE-SE E NÃO SE JULGA: uma trama válida com doze
//               bytes é uma leitura, mesmo com campos a 0xFF. Quem decide se a
//               hora serve é o relogio, que diz no log que campo falhou.
//
//  EXPIRAÇÃO    corre com cadência suficiente para esvaziar valores expirados
//               MESMO QUANDO NÃO CHEGA NADA DE NOVO. Se a Base cair ou o
//               contador emudecer, é ele que apaga o que apodreceu — ninguém
//               mais o fará. Um valor morre quando a idade da última resposta
//               válida da sua trama passa do expiry_ms dela.
//               A validade NUNCA é publicada; o que sai é valor ou vazio.
//
//               UMA EXPIRAÇÃO SÓ VAI AO LOG QUANDO MAIS NADA A EXPLICA. Com a
//               Base calada, com o /api/data recusado, ou com a trama já numa
//               falha registada, a expiração é só a consequência de uma causa
//               que já está no log, e repeti-la trama a trama enchia o anel.
//               Diz-se só com o canal bom e a última resposta da trama válida:
//               é a Base a deixar de a ler, e isso mais ninguém conta. O
//               "valor voltou" segue a mesma regra: só sai para uma falha que
//               saiu.
//
//  ---------------------------------------------------------------------------
//  AS GRANDEZAS
//  ---------------------------------------------------------------------------
//  Uma tabela só, a CODEC_GRANDEZAS, com todas as grandezas de todos os
//  mundos. A posição na tabela É a posição no vetor do estado_codec_mundo, e
//  não muda de arranque para arranque. A tabela não sabe nada de mundos:
//  quando o mundo fica conhecido, cada trama da lista dele marca as grandezas
//  que traz, e as derivadas desse mundo marcam-se a seguir.
//
//  PRIMÁRIAS e DERIVADAS não se misturam — a regra está no vocabulario.h. As
//  primárias são o que o contador disse, em cru, e ninguém as reescreve.
//
//  O QUE SE MOSTRA É O QUE O CONTADOR LEU. As únicas derivadas são as junções
//  do catálogo de comandos: o P, com sinal, juntando o P+ e o P-; e o S, que
//  soma o S+ e o S- na V1 e é V x I na V0. Não há correções nem cálculos
//  intermédios: a corrente e o fator de potência leem-se. As derivadas
//  recalculam-se a cada ciclo, depois da expiração, para ficarem vazias logo
//  que um dos pais morra.
//
//  ---------------------------------------------------------------------------
//  A RECONCILIAÇÃO
//  ---------------------------------------------------------------------------
//  O Mostrador define o que precisa; a Base guarda e lê. A lista da Base é
//  PARTILHADA com terceiros (Home Assistant, por exemplo), e por isso:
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
//    5. cada 200 traz a lista resultante, e confere-se outra vez contra a
//       desejada. Só com ela certa a lista fica ACERTADA.
//
//  Quando se reconcilia — e só então:
//    - a primeira vez que há mundo apurado, uma em cada arranque. O mundo não
//      muda em execução: se o contador mudar, a sondagem_mundo despublica o
//      retrato — e aqui tudo para — e reinicia o produto. A lista acerta-se
//      no arranque seguinte, com o mundo novo;
//    - quando a descodificação der pela falta de uma entrada no /api/data, ou
//      por uma entrada nossa com a frame mudada.
//  NUNCA por temporizador, nunca por precaução, nunca por reinício da Base:
//  ela persistiu a lista e retoma-a sozinha.
//
//  Uma reconciliação que falhe volta a tentar-se: 30 s depois de uma falha
//  comum, 5 min depois de too_many_parameters — entretanto o utilizador pode
//  ter libertado entradas. A situação vai no estado_codec_mundo, que é onde o
//  ecrã a lê.
// ============================================================================

#include "tipos.h"
#include <esp_heap_caps.h>

static TaskHandle_t codecHandle = nullptr;

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoCodecMundo> codecEstado;

void codecMundoLer(EstadoCodecMundo& destino) { codecEstado.ler(destino); }

static void codecMundoPublicar(const EstadoCodecMundo& novo) {
  codecEstado.publicar(novo);
}

// Atalho para quem só quer uma grandeza. Falso se não existir neste mundo ou
// se não tiver valor. O instante é o da leitura, em agoraEmMs(); quem quiser o
// UTC pede-o ao relogio com relogioUtcDe().
//
// O instante PODE SER NEGATIVO: uma leitura que a Base fez antes de o Mostrador
// arrancar. Como todo o tempo do produto é int64_t, as contas com ele dão certo
// sem cuidado nenhum — a nota está no tipos.h, junto do agoraEmMs().
//
// Copia só a grandeza pedida, e não o estado inteiro: são ~1,3 KB que de outro
// modo aterravam na pilha de quem pergunta.
bool codecMundoObter(uint16_t identificador, int64_t& valor, int64_t& instanteEmMs) {
  bool    encontrado = false;
  int64_t v          = 0;
  int64_t i          = 0;
  codecEstado.consultar([&](const EstadoCodecMundo& estado) {
    for (uint8_t p = 0; p < estado.numeroDeGrandezas; p++) {
      const GrandezaDoCodec& g = estado.grandezas[p];
      if (g.identificador != identificador) continue;
      if (g.existeNoMundo && g.instanteEmMs != 0) {
        v          = g.valor;
        i          = g.instanteEmMs;
        encontrado = true;
      }
      return;
    }
  });
  if (!encontrado) return false;
  valor        = v;
  instanteEmMs = i;
  return true;
}

// A leitura do relógio do contador, CRUA. Falso se não houver nenhuma — nunca
// lida, ou expirada. Também copia só o que pede.
//
// É para o relogio, e mais ninguém a usa para saber horas: quem quer horas
// pede-as ao relogio. Os campos vêm como o contador os mandou, incluindo os
// "não especificados" — validar é do relogio.
bool codecMundoObterRelogio(LeituraDoRelogio& destino) {
  LeituraDoRelogio copia = {};
  codecEstado.consultar(
      [&](const EstadoCodecMundo& estado) { copia = estado.relogio; });
  destino = copia;
  return copia.instanteEmMs != 0;
}

// ---------------------------------------------------------------------------
//  As grandezas — uma tabela só
// ---------------------------------------------------------------------------
//  A posição aqui é a posição no vetor publicado. Cada linha junta o
//  identificador, que é o endereço do registo e com que o resto do código
//  trabalha, ao descritor de campo, que é o que se mostra: a chave, sem
//  acentos, que sai pela série e pela API; o rótulo, com acentos, para a
//  página e para o ecrã; as marcas; e a escala.
//
//  As parcelas das junções — P+, P-, S+ e S- — vão só para a API: a página
//  não oferece para o ecrã o mesmo número por duas vias. Continuam a mostrar-
//  -se para quem as queira em cru.
//
//  A escala vive aqui, ao lado do nome, e em mais sítio nenhum: o valor
//  publicado é um inteiro, e as casas dizem onde fica a vírgula. Quem mostra
//  divide por 10^casas e acrescenta a unidade. Tudo é número, menos o período
//  do contador, que é um código.
//
//  O período do contador é o registo a que o catálogo de comandos chama
//  "tarifa ativa". O nome daqui é o mais correto, e fica.
//
//  A estrutura vive aqui e não no tipos.h: nenhuma função a recebe na
//  assinatura.
struct CodecGrandeza {
  uint16_t         identificador;
  DescritorDeCampo campo;
};

static constexpr CodecGrandeza CODEC_GRANDEZAS[] = {
    // --- primárias ---------------------------------------------------------
    {GRANDEZA_PERIODO_CONTADOR,            {"periodo contador",       "Período do contador",                MOSTRAR_NA_API_E_NO_ECRA, FORMA_CODIGO, 0, ""  }},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA,     {"energia importada",      "Energia importada",                  MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "Wh"}},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA,     {"energia exportada",      "Energia exportada",                  MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "Wh"}},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L1,  {"energia importada l1",   "Energia importada (L1)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "Wh"}},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L2,  {"energia importada l2",   "Energia importada (L2)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "Wh"}},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L3,  {"energia importada l3",   "Energia importada (L3)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "Wh"}},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L1,  {"energia exportada l1",   "Energia exportada (L1)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "Wh"}},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L2,  {"energia exportada l2",   "Energia exportada (L2)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "Wh"}},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L3,  {"energia exportada l3",   "Energia exportada (L3)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "Wh"}},
    {GRANDEZA_TENSAO_L1,                   {"tensao l1",              "Tensão (L1)",                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "V" }},
    {GRANDEZA_CORRENTE_L1,                 {"corrente l1",            "Corrente (L1)",                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "A" }},
    {GRANDEZA_TENSAO_L2,                   {"tensao l2",              "Tensão (L2)",                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "V" }},
    {GRANDEZA_CORRENTE_L2,                 {"corrente l2",            "Corrente (L2)",                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "A" }},
    {GRANDEZA_TENSAO_L3,                   {"tensao l3",              "Tensão (L3)",                        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "V" }},
    {GRANDEZA_CORRENTE_L3,                 {"corrente l3",            "Corrente (L3)",                      MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "A" }},
    {GRANDEZA_CORRENTE_SOMA,               {"corrente soma",          "Corrente (soma das fases)",          MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "A" }},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L1, {"potencia importada l1",  "Potência importada (L1)",            MOSTRAR_NA_API,           FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L1, {"potencia exportada l1",  "Potência exportada (L1)",            MOSTRAR_NA_API,           FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L2, {"potencia importada l2",  "Potência importada (L2)",            MOSTRAR_NA_API,           FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L2, {"potencia exportada l2",  "Potência exportada (L2)",            MOSTRAR_NA_API,           FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L3, {"potencia importada l3",  "Potência importada (L3)",            MOSTRAR_NA_API,           FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L3, {"potencia exportada l3",  "Potência exportada (L3)",            MOSTRAR_NA_API,           FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA,    {"potencia importada",     "Potência importada",                 MOSTRAR_NA_API,           FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA,    {"potencia exportada",     "Potência exportada",                 MOSTRAR_NA_API,           FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_FATOR_DE_POTENCIA,           {"fator de potencia",      "Fator de potência",                  MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, ""  }},
    {GRANDEZA_FATOR_DE_POTENCIA_L1,        {"fator de potencia l1",   "Fator de potência (L1)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, ""  }},
    {GRANDEZA_FATOR_DE_POTENCIA_L2,        {"fator de potencia l2",   "Fator de potência (L2)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, ""  }},
    {GRANDEZA_FATOR_DE_POTENCIA_L3,        {"fator de potencia l3",   "Fator de potência (L3)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 3, ""  }},
    {GRANDEZA_FREQUENCIA,                  {"frequencia",             "Frequência",                         MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "Hz"}},
    {GRANDEZA_APARENTE_IMPORTADA_L1,       {"aparente importada l1",  "Potência aparente importada (L1)",   MOSTRAR_NA_API,           FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_APARENTE_EXPORTADA_L1,       {"aparente exportada l1",  "Potência aparente exportada (L1)",   MOSTRAR_NA_API,           FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_APARENTE_IMPORTADA_L2,       {"aparente importada l2",  "Potência aparente importada (L2)",   MOSTRAR_NA_API,           FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_APARENTE_EXPORTADA_L2,       {"aparente exportada l2",  "Potência aparente exportada (L2)",   MOSTRAR_NA_API,           FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_APARENTE_IMPORTADA_L3,       {"aparente importada l3",  "Potência aparente importada (L3)",   MOSTRAR_NA_API,           FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_APARENTE_EXPORTADA_L3,       {"aparente exportada l3",  "Potência aparente exportada (L3)",   MOSTRAR_NA_API,           FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_APARENTE_IMPORTADA,          {"aparente importada",     "Potência aparente importada",        MOSTRAR_NA_API,           FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_APARENTE_EXPORTADA,          {"aparente exportada",     "Potência aparente exportada",        MOSTRAR_NA_API,           FORMA_NUMERO, 0, "VA"}},

    // --- derivadas: as junções ---------------------------------------------
    {GRANDEZA_DERIVADA_POTENCIA_ATIVA,     {"potencia ativa",         "Potência ativa",                     MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_DERIVADA_POTENCIA_ATIVA_L1,  {"potencia ativa l1",      "Potência ativa (L1)",                MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_DERIVADA_POTENCIA_ATIVA_L2,  {"potencia ativa l2",      "Potência ativa (L2)",                MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_DERIVADA_POTENCIA_ATIVA_L3,  {"potencia ativa l3",      "Potência ativa (L3)",                MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "W" }},
    {GRANDEZA_DERIVADA_APARENTE,           {"aparente",               "Potência aparente",                  MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_DERIVADA_APARENTE_L1,        {"aparente l1",            "Potência aparente (L1)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_DERIVADA_APARENTE_L2,        {"aparente l2",            "Potência aparente (L2)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "VA"}},
    {GRANDEZA_DERIVADA_APARENTE_L3,        {"aparente l3",            "Potência aparente (L3)",             MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "VA"}}};

static const uint8_t CODEC_NUMERO_DE_GRANDEZAS =
    sizeof(CODEC_GRANDEZAS) / sizeof(CODEC_GRANDEZAS[0]);

static_assert(sizeof(CODEC_GRANDEZAS) / sizeof(CODEC_GRANDEZAS[0]) <=
                  NUMERO_MAXIMO_DE_GRANDEZAS,
              "a tabela das grandezas nao cabe no estado do codec_mundo: subir "
              "o NUMERO_MAXIMO_DE_GRANDEZAS no vocabulario.h");

//  O nomesCabem do tipos.h só conhece tabelas de DescritorDeCampo; esta tem o
//  descritor dentro de cada linha, e confere-se aqui.
//
//  As conferências deste ficheiro são lambdas, e não funções: o IDE gera um
//  protótipo para cada função, no topo, onde a CodecGrandeza ainda não existe.
static_assert(
    [] {
      for (const CodecGrandeza& g : CODEC_GRANDEZAS) {
        if (comprimentoDoNome(g.campo.chave) > LARGURA_DO_NOME) return false;
      }
      return true;
    }(),
    "uma chave do codec_mundo passa do LARGURA_DO_NOME (vocabulario.h)");

//  Posição de um identificador na tabela, ou -1.
static int16_t codecPosicaoDaGrandeza(uint16_t identificador) {
  for (uint8_t p = 0; p < CODEC_NUMERO_DE_GRANDEZAS; p++) {
    if (CODEC_GRANDEZAS[p].identificador == identificador) return (int16_t)p;
  }
  return -1;
}

// ---------------------------------------------------------------------------
//  Constantes do contrato e da reconciliação
// ---------------------------------------------------------------------------

static const int32_t  CODEC_VERSAO_DO_CONTRATO = 1;

//  Teto da lista da Base, imposto pelo contrato. Dimensiona tudo o que tem de caber
//  uma lista inteira — incluindo o pior remove possível, que são 30 entradas
//  MX que o mundo não usa.
static const uint8_t  CODEC_MAXIMO_DA_LISTA_DA_BASE = 30;

//  Limites de cada entrada, impostos pelo contrato.
static const uint8_t  CODEC_COMPRIMENTO_MAXIMO_DO_NOME   = 8;
static const uint8_t  CODEC_BYTES_MINIMOS_DA_TRAMA       = 4;
static const uint8_t  CODEC_BYTES_MAXIMOS_DA_TRAMA       = 20;
static const int64_t  CODEC_INTERVALO_MINIMO_MS          = 500LL;
static const int64_t  CODEC_VALIDADE_MAXIMA_MS           = 0xFFFFFFFFLL;   // 32 bits sem sinal

//  As duas cadências e as duas validades, tal como o catálogo de comandos as
//  define. A lenta é só a do relógio.
static const int64_t  CODEC_INTERVALO_LENTO_MS  = 60000LL;
static const int64_t  CODEC_INTERVALO_RAPIDO_MS = 10000LL;
static const int64_t  CODEC_VALIDADE_LENTA_MS   = 180000LL;
static const int64_t  CODEC_VALIDADE_RAPIDA_MS  = 30000LL;

//  Pausas antes de voltar a tentar.
static const int64_t  CODEC_PAUSA_DEPOIS_DE_FALHA_MS = 30000LL;
static const int64_t  CODEC_PAUSA_COM_BASE_CHEIA_MS  = 300000LL;

//  Rede de segurança: a tarefa base responde sempre, mesmo com erro, dentro do
//  seu próprio limite. Isto só apanha o caso de ela não o fazer.
static const int64_t  CODEC_PRAZO_DO_PEDIDO_MS = 15000LL;

//  A cadência da tarefa: com um pedido em voo colhe-se mais depressa; parada,
//  basta meio segundo.
static const int64_t  CODEC_CADENCIA_COM_PEDIDO_MS = 50LL;
static const int64_t  CODEC_CADENCIA_PARADA_MS     = 500LL;

//  O corpo de um POST. ~120 B por entrada no pior caso (trama de 20 bytes),
//  vezes as 30 do teto, dá ~3,7 KB. Quatro chegam para qualquer mundo,
//  trifásico incluído, e para o pior remove.
static const size_t   CODEC_CAPACIDADE_DO_CORPO = 4096;

// ---------------------------------------------------------------------------
//  Catálogo — todas as tramas de todos os mundos
// ---------------------------------------------------------------------------
//  A TRAMA É A IDENTIDADE, não a grandeza: uma grandeza não chega sempre no
//  mesmo formato — a mesma tensão vem sozinha num mundo e no meio de sete
//  valores noutro. Por isso cada entrada leva os seus CAMPOS: onde começa cada
//  grandeza nos dados da resposta, e com quantos bytes. Tudo o que se sabe
//  sobre uma trama fica junto dela.
//
//  Ou preenche TODOS os seus destinos, ou não toca em nenhum: um valor antigo
//  ao lado de um novo não é detetável por quem consome. Os números são todos
//  sem sinal e em big-endian, e as primárias guardam-se em cru, na escala do
//  registo — não há conversões a fazer.
//
//  O relógio é a exceção: não vai para o vetor, vai para o campo próprio, e
//  tem descodificação à parte. Não tem campos na tabela.
//
//  O name e a frame são um-para-um em todos os mundos e nas duas versões HAN
//  (catálogo de comandos): por isso o catálogo é UM só, e cada mundo diz que
//  entradas usa. A posição na tabela é o número do name menos um, e isso
//  confere-se no arranque — tal como o CRC de cada trama e os campos.
//
//  Estas estruturas vivem aqui e não no tipos.h. Por isso NENHUMA função as
//  recebe na assinatura — o protótipo que o IDE gera não as veria: passa-se o
//  índice no catálogo, como uint8_t.

struct CodecCampo {
  uint16_t identificador;   // a grandeza que este pedaço preenche
  uint8_t  deslocamento;    // byte dos dados onde começa
  uint8_t  tamanho;         // 1, 2 ou 4 bytes
};

struct DescritorDeParametro {
  const char*       etiqueta;        // vai no campo name
  const char*       trama;           // vai no campo frame: completa, CRC incluído
  const CodecCampo* campos;          // nullptr no relógio
  uint8_t           numeroDeCampos;
  uint8_t           bytesDeDados;    // o que a resposta TEM de trazer
  int64_t           intervaloEmMs;   // vai no campo interval_ms. MILISSEGUNDOS.
  int64_t           validadeEmMs;    // vai no campo expiry_ms. MILISSEGUNDOS.
};

#define CODEC_TAMANHO(lista) ((uint8_t)(sizeof(lista) / sizeof(lista[0])))
#define CODEC_CAMPOS(lista)  lista, CODEC_TAMANHO(lista)

//  Índices no catálogo. Constantes e não enum, pela mesma razão dos protótipos.
static const uint8_t CODEC_MX_01 = 0;    // relógio
static const uint8_t CODEC_MX_02 = 1;    // período do contador
static const uint8_t CODEC_MX_03 = 2;    // A+ agregado
static const uint8_t CODEC_MX_04 = 3;    // A+ e A- agregados
static const uint8_t CODEC_MX_05 = 4;    // A+ L1, L2, L3
static const uint8_t CODEC_MX_06 = 5;    // A+ e A- das três fases
static const uint8_t CODEC_MX_07 = 6;    // V e I L1
static const uint8_t CODEC_MX_08 = 7;    // V e I das três fases, I soma, P+ L1
static const uint8_t CODEC_MX_09 = 8;    // a trama grande do trifásico
static const uint8_t CODEC_MX_10 = 9;    // P+ L2
static const uint8_t CODEC_MX_11 = 10;   // P+ L3
static const uint8_t CODEC_MX_12 = 11;   // P+ agregado
static const uint8_t CODEC_MX_13 = 12;   // P+, P- e FP agregados
static const uint8_t CODEC_MX_14 = 13;   // FP agregado
static const uint8_t CODEC_MX_15 = 14;   // FP agregado e das três fases, frequência
static const uint8_t CODEC_MX_16 = 15;   // frequência
static const uint8_t CODEC_MX_17 = 16;   // S+ L1 (V1)
static const uint8_t CODEC_MX_18 = 17;   // S+ L2 (V1)
static const uint8_t CODEC_MX_19 = 18;   // S+ L3 (V1)
static const uint8_t CODEC_MX_20 = 19;   // a trama do S do trifásico (V1)
static const uint8_t CODEC_MX_21 = 20;   // S+ agregado (V1)
static const uint8_t CODEC_MX_22 = 21;   // S+ e S- agregados (V1)

//  O relógio: doze bytes, com a data e a hora legais e o byte de estado.
static const uint8_t CODEC_BYTES_DO_RELOGIO = 12;

// --- os campos de cada trama ------------------------------------------------
//  Os deslocamentos são os do catálogo de comandos, trama a trama.

//  O registo do período do contador tem dois bytes, e só o primeiro interessa:
//  o segundo vem a zero.
static const CodecCampo CODEC_CAMPOS_MX_02[] = {
    {GRANDEZA_PERIODO_CONTADOR, 0, 1}};

static const CodecCampo CODEC_CAMPOS_MX_03[] = {
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA, 0, 4}};

static const CodecCampo CODEC_CAMPOS_MX_04[] = {
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA, 0, 4},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA, 4, 4}};

static const CodecCampo CODEC_CAMPOS_MX_05[] = {
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L1, 0, 4},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L2, 4, 4},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L3, 8, 4}};

static const CodecCampo CODEC_CAMPOS_MX_06[] = {
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L1,  0, 4},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L2,  4, 4},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L3,  8, 4},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L1, 12, 4},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L2, 16, 4},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA_L3, 20, 4}};

static const CodecCampo CODEC_CAMPOS_MX_07[] = {
    {GRANDEZA_TENSAO_L1,   0, 2},
    {GRANDEZA_CORRENTE_L1, 2, 2}};

//  Sete de dois bytes e um de quatro: 18 bytes de dados. Acaba antes do P- L1,
//  que não existe sem exportação.
static const CodecCampo CODEC_CAMPOS_MX_08[] = {
    {GRANDEZA_TENSAO_L1,                    0, 2},
    {GRANDEZA_CORRENTE_L1,                  2, 2},
    {GRANDEZA_TENSAO_L2,                    4, 2},
    {GRANDEZA_CORRENTE_L2,                  6, 2},
    {GRANDEZA_TENSAO_L3,                    8, 2},
    {GRANDEZA_CORRENTE_L3,                 10, 2},
    {GRANDEZA_CORRENTE_SOMA,               12, 2},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L1, 14, 4}};

//  A trama grande: sete de dois, oito de quatro, cinco de dois — 56 bytes, e
//  todas as grandezas instantâneas do mesmo instante.
static const CodecCampo CODEC_CAMPOS_MX_09[] = {
    {GRANDEZA_TENSAO_L1,                    0, 2},
    {GRANDEZA_CORRENTE_L1,                  2, 2},
    {GRANDEZA_TENSAO_L2,                    4, 2},
    {GRANDEZA_CORRENTE_L2,                  6, 2},
    {GRANDEZA_TENSAO_L3,                    8, 2},
    {GRANDEZA_CORRENTE_L3,                 10, 2},
    {GRANDEZA_CORRENTE_SOMA,               12, 2},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L1, 14, 4},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L1, 18, 4},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L2, 22, 4},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L2, 26, 4},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L3, 30, 4},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L3, 34, 4},
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA,    38, 4},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA,    42, 4},
    {GRANDEZA_FATOR_DE_POTENCIA,           46, 2},
    {GRANDEZA_FATOR_DE_POTENCIA_L1,        48, 2},
    {GRANDEZA_FATOR_DE_POTENCIA_L2,        50, 2},
    {GRANDEZA_FATOR_DE_POTENCIA_L3,        52, 2},
    {GRANDEZA_FREQUENCIA,                  54, 2}};

static const CodecCampo CODEC_CAMPOS_MX_10[] = {
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L2, 0, 4}};

static const CodecCampo CODEC_CAMPOS_MX_11[] = {
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L3, 0, 4}};

static const CodecCampo CODEC_CAMPOS_MX_12[] = {
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA, 0, 4}};

//  Quatro, quatro e dois: 10 bytes de dados.
static const CodecCampo CODEC_CAMPOS_MX_13[] = {
    {GRANDEZA_POTENCIA_ATIVA_IMPORTADA, 0, 4},
    {GRANDEZA_POTENCIA_ATIVA_EXPORTADA, 4, 4},
    {GRANDEZA_FATOR_DE_POTENCIA,        8, 2}};

static const CodecCampo CODEC_CAMPOS_MX_14[] = {
    {GRANDEZA_FATOR_DE_POTENCIA, 0, 2}};

//  Cinco de dois: 10 bytes de dados. Só no trifásico: no monofásico os FP das
//  fases não existem, e a trama inteira daria exceção.
static const CodecCampo CODEC_CAMPOS_MX_15[] = {
    {GRANDEZA_FATOR_DE_POTENCIA,    0, 2},
    {GRANDEZA_FATOR_DE_POTENCIA_L1, 2, 2},
    {GRANDEZA_FATOR_DE_POTENCIA_L2, 4, 2},
    {GRANDEZA_FATOR_DE_POTENCIA_L3, 6, 2},
    {GRANDEZA_FREQUENCIA,           8, 2}};

static const CodecCampo CODEC_CAMPOS_MX_16[] = {
    {GRANDEZA_FREQUENCIA, 0, 2}};

static const CodecCampo CODEC_CAMPOS_MX_17[] = {
    {GRANDEZA_APARENTE_IMPORTADA_L1, 0, 4}};

static const CodecCampo CODEC_CAMPOS_MX_18[] = {
    {GRANDEZA_APARENTE_IMPORTADA_L2, 0, 4}};

static const CodecCampo CODEC_CAMPOS_MX_19[] = {
    {GRANDEZA_APARENTE_IMPORTADA_L3, 0, 4}};

//  Oito de quatro: 32 bytes de dados, as fases e o agregado.
static const CodecCampo CODEC_CAMPOS_MX_20[] = {
    {GRANDEZA_APARENTE_IMPORTADA_L1,  0, 4},
    {GRANDEZA_APARENTE_EXPORTADA_L1,  4, 4},
    {GRANDEZA_APARENTE_IMPORTADA_L2,  8, 4},
    {GRANDEZA_APARENTE_EXPORTADA_L2, 12, 4},
    {GRANDEZA_APARENTE_IMPORTADA_L3, 16, 4},
    {GRANDEZA_APARENTE_EXPORTADA_L3, 20, 4},
    {GRANDEZA_APARENTE_IMPORTADA,    24, 4},
    {GRANDEZA_APARENTE_EXPORTADA,    28, 4}};

static const CodecCampo CODEC_CAMPOS_MX_21[] = {
    {GRANDEZA_APARENTE_IMPORTADA, 0, 4}};

static const CodecCampo CODEC_CAMPOS_MX_22[] = {
    {GRANDEZA_APARENTE_IMPORTADA, 0, 4},
    {GRANDEZA_APARENTE_EXPORTADA, 4, 4}};

// --- o catálogo -------------------------------------------------------------
static const DescritorDeParametro CODEC_CATALOGO[] = {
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

static const uint8_t CODEC_NUMERO_DE_TRAMAS =
    sizeof(CODEC_CATALOGO) / sizeof(CODEC_CATALOGO[0]);

//  Preenchida pela autoverificação do arranque. Uma lista que use uma trama
//  inválida não vai para a Base: mais vale não ler do que mandar o contador
//  ler lixo.
static bool codecTramaValida[sizeof(CODEC_CATALOGO) / sizeof(CODEC_CATALOGO[0])];

// ---------------------------------------------------------------------------
//  As listas — uma por mundo e por versão HAN, explícitas
// ---------------------------------------------------------------------------
//  Cada lista confere-se linha a linha com a do Bloco B do catálogo de
//  comandos, pela mesma ordem. Uma versão HAN nova acrescenta listas e linhas
//  na tabela, sem tocar nas que existem.
//
//  A V0 é a lista da V1 sem as tramas das aparentes, que essa versão não tem.
//
//  Numa lista, cada grandeza vem de UMA trama só: é dela que tira a validade.
//
//  Os mundos trifásicos estão por validar em hardware (⚠️ no catálogo): as
//  tramas são as do catálogo e o CRC está conferido, mas nenhuma resposta foi
//  vista.

// --- Mundo 1: monofásico sem exportação -------------------------------------
static const uint8_t CODEC_LISTA_MONO_SEM_EXPORTACAO_V1[] = {
    CODEC_MX_01, CODEC_MX_02, CODEC_MX_03, CODEC_MX_07,
    CODEC_MX_12, CODEC_MX_14, CODEC_MX_16, CODEC_MX_21};

static const uint8_t CODEC_LISTA_MONO_SEM_EXPORTACAO_V0[] = {
    CODEC_MX_01, CODEC_MX_02, CODEC_MX_03, CODEC_MX_07,
    CODEC_MX_12, CODEC_MX_14, CODEC_MX_16};

// --- Mundo 2: monofásico com exportação -------------------------------------
static const uint8_t CODEC_LISTA_MONO_COM_EXPORTACAO_V1[] = {
    CODEC_MX_01, CODEC_MX_02, CODEC_MX_04, CODEC_MX_07,
    CODEC_MX_13, CODEC_MX_16, CODEC_MX_22};

static const uint8_t CODEC_LISTA_MONO_COM_EXPORTACAO_V0[] = {
    CODEC_MX_01, CODEC_MX_02, CODEC_MX_04, CODEC_MX_07,
    CODEC_MX_13, CODEC_MX_16};

// --- Mundo 3: trifásico sem exportação — ⚠️ por validar ---------------------
static const uint8_t CODEC_LISTA_TRI_SEM_EXPORTACAO_V1[] = {
    CODEC_MX_01, CODEC_MX_02, CODEC_MX_03, CODEC_MX_05, CODEC_MX_08,
    CODEC_MX_10, CODEC_MX_11, CODEC_MX_12, CODEC_MX_15,
    CODEC_MX_17, CODEC_MX_18, CODEC_MX_19, CODEC_MX_21};

static const uint8_t CODEC_LISTA_TRI_SEM_EXPORTACAO_V0[] = {
    CODEC_MX_01, CODEC_MX_02, CODEC_MX_03, CODEC_MX_05, CODEC_MX_08,
    CODEC_MX_10, CODEC_MX_11, CODEC_MX_12, CODEC_MX_15};

// --- Mundo 4: trifásico com exportação — ⚠️ por validar ---------------------
static const uint8_t CODEC_LISTA_TRI_COM_EXPORTACAO_V1[] = {
    CODEC_MX_01, CODEC_MX_02, CODEC_MX_04, CODEC_MX_06, CODEC_MX_09,
    CODEC_MX_20};

static const uint8_t CODEC_LISTA_TRI_COM_EXPORTACAO_V0[] = {
    CODEC_MX_01, CODEC_MX_02, CODEC_MX_04, CODEC_MX_06, CODEC_MX_09};

//  Para as linhas da tabela se lerem sem ter de lembrar o que é true.
static const bool    CODEC_COM_EXPORTACAO = true;
static const bool    CODEC_SEM_EXPORTACAO = false;

//  O versaoHan do estado_mundo é o valor CRU dos bits 5:4: 0 é a V0.
static const uint8_t CODEC_HAN_V0 = 0;
static const uint8_t CODEC_HAN_V1 = 1;

struct CodecListaDoMundo {
  Ligacao        ligacao;
  bool           temExportacao;
  uint8_t        versaoHan;
  const uint8_t* entradas;
  uint8_t        numeroDeEntradas;
  const char*    nome;              // para o diagnóstico; sai pela série
};

static const CodecListaDoMundo CODEC_LISTAS_DOS_MUNDOS[] = {
    {LIGACAO_MONOFASICA, CODEC_SEM_EXPORTACAO, CODEC_HAN_V1,
     CODEC_LISTA_MONO_SEM_EXPORTACAO_V1, CODEC_TAMANHO(CODEC_LISTA_MONO_SEM_EXPORTACAO_V1),
     "mono sem exportacao v1"},
    {LIGACAO_MONOFASICA, CODEC_SEM_EXPORTACAO, CODEC_HAN_V0,
     CODEC_LISTA_MONO_SEM_EXPORTACAO_V0, CODEC_TAMANHO(CODEC_LISTA_MONO_SEM_EXPORTACAO_V0),
     "mono sem exportacao v0"},
    {LIGACAO_MONOFASICA, CODEC_COM_EXPORTACAO, CODEC_HAN_V1,
     CODEC_LISTA_MONO_COM_EXPORTACAO_V1, CODEC_TAMANHO(CODEC_LISTA_MONO_COM_EXPORTACAO_V1),
     "mono com exportacao v1"},
    {LIGACAO_MONOFASICA, CODEC_COM_EXPORTACAO, CODEC_HAN_V0,
     CODEC_LISTA_MONO_COM_EXPORTACAO_V0, CODEC_TAMANHO(CODEC_LISTA_MONO_COM_EXPORTACAO_V0),
     "mono com exportacao v0"},
    {LIGACAO_TRIFASICA,  CODEC_SEM_EXPORTACAO, CODEC_HAN_V1,
     CODEC_LISTA_TRI_SEM_EXPORTACAO_V1, CODEC_TAMANHO(CODEC_LISTA_TRI_SEM_EXPORTACAO_V1),
     "tri sem exportacao v1"},
    {LIGACAO_TRIFASICA,  CODEC_SEM_EXPORTACAO, CODEC_HAN_V0,
     CODEC_LISTA_TRI_SEM_EXPORTACAO_V0, CODEC_TAMANHO(CODEC_LISTA_TRI_SEM_EXPORTACAO_V0),
     "tri sem exportacao v0"},
    {LIGACAO_TRIFASICA,  CODEC_COM_EXPORTACAO, CODEC_HAN_V1,
     CODEC_LISTA_TRI_COM_EXPORTACAO_V1, CODEC_TAMANHO(CODEC_LISTA_TRI_COM_EXPORTACAO_V1),
     "tri com exportacao v1"},
    {LIGACAO_TRIFASICA,  CODEC_COM_EXPORTACAO, CODEC_HAN_V0,
     CODEC_LISTA_TRI_COM_EXPORTACAO_V0, CODEC_TAMANHO(CODEC_LISTA_TRI_COM_EXPORTACAO_V0),
     "tri com exportacao v0"}};

static const uint8_t CODEC_NUMERO_DE_LISTAS =
    sizeof(CODEC_LISTAS_DOS_MUNDOS) / sizeof(CODEC_LISTAS_DOS_MUNDOS[0]);

static const uint8_t CODEC_SEM_LISTA = 0xFF;

// ---------------------------------------------------------------------------
//  Memória para o ArduinoJson
// ---------------------------------------------------------------------------
//  Uma lista de 30 entradas, analisada, ocupa uns quantos KB, e um /api/data
//  no pior caso dezenas. Não há razão para isso ir à RAM interna, que é a
//  apertada: vai à PSRAM, e só se ela faltar cai na interna.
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
//  Privado — a reconciliação
// ---------------------------------------------------------------------------

//  Em que passo está o pedido em voo. Constantes e não enum, pelos protótipos.
static const uint8_t CODEC_PASSO_LIVRE         = 0;
static const uint8_t CODEC_PASSO_A_LER         = 1;   // GET /api/parameters
static const uint8_t CODEC_PASSO_A_REMOVER     = 2;   // POST remove
static const uint8_t CODEC_PASSO_A_ACRESCENTAR = 3;   // POST upsert

static uint8_t  codecPasso         = CODEC_PASSO_LIVRE;
static Bilhete  codecBilheteEmVoo  = BILHETE_RECUSADO;
static int64_t  codecPedidoFeitoEm = 0;   // instante, interior da tarefa

//  A assinatura do mundo da última escolha de lista. Muda isto, reconcilia-se.
static bool    codecTemAssinatura       = false;
static Ligacao codecAssinaturaLigacao   = LIGACAO_POR_APURAR;
static bool    codecAssinaturaExportacao = false;
static uint8_t codecAssinaturaVersaoHan = 0;

//  A lista em uso, como índice na tabela dos mundos. É lida também pelo
//  diagnóstico, noutra tarefa: um uint8_t lê-se de uma vez, não há meia leitura.
static uint8_t codecIndiceDaLista = CODEC_SEM_LISTA;

//  Aceso quando há razão para reconciliar; apaga-se quando a lista fica certa
//  ou quando o mundo não tem lista. A descodificação acende-o pela
//  codecPedirReconciliacao().
static bool     codecPedidoDeReconciliacao = false;
static int64_t  codecProximaTentativaEmMs  = 0;

//  Quantas entradas se removeram e acrescentaram nesta reconciliação.
static uint8_t  codecAlteracoes = 0;

//  Por posição na lista do mundo: falta, ou está diferente, e vai no upsert.
static bool     codecPrecisaDeUpsert[CODEC_MAXIMO_DA_LISTA_DA_BASE];

//  O que se publica. Vive aqui porque a situação persiste entre ciclos.
static SituacaoDaListaDaBase codecSituacao           = LISTA_POR_ARRANCAR;
static int32_t               codecCodigoDaUltimaFalha = 0;

//  POSSE DO CORPO: a caixa da base copia o PedidoHttp, não o texto.
//  Este buffer é da tarefa, nunca sai de âmbito, e só se reescreve depois de o
//  pedido anterior ter sido colhido — ou abandonado e seguido de um GET já
//  respondido. A base serve um pedido de cada vez, por ordem, portanto quando
//  esse GET responde, o POST abandonado já foi enviado.
static char* codecCorpo = nullptr;

//  A cópia de trabalho do estado. A descodificação escreve aqui, e publica-se
//  de UMA vez no fim de cada ciclo.
static EstadoCodecMundo codecCopia = {};

// ---------------------------------------------------------------------------
//  Privado — a descodificação
// ---------------------------------------------------------------------------

//  Que trama preenche cada posição do vetor, no mundo atual. É daqui que a
//  expiração tira a validade, e o log o número da trama. As derivadas e as
//  grandezas fora do mundo ficam SEM_TRAMA: não expiram por tempo.
static const uint8_t CODEC_SEM_TRAMA = 0xFF;
static uint8_t codecTramaDaPosicao[NUMERO_MAXIMO_DE_GRANDEZAS];

//  O desfecho da última resposta de cada trama. Serve os logs, que só saem
//  nas transições: sem saber o anterior, uma exceção repetida de 10 em 10 s
//  dava uma linha a cada GET. Um desfecho por causa, para o log dizer qual foi.
static const uint8_t CODEC_DESFECHO_NENHUM      = 0;
static const uint8_t CODEC_DESFECHO_VALIDA      = 1;
static const uint8_t CODEC_DESFECHO_SILENCIO    = 2;
static const uint8_t CODEC_DESFECHO_EXCECAO     = 3;
static const uint8_t CODEC_DESFECHO_CRC         = 4;
static const uint8_t CODEC_DESFECHO_MAL_FORMADA = 5;
static const uint8_t CODEC_DESFECHO_COMPRIMENTO = 6;

//  Por trama, indexado pelo catálogo:
//    ultimoAt       o at da última entrada tratada. Um at igual é a mesma
//                   tentativa da Base, e salta-se antes de converter o que quer
//                   que seja.
//    desfecho       o da última resposta tratada, e o detalhe que foi ao log —
//                   uma exceção 02 seguida de uma 04 é uma transição.
//    falhaDita      há no log uma falha desta trama que ainda não teve volta:
//                   uma expiração, um desfecho de falha, ou um silêncio dito
//                   sozinho. É o que decide se a volta a válida se diz.
//    silencioDito   o silêncio desta trama já saiu no log, sozinho.
static int64_t codecUltimoAt[sizeof(CODEC_CATALOGO) / sizeof(CODEC_CATALOGO[0])];
static bool    codecTemAt[sizeof(CODEC_CATALOGO) / sizeof(CODEC_CATALOGO[0])];
static uint8_t codecDesfecho[sizeof(CODEC_CATALOGO) / sizeof(CODEC_CATALOGO[0])];
static int32_t codecDetalhe[sizeof(CODEC_CATALOGO) / sizeof(CODEC_CATALOGO[0])];
static bool    codecFalhaDita[sizeof(CODEC_CATALOGO) / sizeof(CODEC_CATALOGO[0])];
static bool    codecSilencioDito[sizeof(CODEC_CATALOGO) / sizeof(CODEC_CATALOGO[0])];

//  Todas as tramas da última resposta vieram em silêncio, e já se disse numa
//  linha. Lido também pelo diagnóstico, noutra tarefa: um bool lê-se de uma vez.
static bool    codecContadorEmSilencio = false;

//  O GET do /api/data, com bilhete PRÓPRIO: corre ao lado da reconciliação sem
//  tocar na máquina de passos dela. A base serve os dois por ordem.
static Bilhete codecBilheteDosDados        = BILHETE_RECUSADO;
static int64_t codecDadosPedidosEm         = 0;
static int64_t codecProximoPedidoDeDadosEm = 0;

//  O mínimo dos interval_ms da lista em uso: perguntar mais vezes do que a
//  Base lê não traz nada de novo. Calcula-se quando o mundo muda.
static int64_t codecCadenciaDosDadosMs = CODEC_INTERVALO_RAPIDO_MS;

//  O GET SEGUE A FASE DA BASE, em vez de um período fixo.
//
//  A Base lê de 10 em 10 s e o Mostrador perguntava de 10 em 10 s, com relógios
//  independentes. A fase entre os dois fica quase parada, e na bancada o GET
//  caía logo antes de a Base renovar as tramas: as idades andavam entre 9 e
//  19 s em vez de 0 a 10, com o mesmo tráfego.
//
//  Cada resposta traz o at de cada trama, e daí sai quando a Base a pode voltar
//  a ler: at + interval_ms, já no nosso relógio. O GET seguinte marca-se para
//  logo depois da última dessas renovações, mais uma folga para a própria
//  leitura e para o ciclo da Base. Corrige-se sozinho a cada resposta, e o
//  número de pedidos não muda.
//
//  Só contam as tramas da cadência mínima: o relógio, de 60 em 60 s, puxaria o
//  pedido para longe das outras.
//
//  Os dois limites guardam os casos em que a previsão não serve. Uma Base
//  atrasada — com a volta mais longa do que o intervalo, ou parada — dá
//  renovações já passadas, e sem chão o GET passava a martelar; com o chão em
//  metade da cadência, o pior caso é o dobro dos pedidos. O teto impede que uma
//  previsão disparatada empurre o pedido para além de uma cadência.
static const int64_t CODEC_FOLGA_DA_VOLTA_MS = 500LL;

//  Para o diagnóstico, que os lê de outra tarefa: 32 bits leem-se de uma vez.
static uint32_t codecDadosRespondidos     = 0;
static uint32_t codecDadosFalhados        = 0;
static int32_t  codecUltimoCodigoDosDados = 0;

//  O CANAL DOS DADOS: como correu o último /api/data. É o que diz se uma
//  expiração já tem causa no log.
//    bom            200 que se leu
//    sem transação  a Base não respondeu, ou nem se tentou por falta de
//                   endereço: quem o diz é a base, ou a rede
//    recusado       houve resposta que não serve, ou a tarefa base não
//                   devolveu o pedido: diz-o este ficheiro, numa linha só
//
//  A recusa diz-se nas transições: uma recusa com o código de antes não se
//  repete, mesmo depois de uma passagem por sem transação. O fim dela diz-se
//  quando o canal volta a bom.
//
//  Lido também pelo diagnóstico, noutra tarefa: um uint8_t lê-se de uma vez.
static const uint8_t CODEC_CANAL_POR_SABER     = 0;
static const uint8_t CODEC_CANAL_BOM           = 1;
static const uint8_t CODEC_CANAL_SEM_TRANSACAO = 2;
static const uint8_t CODEC_CANAL_RECUSADO      = 3;

static uint8_t codecCanalDosDados  = CODEC_CANAL_POR_SABER;
static bool    codecRecusaDita     = false;
static int32_t codecCodigoDaRecusa = 0;

// ---------------------------------------------------------------------------
//  Funções internas — hexadecimal
// ---------------------------------------------------------------------------
//  A entrada aceita tudo, como manda o contrato: tudo o que não seja
//  dígito hexadecimal é ignorado. Devolve o número de bytes, ou zero se o
//  número de dígitos for ímpar ou não couber.

static uint8_t codecHexParaBytes(const char* texto, uint8_t* destino,
                                 uint8_t capacidade) {
  if (texto == nullptr) return 0;
  uint8_t total = 0;
  int8_t  alto  = -1;

  for (const char* p = texto; *p != '\0'; p++) {
    const int8_t valor = tramaDigitoHexadecimal(*p);
    if (valor < 0) continue;
    if (alto < 0) { alto = valor; continue; }
    if (total >= capacidade) return 0;
    destino[total++] = (uint8_t)(((uint8_t)alto << 4) | (uint8_t)valor);
    alto = -1;
  }
  if (alto >= 0) return 0;
  return total;
}

//  Duas tramas são a mesma se tiverem os mesmos bytes, como manda o contrato.
static bool codecMesmaTrama(const char* a, const char* b) {
  uint8_t bytesA[CODEC_BYTES_MAXIMOS_DA_TRAMA];
  uint8_t bytesB[CODEC_BYTES_MAXIMOS_DA_TRAMA];
  const uint8_t na = codecHexParaBytes(a, bytesA, sizeof(bytesA));
  const uint8_t nb = codecHexParaBytes(b, bytesB, sizeof(bytesB));
  return na > 0 && na == nb && memcmp(bytesA, bytesB, na) == 0;
}

// ---------------------------------------------------------------------------
//  Arranque — as grandezas e a autoverificação do catálogo
// ---------------------------------------------------------------------------

//  O vetor nasce com a forma de todos os mundos e nada a existir. O que é
//  constante — o identificador — escreve-se aqui uma vez.
static void codecIniciarGrandezas() {
  codecCopia.numeroDeGrandezas = CODEC_NUMERO_DE_GRANDEZAS;
  for (uint8_t p = 0; p < CODEC_NUMERO_DE_GRANDEZAS; p++) {
    GrandezaDoCodec& g = codecCopia.grandezas[p];
    g.identificador = CODEC_GRANDEZAS[p].identificador;
    g.existeNoMundo = false;
    g.valor         = 0;
    g.instanteEmMs  = 0;
    codecTramaDaPosicao[p] = CODEC_SEM_TRAMA;
  }
}

//  Corre uma vez, no arranque da tarefa. Apanha um erro de cópia numa trama ou
//  num name antes de ele chegar à Base. Confere, por entrada:
//    - o name é MX_nn, com nn = posição + 1, e cabe nos 8 caracteres;
//    - a trama é hexadecimal válido com 4 a 20 bytes;
//    - o CRC dos últimos dois bytes bate com o resto;
//    - o intervalo e a validade respeitam os limites do contrato;
//    - os campos cabem nos dados, têm 1, 2 ou 4 bytes, e apontam para uma
//      grandeza da tabela. O relógio não tem campos e tem doze bytes.
static void codecAutoverificarCatalogo() {
  for (uint8_t i = 0; i < CODEC_NUMERO_DE_TRAMAS; i++) {
    const DescritorDeParametro& d = CODEC_CATALOGO[i];
    bool ok = true;

    char esperado[CODEC_COMPRIMENTO_MAXIMO_DO_NOME + 1];
    snprintf(esperado, sizeof(esperado), "%s_%02u",
             PREFIXO_DOS_PARAMETROS_DO_MOSTRADOR, (unsigned)(i + 1));
    if (d.etiqueta == nullptr || strcmp(d.etiqueta, esperado) != 0) ok = false;

    uint8_t bytes[CODEC_BYTES_MAXIMOS_DA_TRAMA];
    const uint8_t n = codecHexParaBytes(d.trama, bytes, sizeof(bytes));
    if (n < CODEC_BYTES_MINIMOS_DA_TRAMA) {
      ok = false;
    } else {
      const uint16_t crcEscrito = (uint16_t)bytes[n - 2] | ((uint16_t)bytes[n - 1] << 8);
      if (tramaCrcModbus(bytes, n - 2) != crcEscrito) ok = false;
    }

    if (d.intervaloEmMs < CODEC_INTERVALO_MINIMO_MS) ok = false;
    if (d.validadeEmMs < 0LL || d.validadeEmMs > CODEC_VALIDADE_MAXIMA_MS) ok = false;
    if (d.bytesDeDados == 0) ok = false;

    if (i == CODEC_MX_01) {
      if (d.campos != nullptr || d.numeroDeCampos != 0) ok = false;
      if (d.bytesDeDados != CODEC_BYTES_DO_RELOGIO) ok = false;
    } else {
      if (d.campos == nullptr || d.numeroDeCampos == 0) ok = false;
      for (uint8_t c = 0; ok && c < d.numeroDeCampos; c++) {
        const CodecCampo& campo = d.campos[c];
        if (campo.tamanho != 1 && campo.tamanho != 2 && campo.tamanho != 4) ok = false;
        if ((uint16_t)campo.deslocamento + campo.tamanho > d.bytesDeDados) ok = false;
        if (codecPosicaoDaGrandeza(campo.identificador) < 0) ok = false;
      }
    }

    codecTramaValida[i] = ok;
    if (!ok) registarLog(LOG_FALHA, LOG_TRAMA_DO_CATALOGO_INVALIDA, (int32_t)i);
  }
}

// ---------------------------------------------------------------------------
//  Funções internas — a lista do mundo
// ---------------------------------------------------------------------------

//  Devolve o índice na tabela dos mundos, ou CODEC_SEM_LISTA. Uma lista com
//  uma trama inválida, ou maior do que o teto da Base, conta como não
//  existindo.
static uint8_t codecProcurarLista(const EstadoMundo& mundo) {
  for (uint8_t t = 0; t < CODEC_NUMERO_DE_LISTAS; t++) {
    const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[t];
    if (l.ligacao != mundo.ligacao) continue;
    if (l.temExportacao != mundo.temExportacao) continue;
    if (l.versaoHan != mundo.versaoHan) continue;

    if (l.numeroDeEntradas > CODEC_MAXIMO_DA_LISTA_DA_BASE) return CODEC_SEM_LISTA;
    for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
      if (l.entradas[k] >= CODEC_NUMERO_DE_TRAMAS) return CODEC_SEM_LISTA;
      if (!codecTramaValida[l.entradas[k]]) return CODEC_SEM_LISTA;
    }
    return t;
  }
  return CODEC_SEM_LISTA;
}

//  Posição de um name na lista em uso, ou -1.
static int16_t codecPosicaoNaLista(const char* nome) {
  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    if (strcmp(nome, CODEC_CATALOGO[l.entradas[k]].etiqueta) == 0) return (int16_t)k;
  }
  return -1;
}

// ---------------------------------------------------------------------------
//  Funções internas — as grandezas da cópia de trabalho
// ---------------------------------------------------------------------------
//  Lê-se e escreve-se SEMPRE por identificador. Uma grandeza que não exista no
//  mundo não se lê nem se escreve: o codecObter dá falso, o codecDefinir
//  ignora. É isso que permite às derivadas serem escritas uma vez para todos
//  os mundos.

static bool codecExiste(uint16_t identificador) {
  const int16_t p = codecPosicaoDaGrandeza(identificador);
  return p >= 0 && codecCopia.grandezas[p].existeNoMundo;
}

//  Falso se não existir no mundo, ou se estiver vazia.
static bool codecObter(uint16_t identificador, int64_t& valor, int64_t& instante) {
  const int16_t p = codecPosicaoDaGrandeza(identificador);
  if (p < 0) return false;
  const GrandezaDoCodec& g = codecCopia.grandezas[p];
  if (!g.existeNoMundo || g.instanteEmMs == 0) return false;
  valor    = g.valor;
  instante = g.instanteEmMs;
  return true;
}

//  Instante zero é vazio, e o valor vai a zero com ele.
static void codecDefinir(uint16_t identificador, int64_t valor, int64_t instante) {
  const int16_t p = codecPosicaoDaGrandeza(identificador);
  if (p < 0) return;
  GrandezaDoCodec& g = codecCopia.grandezas[p];
  if (!g.existeNoMundo) return;
  g.valor        = (instante == 0) ? 0 : valor;
  g.instanteEmMs = instante;
}

static void codecEsvaziar(uint16_t identificador) { codecDefinir(identificador, 0, 0); }

static void codecMarcar(uint16_t identificador) {
  const int16_t p = codecPosicaoDaGrandeza(identificador);
  if (p >= 0) codecCopia.grandezas[p].existeNoMundo = true;
}

//  Os instantes podem ser negativos: a comparação é a de sempre, e nunca se
//  mistura com um zero, que é "sem valor".
static int64_t codecMaisRecente(int64_t a, int64_t b) { return (a > b) ? a : b; }

// ---------------------------------------------------------------------------
//  Funções internas — mudança de mundo
// ---------------------------------------------------------------------------

//  Desistir é libertar: a tarefa base pode ainda estar a trabalhar o pedido,
//  e o lugar só se larga quando ela responder.
static void codecAbandonarPedidoDeDados() {
  if (codecBilheteDosDados != BILHETE_RECUSADO) baseLibertar(codecBilheteDosDados);
  codecBilheteDosDados = BILHETE_RECUSADO;
}

//  As junções que existem em cada mundo. Dependem só da ligação: o P e o S
//  existem sempre, e no trifásico também por fase. A exportação e a versão HAN
//  mudam a maneira de as fazer, não a existência.
static void codecMarcarDerivadas(const EstadoMundo& mundo) {
  codecMarcar(GRANDEZA_DERIVADA_POTENCIA_ATIVA);
  codecMarcar(GRANDEZA_DERIVADA_APARENTE);

  if (mundo.ligacao != LIGACAO_TRIFASICA) return;

  codecMarcar(GRANDEZA_DERIVADA_POTENCIA_ATIVA_L1);
  codecMarcar(GRANDEZA_DERIVADA_POTENCIA_ATIVA_L2);
  codecMarcar(GRANDEZA_DERIVADA_POTENCIA_ATIVA_L3);
  codecMarcar(GRANDEZA_DERIVADA_APARENTE_L1);
  codecMarcar(GRANDEZA_DERIVADA_APARENTE_L2);
  codecMarcar(GRANDEZA_DERIVADA_APARENTE_L3);
}

//  Chamada quando a lista do mundo é escolhida outra vez. Tudo o que havia era
//  do mundo anterior e não serve: valores, memória por trama, pedido em voo.
//  Depois preenche-se a coluna do existeNoMundo — primeiro pelas tramas da
//  lista, cada uma pelos seus campos, e a seguir pelas derivadas.
static void codecPrepararMundo(const EstadoMundo& mundo) {
  codecAbandonarPedidoDeDados();
  codecProximoPedidoDeDadosEm = 0;

  for (uint8_t t = 0; t < CODEC_NUMERO_DE_TRAMAS; t++) {
    codecUltimoAt[t]     = 0;
    codecTemAt[t]        = false;
    codecDesfecho[t]     = CODEC_DESFECHO_NENHUM;
    codecDetalhe[t]      = 0;
    codecFalhaDita[t]    = false;
    codecSilencioDito[t] = false;
  }
  codecContadorEmSilencio = false;

  for (uint8_t p = 0; p < codecCopia.numeroDeGrandezas; p++) {
    GrandezaDoCodec& g = codecCopia.grandezas[p];
    g.existeNoMundo = false;
    g.valor         = 0;
    g.instanteEmMs  = 0;
    codecTramaDaPosicao[p] = CODEC_SEM_TRAMA;
  }

  const LeituraDoRelogio semLeitura = {};
  codecCopia.relogio = semLeitura;

  if (codecIndiceDaLista == CODEC_SEM_LISTA) return;

  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];
  int64_t cadencia = 0;
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    const uint8_t t = l.entradas[k];
    const DescritorDeParametro& d = CODEC_CATALOGO[t];
    if (cadencia == 0 || d.intervaloEmMs < cadencia) cadencia = d.intervaloEmMs;

    for (uint8_t c = 0; c < d.numeroDeCampos; c++) {
      const int16_t p = codecPosicaoDaGrandeza(d.campos[c].identificador);
      if (p < 0) continue;
      codecCopia.grandezas[p].existeNoMundo = true;
      codecTramaDaPosicao[p] = t;
    }
  }
  codecCadenciaDosDadosMs = (cadencia > 0) ? cadencia : CODEC_INTERVALO_RAPIDO_MS;

  codecMarcarDerivadas(mundo);
}

// ---------------------------------------------------------------------------
//  Funções internas — comparação com a lista da Base
// ---------------------------------------------------------------------------

//  Os quatro campos (o name já se sabe igual). Campo em falta ou com tipo
//  errado conta como diferente: o upsert repõe-no.
static bool codecEntradaIgual(JsonObjectConst entrada, uint8_t indiceNoCatalogo) {
  const DescritorDeParametro& d = CODEC_CATALOGO[indiceNoCatalogo];

  if (!entrada["frame"].is<const char*>())     return false;
  if (!entrada["interval_ms"].is<int64_t>())   return false;
  if (!entrada["expiry_ms"].is<int64_t>())     return false;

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
static void codecComparar(JsonArrayConst parametros, JsonArray* aRemover,
                          uint8_t& numeroARemover, uint8_t& numeroAAcrescentar) {
  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];
  const size_t comprimentoDoPrefixo = strlen(PREFIXO_DOS_PARAMETROS_DO_MOSTRADOR);

  bool igual[CODEC_MAXIMO_DA_LISTA_DA_BASE] = {};
  numeroARemover = 0;

  for (JsonObjectConst entrada : parametros) {
    if (!entrada["name"].is<const char*>()) continue;   // não é nosso saber o que é
    const char* nome = entrada["name"].as<const char*>();
    if (strncmp(nome, PREFIXO_DOS_PARAMETROS_DO_MOSTRADOR, comprimentoDoPrefixo) != 0) {
      continue;                                         // de terceiros: não se toca
    }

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

// ---------------------------------------------------------------------------
//  Funções internas — desfechos
// ---------------------------------------------------------------------------
//  Os logs saem só nas TRANSIÇÕES: uma falha que se repete de 30 em 30 s
//  aparece uma vez, e o acerto seguinte diz que passou.

static void codecFalhar(int32_t codigo) {
  codecPasso = CODEC_PASSO_LIVRE;
  if (codecSituacao != LISTA_FALHOU || codecCodigoDaUltimaFalha != codigo) {
    registarLog(LOG_AVISO, LOG_LISTA_DA_BASE_RECUSADA, codigo);
  }
  codecSituacao             = LISTA_FALHOU;
  codecCodigoDaUltimaFalha  = codigo;
  codecProximaTentativaEmMs = agoraEmMs() + CODEC_PAUSA_DEPOIS_DE_FALHA_MS;
}

static void codecBaseCheia() {
  codecPasso = CODEC_PASSO_LIVRE;
  if (codecSituacao != LISTA_BASE_CHEIA) {
    registarLog(LOG_AVISO, LOG_LISTA_DA_BASE_CHEIA, 0);
  }
  codecSituacao             = LISTA_BASE_CHEIA;
  codecCodigoDaUltimaFalha  = 400;
  codecProximaTentativaEmMs = agoraEmMs() + CODEC_PAUSA_COM_BASE_CHEIA_MS;
}

//  Três casos com log, e só estes:
//    - houve alterações                            NOTA, valor = alterações
//    - voltou a ficar certa depois de uma falha    NOTA, valor = alterações
//    - a primeira do arranque, mesmo sem nada      DETALHE, valor = 0
//  O terceiro existe para os logs de um arranque dizerem que a lista foi
//  conferida. Uma reconciliação seguinte sem alterações não deixa rasto: não
//  diz nada de novo, e o anel dos logs não é para isso.
static bool codecJaAcertouNesteArranque = false;

static void codecAcertada() {
  codecPasso = CODEC_PASSO_LIVRE;
  const bool vinhaDeFalha =
      (codecSituacao == LISTA_FALHOU || codecSituacao == LISTA_BASE_CHEIA);
  if (codecAlteracoes > 0 || vinhaDeFalha) {
    registarLog(LOG_NOTA, LOG_LISTA_DA_BASE_ACERTADA, (int32_t)codecAlteracoes);
  } else if (!codecJaAcertouNesteArranque) {
    registarLog(LOG_DETALHE, LOG_LISTA_DA_BASE_ACERTADA, 0);
  }
  codecJaAcertouNesteArranque = true;
  codecSituacao              = LISTA_ACERTADA;
  codecCodigoDaUltimaFalha   = 0;
  codecPedidoDeReconciliacao = false;
}

// ---------------------------------------------------------------------------
//  Funções internas — conversa com a Base, para a lista
// ---------------------------------------------------------------------------

//  Desistir é libertar: a tarefa base pode ainda estar a trabalhar o pedido,
//  e o lugar só se larga quando ela responder.
static void codecAbandonarPedido() {
  if (codecBilheteEmVoo != BILHETE_RECUSADO) baseLibertar(codecBilheteEmVoo);
  codecBilheteEmVoo = BILHETE_RECUSADO;
  codecPasso        = CODEC_PASSO_LIVRE;
}

static bool codecGarantirCorpo() {
  if (codecCorpo != nullptr) return true;
  codecCorpo = (char*)heap_caps_malloc(CODEC_CAPACIDADE_DO_CORPO,
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (codecCorpo == nullptr) codecCorpo = (char*)malloc(CODEC_CAPACIDADE_DO_CORPO);
  return codecCorpo != nullptr;
}

//  Um corpo que não caiba não se trunca: JSON truncado é pior do que
//  nenhum.
static bool codecSerializar(JsonDocument& documento, size_t& tamanho) {
  if (documento.overflowed() || !codecGarantirCorpo()) {
    codecFalhar(LISTA_NAO_COUBE);
    return false;
  }
  if (measureJson(documento) + 1 > CODEC_CAPACIDADE_DO_CORPO) {
    codecFalhar(LISTA_NAO_COUBE);
    return false;
  }
  tamanho = serializeJson(documento, codecCorpo, CODEC_CAPACIDADE_DO_CORPO);
  return true;
}

//  Entrega o pedido e sai. O resultado colhe-se nos ciclos seguintes.
static void codecPedir(MetodoHttp metodo, size_t tamanhoDoCorpo, uint8_t passo) {
  PedidoHttp pedido = {};
  pedido.metodo         = metodo;
  pedido.caminho        = ROTA_DA_BASE_PARAMETROS;   // literal: vive sempre
  pedido.corpo          = (metodo == HTTP_POST) ? codecCorpo : nullptr;
  pedido.tamanhoDoCorpo = (metodo == HTTP_POST) ? tamanhoDoCorpo : 0;
  pedido.limiteEmMs     = 0;                         // o da tarefa base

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

static void codecEnviarAcrescento() {
  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];

  JsonDocument documento(&codecAlocador);
  documento["version"] = CODEC_VERSAO_DO_CONTRATO;
  documento["action"]  = "upsert";
  JsonArray lista = documento["parameters"].to<JsonArray>();

  uint8_t quantas = 0;
  for (uint8_t k = 0; k < l.numeroDeEntradas; k++) {
    if (!codecPrecisaDeUpsert[k]) continue;
    const DescritorDeParametro& d = CODEC_CATALOGO[l.entradas[k]];
    JsonObject entrada = lista.add<JsonObject>();
    entrada["name"]        = d.etiqueta;
    entrada["frame"]       = d.trama;
    entrada["interval_ms"] = d.intervaloEmMs;
    entrada["expiry_ms"]   = d.validadeEmMs;
    quantas++;
  }

  size_t tamanho = 0;
  if (!codecSerializar(documento, tamanho)) return;
  codecAlteracoes += quantas;
  codecPedir(HTTP_POST, tamanho, CODEC_PASSO_A_ACRESCENTAR);
}

//  O remove leva as entradas tal como a Base as devolveu: o contrato exige os
//  quatro campos, e quem os conhece é a Base, não o catálogo.
static void codecEnviarRemocao(JsonDocument& remocao, uint8_t quantas) {
  size_t tamanho = 0;
  if (!codecSerializar(remocao, tamanho)) return;
  codecAlteracoes += quantas;
  codecPedir(HTTP_POST, tamanho, CODEC_PASSO_A_REMOVER);
}

//  O código de falha de um JSON que não se analisa, com a causa dentro: o
//  LISTA_JSON_ILEGIVEL menos o código do ArduinoJson. Serve a lista e os dados.
static int32_t codecCodigoDoJson(DeserializationError erro) {
  return (int32_t)LISTA_JSON_ILEGIVEL - (int32_t)erro.code();
}

//  Colhe o pedido em voo e decide o passo seguinte. Todas as respostas 200 —
//  do GET e dos dois POST — trazem a lista no mesmo formato, como manda o
//  contrato, e por isso a mesma comparação serve as três.
static void codecTratarResposta() {
  RespostaHttp resposta = {};
  if (!baseColher(codecBilheteEmVoo, resposta)) {
    if ((agoraEmMs() - codecPedidoFeitoEm) >= CODEC_PRAZO_DO_PEDIDO_MS) {
      codecAbandonarPedido();
      codecFalhar(LISTA_SEM_RESPOSTA);
    }
    return;
  }

  const Bilhete bilhete = codecBilheteEmVoo;
  const uint8_t passo   = codecPasso;
  codecBilheteEmVoo     = BILHETE_RECUSADO;
  codecPasso            = CODEC_PASSO_LIVRE;

  //  O corpo vive na PSRAM do lugar da base. Analisa-se primeiro e liberta-se
  //  logo a seguir: com a entrada em const char*, o ArduinoJson copia as
  //  strings para o documento, e nada aponta para o lugar depois disto.
  JsonDocument documento(&codecAlocador);
  DeserializationError erro = DeserializationError::EmptyInput;
  if (resposta.corpo != nullptr) {
    erro = deserializeJson(documento, resposta.corpo, resposta.tamanho);
  }
  const bool lido = (erro == DeserializationError::Ok);
  baseLibertar(bilhete);

  if (resposta.codigo != 200) {
    const bool cheia = lido && resposta.codigo == 400 &&
                       documento["error"].is<const char*>() &&
                       strcmp(documento["error"].as<const char*>(),
                              "too_many_parameters") == 0;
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

  if (passo == CODEC_PASSO_A_LER) {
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
    if (passo == CODEC_PASSO_A_REMOVER) codecEnviarAcrescento();
    else                                codecFalhar(LISTA_NAO_CONFERE);
    return;
  }
  codecAcertada();
}

// ---------------------------------------------------------------------------
//  A reconciliação — chamada uma vez por ciclo, nunca espera
// ---------------------------------------------------------------------------

static void codecReconciliar(const EstadoMundo& mundo) {
  if (!mundo.estaApurado) {
    codecAbandonarPedido();
    codecAbandonarPedidoDeDados();
    codecSituacao = LISTA_A_AGUARDAR_MUNDO;
    return;
  }

  //  Mundo novo ou mudado: escolhe-se a lista outra vez, preparam-se as
  //  grandezas e reconcilia-se. O que estivesse em voo era para o mundo
  //  anterior.
  const bool mudou = !codecTemAssinatura ||
                     mundo.ligacao != codecAssinaturaLigacao ||
                     mundo.temExportacao != codecAssinaturaExportacao ||
                     mundo.versaoHan != codecAssinaturaVersaoHan;
  if (mudou) {
    codecAbandonarPedido();
    codecTemAssinatura         = true;
    codecAssinaturaLigacao     = mundo.ligacao;
    codecAssinaturaExportacao  = mundo.temExportacao;
    codecAssinaturaVersaoHan   = mundo.versaoHan;
    codecIndiceDaLista         = codecProcurarLista(mundo);
    codecPrepararMundo(mundo);
    codecPedidoDeReconciliacao = true;
    codecProximaTentativaEmMs  = 0;
  }

  //  Sem lista não se toca na Base. Fica assim até o mundo mudar.
  if (codecIndiceDaLista == CODEC_SEM_LISTA) {
    codecSituacao              = LISTA_MUNDO_SEM_LISTA;
    codecPedidoDeReconciliacao = false;
    return;
  }

  if (codecPasso != CODEC_PASSO_LIVRE) {
    codecTratarResposta();
    return;
  }

  if (!codecPedidoDeReconciliacao) return;
  if (agoraEmMs() < codecProximaTentativaEmMs) return;

  //  Sem endereço não há tentativa, logo não há falha a contar. A
  //  ausência de Base já é a rede que a regista.
  EstadoRede rede = {};   // nunca lixo, mesmo antes da 1.ª publicação
  redeLer(rede);
  if (rede.enderecoDaBase[0] == '\0') return;

  //  Numa nova tentativa depois de falhar, a situação continua a ser a falha
  //  até haver desfecho: o ecrã não pisca para "a reconciliar" de 30 em 30 s.
  if (codecSituacao != LISTA_FALHOU && codecSituacao != LISTA_BASE_CHEIA) {
    codecSituacao = LISTA_A_RECONCILIAR;
  }
  codecAlteracoes = 0;
  codecPedir(HTTP_GET, 0, CODEC_PASSO_A_LER);
}

//  Para a descodificação: chama-se quando falta no /api/data uma entrada que
//  o mundo precisa, ou quando uma nossa tem a frame mudada. Se já estiver a
//  reconciliar ou à espera de nova tentativa, não muda nada.
static void codecPedirReconciliacao() {
  if (codecPedidoDeReconciliacao) return;
  codecPedidoDeReconciliacao = true;
  codecProximaTentativaEmMs  = 0;
}

// ---------------------------------------------------------------------------
//  Funções internas — descodificação de uma resposta
// ---------------------------------------------------------------------------

//  Sem sinal e big-endian, como todos os registos numéricos do contador.
static int64_t codecLerSemSinal(const uint8_t* dados, uint8_t tamanho) {
  int64_t valor = 0;
  for (uint8_t i = 0; i < tamanho; i++) valor = (valor << 8) | (int64_t)dados[i];
  return valor;
}

//  Todos os campos da trama, com o mesmo instante. O comprimento já foi
//  conferido por quem chama, portanto todos cabem.
static void codecDescodificarCampos(uint8_t trama, const uint8_t* dados,
                                    int64_t instante) {
  const DescritorDeParametro& d = CODEC_CATALOGO[trama];
  for (uint8_t c = 0; c < d.numeroDeCampos; c++) {
    const CodecCampo& campo = d.campos[c];
    codecDefinir(campo.identificador,
                 codecLerSemSinal(dados + campo.deslocamento, campo.tamanho),
                 instante);
  }
}

//  O relógio: doze bytes, que se PARTEM e não se julgam. Cada campo vai cru
//  para o seu lugar, incluindo o dia da semana e os "não especificados" — um
//  mês a 0xFF chega ao relogio como 0xFF, e é ele que o recusa e diz no log que
//  campo foi e com que valor. Antes recusava-se aqui, inteira e sem rasto, e o
//  que o contador mandou nunca se chegava a ver.
//
//  Por isso uma trama do relógio válida e com doze bytes é uma leitura válida,
//  como qualquer outra trama: renova a validade e publica-se.
static void codecDescodificarRelogio(const uint8_t* dados, int64_t instante) {
  LeituraDoRelogio leitura = {};
  leitura.ano          = (uint16_t)codecLerSemSinal(dados + 0, 2);
  leitura.mes          = dados[2];
  leitura.dia          = dados[3];
  leitura.diaDaSemana  = dados[4];
  leitura.hora         = dados[5];
  leitura.minuto       = dados[6];
  leitura.segundo      = dados[7];
  leitura.centesimos   = dados[8];
  leitura.desvioCru    = (uint16_t)codecLerSemSinal(dados + 9, 2);
  leitura.estadoCru    = dados[11];
  leitura.instanteEmMs = instante;
  codecCopia.relogio   = leitura;
}

//  Uma entrada do values[], já correlacionada com a sua trama e com o `at`
//  novo. Valida, descodifica, e regista as transições — todas exceto as do
//  silêncio, que dependem do resto da resposta e que quem chama decide. Por
//  isso devolve o desfecho.
//
//  O endereço e a função esperados tiram-se da própria trama do catálogo: é a
//  resposta àquela pergunta que se espera, e mais nenhuma.
//
//  O valor dos logs é trama × 1000 + detalhe, legível em decimal; a lista dos
//  detalhes está no vocabulario.h.
//
//  A VOLTA A VÁLIDA diz-se só para uma falha que se disse. A exceção é o fim
//  do silêncio de todas as tramas: esse diz-se numa linha só, pela
//  codecRegistarSilencio, e as tramas que voltam dele não saem uma a uma.
static uint8_t codecTratarLeitura(uint8_t trama, const char* texto, int64_t instante) {
  const DescritorDeParametro& d = CODEC_CATALOGO[trama];

  uint8_t pergunta[CODEC_BYTES_MAXIMOS_DA_TRAMA];
  codecHexParaBytes(d.trama, pergunta, sizeof(pergunta));   // conferida no arranque

  TramaModbus resposta;
  const ResultadoDaTrama resultado =
      validarTramaModbus(texto, pergunta[0], pergunta[1], resposta);

  uint8_t desfecho = CODEC_DESFECHO_VALIDA;
  int32_t detalhe  = 0;
  switch (resultado) {
    case TRAMA_SEM_TEXTO:
      desfecho = CODEC_DESFECHO_SILENCIO;
      break;
    case TRAMA_EXCECAO:
      desfecho = CODEC_DESFECHO_EXCECAO;
      detalhe  = (int32_t)resposta.codigoDeExcecao;
      break;
    case TRAMA_CRC_INVALIDO:
      desfecho = CODEC_DESFECHO_CRC;
      break;
    case TRAMA_VALIDA:
      if (resposta.numeroDeBytes != d.bytesDeDados) {
        desfecho = CODEC_DESFECHO_COMPRIMENTO;
        detalhe  = (int32_t)resposta.numeroDeBytes;
      } else if (trama == CODEC_MX_01) {
        codecDescodificarRelogio(resposta.dados, instante);
      } else {
        codecDescodificarCampos(trama, resposta.dados, instante);
      }
      break;
    default:
      //  Hexadecimal, curta, longa, comprimento incoerente, endereço ou função:
      //  o próprio resultado vai no detalhe.
      desfecho = CODEC_DESFECHO_MAL_FORMADA;
      detalhe  = (int32_t)resultado;
      break;
  }

  const uint8_t anterior = codecDesfecho[trama];
  const bool    mudou    = (desfecho != anterior) || (detalhe != codecDetalhe[trama]);
  codecDesfecho[trama] = desfecho;
  codecDetalhe[trama]  = detalhe;
  if (desfecho != CODEC_DESFECHO_SILENCIO) codecSilencioDito[trama] = false;

  const int32_t valor = (int32_t)(trama + 1) * 1000 + detalhe;

  if (mudou) {
    switch (desfecho) {
      case CODEC_DESFECHO_EXCECAO:
        registarLog(LOG_AVISO, LOG_EXCECAO_MODBUS, valor);
        codecFalhaDita[trama] = true;
        break;
      case CODEC_DESFECHO_CRC:
        registarLog(LOG_AVISO, LOG_CRC_ERRADO, valor);
        codecFalhaDita[trama] = true;
        break;
      case CODEC_DESFECHO_MAL_FORMADA:
        registarLog(LOG_AVISO, LOG_RESPOSTA_MAL_FORMADA, valor);
        codecFalhaDita[trama] = true;
        break;
      case CODEC_DESFECHO_COMPRIMENTO:
        registarLog(LOG_AVISO, LOG_COMPRIMENTO_ERRADO, valor);
        codecFalhaDita[trama] = true;
        break;
      default:
        break;
    }
  }

  if (desfecho == CODEC_DESFECHO_VALIDA) {
    const bool doSilencioGeral =
        (anterior == CODEC_DESFECHO_SILENCIO) && codecContadorEmSilencio;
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
//  Funções internas — o canal dos dados
// ---------------------------------------------------------------------------

//  A Base não falou, ou nem se tentou: são as duas gamas que outros já dizem
//  — a do HTTPClient e o "não tentado" da base. Todos os outros negativos são
//  do próprio Mostrador, e ninguém mais os conta.
static bool codecSemTransacao(int32_t codigo) {
  return (codigo >= -11 && codigo <= -1) || codigo == BASE_NAO_TENTADO;
}

static void codecCanalRecusado(int32_t codigo) {
  if (!codecRecusaDita || codecCodigoDaRecusa != codigo) {
    registarLog(LOG_AVISO, LOG_DADOS_DA_BASE_RECUSADOS, codigo);
    codecRecusaDita     = true;
    codecCodigoDaRecusa = codigo;
  }
  codecCanalDosDados = CODEC_CANAL_RECUSADO;
}

static void codecCanalBom() {
  if (codecRecusaDita) {
    registarLog(LOG_NOTA, LOG_DADOS_DA_BASE_RECUSADOS, 200);
    codecRecusaDita     = false;
    codecCodigoDaRecusa = 0;
  }
  codecCanalDosDados = CODEC_CANAL_BOM;
}

//  O desfecho de um pedido que não deu dados, pelo código.
static void codecCanalFalhou(int32_t codigo) {
  if (codecSemTransacao(codigo)) codecCanalDosDados = CODEC_CANAL_SEM_TRANSACAO;
  else                           codecCanalRecusado(codigo);
}

// ---------------------------------------------------------------------------
//  Funções internas — o pedido do /api/data
// ---------------------------------------------------------------------------

//  Sem endereço não há pedido, e não é falha: a ausência de Base é a rede
//  que a regista. Conta como canal sem transação, para as expirações que se
//  seguirem já terem causa. Caixa cheia também não é falha: tenta-se no ciclo
//  seguinte.
static void codecPedirDados() {
  EstadoRede rede = {};   // nunca lixo, mesmo antes da 1.ª publicação
  redeLer(rede);
  if (rede.enderecoDaBase[0] == '\0') {
    codecCanalDosDados = CODEC_CANAL_SEM_TRANSACAO;
    return;
  }

  PedidoHttp pedido = {};
  pedido.metodo         = HTTP_GET;
  pedido.caminho        = ROTA_DA_BASE_DADOS;   // literal: vive sempre
  pedido.corpo          = nullptr;
  pedido.tamanhoDoCorpo = 0;
  pedido.limiteEmMs     = 0;                    // o da tarefa base

  const Bilhete bilhete = basePedir(pedido);
  if (bilhete == BILHETE_RECUSADO) return;

  codecBilheteDosDados        = bilhete;
  codecDadosPedidosEm         = agoraEmMs();

  //  Provisório: vale se a resposta falhar ou não trouxer previsão. Uma resposta
  //  boa substitui-o pelo que a fase da Base disser.
  codecProximoPedidoDeDadosEm = codecDadosPedidosEm + codecCadenciaDosDadosMs;
}

//  O silêncio da resposta inteira sai numa linha só, com valor 0: o canal
//  caiu, e uma linha por trama diria o mesmo oito vezes. Silêncio de algumas
//  sai trama a trama, com o número dela.
//
//  Quando o silêncio geral acaba, diz-se também numa linha só — o "valor
//  voltou" com valor 0 — e esquece-se o que já fora dito por trama: as que
//  continuam caladas passam a ser ditas uma a uma, porque já não é o canal
//  todo.
//
//  Recebe o vetor como bool* e não com dimensão: o protótipo que o IDE gera não
//  vê as constantes deste ficheiro.
static void codecRegistarSilencio(const bool* caladaAgora, uint8_t tratadas,
                                  uint8_t caladas) {
  if (tratadas == 0) return;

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
//    não se descarta nem se corta: é a idade verdadeira. Se der exatamente
//    zero, fica zero, e a grandeza aparece vazia até à leitura seguinte.
//
//  O QUE PEDE RECONCILIAÇÃO
//    Uma entrada da lista do mundo que não venha, ou uma nossa com a frame
//    mudada — alguém mexeu na lista da Base. Só com a lista já acertada: até
//    lá, faltar é o normal, e a reconciliação já está em curso.
static void codecColherDados() {
  RespostaHttp resposta = {};
  if (!baseColher(codecBilheteDosDados, resposta)) {
    if ((agoraEmMs() - codecDadosPedidosEm) >= CODEC_PRAZO_DO_PEDIDO_MS) {
      codecAbandonarPedidoDeDados();
      codecDadosFalhados++;
      codecUltimoCodigoDosDados = LISTA_SEM_RESPOSTA;
      codecCanalFalhou(LISTA_SEM_RESPOSTA);
    }
    return;
  }

  const Bilhete bilhete     = codecBilheteDosDados;
  codecBilheteDosDados      = BILHETE_RECUSADO;
  codecUltimoCodigoDosDados = resposta.codigo;

  //  Só os campos que se usam: as entradas de terceiros vêm na mesma, mas sem
  //  nada a mais.
  JsonDocument filtro;
  filtro["now"]                  = true;
  filtro["values"][0]["name"]     = true;
  filtro["values"][0]["frame"]    = true;
  filtro["values"][0]["response"] = true;
  filtro["values"][0]["at"]       = true;

  //  Analisa-se e liberta-se logo o lugar: com a entrada em const char*, o
  //  ArduinoJson copia as strings para o documento.
  JsonDocument documento(&codecAlocador);
  DeserializationError erro = DeserializationError::EmptyInput;
  if (resposta.codigo == 200 && resposta.corpo != nullptr) {
    erro = deserializeJson(documento, resposta.corpo, resposta.tamanho,
                           DeserializationOption::Filter(filtro));
  }
  baseLibertar(bilhete);

  //  Três causas diferentes, cada uma com o seu código: a Base não serviu (o
  //  código dela, ou um da tarefa base), o JSON não se analisa (com a causa do
  //  ArduinoJson), ou analisa-se e falta o que o contrato garante.
  int32_t falha = 0;
  if (resposta.codigo != 200) {
    falha = resposta.codigo;
  } else if (erro != DeserializationError::Ok) {
    falha = codecCodigoDoJson(erro);
  } else if (!documento["now"].is<int64_t>() ||
             !documento["values"].is<JsonArrayConst>()) {
    falha = LISTA_FORMA_INESPERADA;
  }

  if (falha != 0) {
    codecDadosFalhados++;
    codecUltimoCodigoDosDados = falha;
    codecCanalFalhou(falha);
    return;
  }
  codecDadosRespondidos++;
  codecCanalBom();

  const int64_t agoraDaBase = documento["now"].as<int64_t>();
  const int64_t referencia  = resposta.chegadaEmMs - resposta.duracaoEmMs / 2LL;

  const CodecListaDoMundo& l = CODEC_LISTAS_DOS_MUNDOS[codecIndiceDaLista];
  const size_t comprimentoDoPrefixo = strlen(PREFIXO_DOS_PARAMETROS_DO_MOSTRADOR);

  bool presente[CODEC_MAXIMO_DA_LISTA_DA_BASE] = {};
  bool divergente = false;

  //  A última renovação prevista das tramas da cadência mínima, no nosso
  //  relógio.
  bool    temPrevisao      = false;
  int64_t ultimaRenovacao  = 0;

  //  Para o silêncio: que tramas se trataram nesta resposta, e quais vieram
  //  caladas. Só contam as tratadas — uma com o at de antes não diz nada novo.
  bool    caladaAgora[CODEC_NUMERO_DE_TRAMAS] = {};
  uint8_t tratadas  = 0;
  uint8_t caladas   = 0;

  for (JsonObjectConst entrada : documento["values"].as<JsonArrayConst>()) {
    if (!entrada["name"].is<const char*>()) continue;
    const char* nome = entrada["name"].as<const char*>();
    if (strncmp(nome, PREFIXO_DOS_PARAMETROS_DO_MOSTRADOR, comprimentoDoPrefixo) != 0) {
      continue;                                   // de terceiros
    }

    const int16_t k = codecPosicaoNaLista(nome);
    if (k < 0) continue;                          // MX que o mundo não usa
    presente[k] = true;
    const uint8_t trama = l.entradas[k];

    if (!entrada["frame"].is<const char*>() ||
        !codecMesmaTrama(entrada["frame"].as<const char*>(),
                         CODEC_CATALOGO[trama].trama)) {
      divergente = true;
      continue;
    }

    if (!entrada["at"].is<int64_t>()) continue;
    const int64_t at = entrada["at"].as<int64_t>();

    //  A previsão conta também com as tramas que não mudaram: o at delas diz
    //  na mesma quando a Base as vai reler.
    if (CODEC_CATALOGO[trama].intervaloEmMs == codecCadenciaDosDadosMs) {
      const int64_t renovacao =
          referencia - (agoraDaBase - at) + CODEC_CATALOGO[trama].intervaloEmMs;
      if (!temPrevisao || renovacao > ultimaRenovacao) ultimaRenovacao = renovacao;
      temPrevisao = true;
    }

    if (codecTemAt[trama] && codecUltimoAt[trama] == at) continue;
    codecTemAt[trama]    = true;
    codecUltimoAt[trama] = at;

    const char* texto = entrada["response"].is<const char*>()
                            ? entrada["response"].as<const char*>()
                            : nullptr;
    const uint8_t desfecho =
        codecTratarLeitura(trama, texto, referencia - (agoraDaBase - at));
    tratadas++;
    if (desfecho == CODEC_DESFECHO_SILENCIO) {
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

  //  O GET seguinte, pela fase da Base, entre os dois limites.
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
//  Funções internas — expiração
// ---------------------------------------------------------------------------

//  Uma expiração vai ao log só quando mais nada a explica: com o canal bom e a
//  última resposta da trama válida, a Base deixou de a ler. Com o canal em
//  baixo diz-o a base ou a rede; com o canal recusado, a recusa; com a trama
//  numa falha, a falha. Em qualquer desses casos repeti-la era ruído.
//
//  Uma expiração que se disse fica como falha dita, e a volta diz-se.
static void codecRegistarExpiracao(uint8_t trama) {
  if (codecFalhaDita[trama]) return;
  if (codecCanalDosDados != CODEC_CANAL_BOM) return;
  if (codecDesfecho[trama] != CODEC_DESFECHO_VALIDA) return;
  codecFalhaDita[trama] = true;
  registarLog(LOG_AVISO, LOG_VALOR_EXPIROU, (int32_t)(trama + 1) * 1000);
}

//  Esvazia o que apodreceu, mesmo sem chegar nada de novo. A validade é a da
//  trama que preenche a grandeza; as grandezas da mesma trama têm o mesmo
//  instante e expiram juntas sem esforço nenhum. As derivadas não expiram por
//  tempo: recalculam-se a seguir, e ficam vazias se um pai morreu.
static void codecExpirar() {
  const int64_t agora = agoraEmMs();

  for (uint8_t p = 0; p < codecCopia.numeroDeGrandezas; p++) {
    GrandezaDoCodec& g = codecCopia.grandezas[p];
    const uint8_t trama = codecTramaDaPosicao[p];
    if (trama == CODEC_SEM_TRAMA || g.instanteEmMs == 0) continue;
    if ((agora - g.instanteEmMs) > CODEC_CATALOGO[trama].validadeEmMs) {
      g.valor        = 0;
      g.instanteEmMs = 0;
      codecRegistarExpiracao(trama);
    }
  }

  if (codecCopia.relogio.instanteEmMs != 0 &&
      (agora - codecCopia.relogio.instanteEmMs) >
          CODEC_CATALOGO[CODEC_MX_01].validadeEmMs) {
    const LeituraDoRelogio semLeitura = {};
    codecCopia.relogio = semLeitura;
    codecRegistarExpiracao(CODEC_MX_01);
  }
}

// ---------------------------------------------------------------------------
//  Funções internas — derivadas
// ---------------------------------------------------------------------------
//  Só as junções do catálogo de comandos, com uma regra para todos os canais —
//  uma fase no trifásico, ou o agregado:
//
//    P = P+ - P-       com P- = 0 onde não existe no mundo
//    S = S+ + S-       se o S+ existe no mundo (V1), com S- = 0 onde não existe
//    S = V x I         se não existe (V0)
//
//  Quem decide é o existeNoMundo de cada parcela, e não a versão HAN nem a
//  exportação: as listas do mundo já dizem o que se lê.
//
//  O S total do trifásico na V0 é a exceção: não há registo agregado de tensão
//  nem de corrente, e por isso é a soma das três fases.
//
//  Cada derivada nasce com o instante mais recente dos pais, e fica vazia se
//  algum deles estiver vazio. NÃO HÁ CORREÇÕES: o que se mostra é o que o
//  contador leu. Na V0 o S pode ficar abaixo do |P|, porque a corrente só tem
//  uma casa decimal, e é isso que se mostra.

//  O P de um canal.
static void codecDerivarPotenciaAtiva(uint16_t idImportada, uint16_t idExportada,
                                      uint16_t destino) {
  int64_t mais = 0, instante = 0;
  if (!codecObter(idImportada, mais, instante)) {
    codecEsvaziar(destino);
    return;
  }

  int64_t menos = 0;
  if (codecExiste(idExportada)) {
    int64_t instanteDoMenos = 0;
    if (!codecObter(idExportada, menos, instanteDoMenos)) {
      codecEsvaziar(destino);
      return;
    }
    instante = codecMaisRecente(instante, instanteDoMenos);
  }

  codecDefinir(destino, mais - menos, instante);
}

//  O S de um canal: soma das parcelas lidas, ou V x I quando não as há.
//
//  Décimas de V vezes décimas de A dão centésimos de VA, e arredonda-se ao VA
//  POR EXCESSO: 972,01 VA é 973. Os registos não têm sinal, portanto o produto
//  também não.
static void codecDerivarAparente(uint16_t idImportada, uint16_t idExportada,
                                 uint16_t idTensao, uint16_t idCorrente,
                                 uint16_t destino) {
  if (codecExiste(idImportada)) {
    int64_t mais = 0, instante = 0;
    if (!codecObter(idImportada, mais, instante)) {
      codecEsvaziar(destino);
      return;
    }

    int64_t menos = 0;
    if (codecExiste(idExportada)) {
      int64_t instanteDoMenos = 0;
      if (!codecObter(idExportada, menos, instanteDoMenos)) {
        codecEsvaziar(destino);
        return;
      }
      instante = codecMaisRecente(instante, instanteDoMenos);
    }

    codecDefinir(destino, mais + menos, instante);
    return;
  }

  int64_t v = 0, instanteDoV = 0, i = 0, instanteDoI = 0;
  if (!codecObter(idTensao, v, instanteDoV) || !codecObter(idCorrente, i, instanteDoI)) {
    codecEsvaziar(destino);
    return;
  }
  codecDefinir(destino, (v * i + 99LL) / 100LL, codecMaisRecente(instanteDoV, instanteDoI));
}

//  Soma de três, com o instante mais recente. Falso se algum estiver vazio.
static bool codecSomarTres(uint16_t a, uint16_t b, uint16_t c,
                           int64_t& soma, int64_t& instante) {
  int64_t va = 0, ia = 0, vb = 0, ib = 0, vc = 0, ic = 0;
  if (!codecObter(a, va, ia) || !codecObter(b, vb, ib) || !codecObter(c, vc, ic)) {
    return false;
  }
  soma     = va + vb + vc;
  instante = codecMaisRecente(ia, codecMaisRecente(ib, ic));
  return true;
}

static void codecDefinirSoma(uint16_t a, uint16_t b, uint16_t c, uint16_t destino) {
  int64_t soma = 0, instante = 0;
  if (codecSomarTres(a, b, c, soma, instante)) codecDefinir(destino, soma, instante);
  else                                         codecEsvaziar(destino);
}

static void codecDerivarMonofasico() {
  codecDerivarPotenciaAtiva(GRANDEZA_POTENCIA_ATIVA_IMPORTADA,
                            GRANDEZA_POTENCIA_ATIVA_EXPORTADA,
                            GRANDEZA_DERIVADA_POTENCIA_ATIVA);

  codecDerivarAparente(GRANDEZA_APARENTE_IMPORTADA, GRANDEZA_APARENTE_EXPORTADA,
                       GRANDEZA_TENSAO_L1, GRANDEZA_CORRENTE_L1,
                       GRANDEZA_DERIVADA_APARENTE);
}

static void codecDerivarTrifasico() {
  // --- por fase ------------------------------------------------------------
  codecDerivarPotenciaAtiva(GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L1,
                            GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L1,
                            GRANDEZA_DERIVADA_POTENCIA_ATIVA_L1);
  codecDerivarPotenciaAtiva(GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L2,
                            GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L2,
                            GRANDEZA_DERIVADA_POTENCIA_ATIVA_L2);
  codecDerivarPotenciaAtiva(GRANDEZA_POTENCIA_ATIVA_IMPORTADA_L3,
                            GRANDEZA_POTENCIA_ATIVA_EXPORTADA_L3,
                            GRANDEZA_DERIVADA_POTENCIA_ATIVA_L3);

  codecDerivarAparente(GRANDEZA_APARENTE_IMPORTADA_L1, GRANDEZA_APARENTE_EXPORTADA_L1,
                       GRANDEZA_TENSAO_L1, GRANDEZA_CORRENTE_L1,
                       GRANDEZA_DERIVADA_APARENTE_L1);
  codecDerivarAparente(GRANDEZA_APARENTE_IMPORTADA_L2, GRANDEZA_APARENTE_EXPORTADA_L2,
                       GRANDEZA_TENSAO_L2, GRANDEZA_CORRENTE_L2,
                       GRANDEZA_DERIVADA_APARENTE_L2);
  codecDerivarAparente(GRANDEZA_APARENTE_IMPORTADA_L3, GRANDEZA_APARENTE_EXPORTADA_L3,
                       GRANDEZA_TENSAO_L3, GRANDEZA_CORRENTE_L3,
                       GRANDEZA_DERIVADA_APARENTE_L3);

  // --- totais: lidos dos agregados -----------------------------------------
  codecDerivarPotenciaAtiva(GRANDEZA_POTENCIA_ATIVA_IMPORTADA,
                            GRANDEZA_POTENCIA_ATIVA_EXPORTADA,
                            GRANDEZA_DERIVADA_POTENCIA_ATIVA);

  //  Na V0 não há S agregado: soma das fases, cada uma já arredondada, para o
  //  total bater com o que se mostra por fase.
  if (codecExiste(GRANDEZA_APARENTE_IMPORTADA)) {
    codecDerivarAparente(GRANDEZA_APARENTE_IMPORTADA, GRANDEZA_APARENTE_EXPORTADA, 0, 0,
                         GRANDEZA_DERIVADA_APARENTE);
  } else {
    codecDefinirSoma(GRANDEZA_DERIVADA_APARENTE_L1, GRANDEZA_DERIVADA_APARENTE_L2,
                     GRANDEZA_DERIVADA_APARENTE_L3, GRANDEZA_DERIVADA_APARENTE);
  }
}

static void codecCalcularDerivadas() {
  if (codecIndiceDaLista == CODEC_SEM_LISTA) return;

  if (codecAssinaturaLigacao == LIGACAO_TRIFASICA) codecDerivarTrifasico();
  else                                             codecDerivarMonofasico();
}

// ---------------------------------------------------------------------------
//  Publicação
// ---------------------------------------------------------------------------

static void codecPublicar() {
  codecCopia.situacaoDaLista     = codecSituacao;
  codecCopia.codigoDaUltimaFalha = codecCodigoDaUltimaFalha;

  int64_t segundos = 0;
  const bool aEsperar = (codecSituacao == LISTA_FALHOU ||
                         codecSituacao == LISTA_BASE_CHEIA) &&
                        codecPasso == CODEC_PASSO_LIVRE;
  const int64_t agora = agoraEmMs();
  if (aEsperar && codecProximaTentativaEmMs > agora) {
    segundos = (codecProximaTentativaEmMs - agora + 999LL) / 1000LL;
  }
  codecCopia.segundosAteNovaTentativa = segundos;

  codecMundoPublicar(codecCopia);
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void codecTarefa(void* /*parametro*/) {
  codecIniciarGrandezas();
  codecAutoverificarCatalogo();

  for (;;) {
    EstadoMundo mundo = {};   // falso no estaApurado até haver mundo
    mundoLer(mundo);

    //  1. a lista da Base. Trata também do caso sem mundo, e prepara as
    //     grandezas quando o mundo muda.
    codecReconciliar(mundo);

    //  2. o /api/data: pede ou colhe e descodifica.
    if (mundo.estaApurado && codecIndiceDaLista != CODEC_SEM_LISTA) {
      codecTratarDados();
    }

    //  3. expirar o que apodreceu — mesmo quando o 2 falha.
    codecExpirar();

    //  4. as derivadas, DEPOIS da expiração, para ficarem vazias logo que um
    //     pai morra.
    codecCalcularDerivadas();

    //  5. publicar de UMA VEZ — sempre, para a situação da lista se ver.
    codecPublicar();

    const bool comPedido = (codecPasso != CODEC_PASSO_LIVRE) ||
                           (codecBilheteDosDados != BILHETE_RECUSADO);
    vTaskDelay(pdMS_TO_TICKS(comPedido ? CODEC_CADENCIA_COM_PEDIDO_MS
                                       : CODEC_CADENCIA_PARADA_MS));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

static const char* codecNomeDaSituacao(SituacaoDaListaDaBase s) {
  switch (s) {
    case LISTA_POR_ARRANCAR:     return "por arrancar";
    case LISTA_A_AGUARDAR_MUNDO: return "a aguardar mundo";
    case LISTA_MUNDO_SEM_LISTA:  return "mundo sem lista";
    case LISTA_A_RECONCILIAR:    return "a reconciliar";
    case LISTA_ACERTADA:         return "acertada";
    case LISTA_BASE_CHEIA:       return "base cheia";
    case LISTA_FALHOU:           return "falhou";
    default:                     return "desconhecida";
  }
}

static const char* codecNomeDoCanal(uint8_t canal) {
  switch (canal) {
    case CODEC_CANAL_POR_SABER:     return "por saber";
    case CODEC_CANAL_BOM:           return "bom";
    case CODEC_CANAL_SEM_TRANSACAO: return "sem transacao";
    case CODEC_CANAL_RECUSADO:      return "recusado";
    default:                        return "desconhecido";
  }
}

// ---------------------------------------------------------------------------
//  O relógio cru, para o diagnóstico
// ---------------------------------------------------------------------------
//  A leitura do relógio do contador tal como chegou, para se conferir na
//  bancada. Sai no diagnóstico desta tarefa, num objeto próprio: é o que o
//  codec recebeu, e não uma grandeza.

//  Um campo do relógio para a bancada: em decimal, com os zeros à esquerda que
//  a largura pede, se estiver dentro da gama; em hexadecimal se não estiver.
//  Assim um 0xFF lê-se como 0xFF e não como "255", que passava por um número.
static void codecCampoDoRelogio(uint16_t valor, uint16_t minimo, uint16_t maximo,
                                uint8_t largura, char* destino, size_t tamanho) {
  if (valor >= minimo && valor <= maximo) {
    snprintf(destino, tamanho, "%0*u", (int)largura, (unsigned)valor);
  } else {
    snprintf(destino, tamanho, (largura > 2) ? "0x%04X" : "0x%02X", (unsigned)valor);
  }
}

static const char* codecNomeDoDiaDaSemana(uint8_t dia) {
  switch (dia) {   // como o DLMS: 1 = segunda .. 7 = domingo
    case 1:  return "seg";
    case 2:  return "ter";
    case 3:  return "qua";
    case 4:  return "qui";
    case 5:  return "sex";
    case 6:  return "sab";
    case 7:  return "dom";
    default: return "?";
  }
}

//  A leitura do relógio TAL COMO O CONTADOR A MANDOU, campo a campo. Não se
//  julga nada: os valores fora da gama mostram-se em hexadecimal, e é o
//  relogio que decide se a leitura serve — o diagnóstico dele diz se a
//  aceitou. Aqui é para se conferir na bancada o que chegou.
static void codecEscreverRelogio(Escritor& e, const LeituraDoRelogio& r,
                                 int64_t agora) {
  abrirObjeto(e, "relogio do contador");
  if (r.instanteEmMs == 0) {
    escreverAusente(e, "leitura");
    fecharObjeto(e);
    return;
  }

  char ano[8], mes[6], dia[6], semana[6], hora[6], minuto[6], segundo[6], centesimos[6];
  codecCampoDoRelogio(r.ano, 2000, 2099, 4, ano, sizeof(ano));
  codecCampoDoRelogio(r.mes, 1, 12, 2, mes, sizeof(mes));
  codecCampoDoRelogio(r.dia, 1, 31, 2, dia, sizeof(dia));
  codecCampoDoRelogio(r.diaDaSemana, 1, 7, 1, semana, sizeof(semana));
  codecCampoDoRelogio(r.hora, 0, 23, 2, hora, sizeof(hora));
  codecCampoDoRelogio(r.minuto, 0, 59, 2, minuto, sizeof(minuto));
  codecCampoDoRelogio(r.segundo, 0, 59, 2, segundo, sizeof(segundo));
  codecCampoDoRelogio(r.centesimos, 0, 99, 2, centesimos, sizeof(centesimos));

  char texto[64];
  snprintf(texto, sizeof(texto), "%s-%s-%s", ano, mes, dia);
  escreverTexto(e, "data", texto);

  snprintf(texto, sizeof(texto), "%s (%s)", semana,
           codecNomeDoDiaDaSemana(r.diaDaSemana));
  escreverTexto(e, "dia da semana", texto);

  snprintf(texto, sizeof(texto), "%s:%s:%s.%s", hora, minuto, segundo, centesimos);
  escreverTexto(e, "hora legal", texto);

  //  O 0xFF tem de se ver antes do bit de verão, porque também o tem ligado.
  //  Os bits 0 e 1 são o inválido e o duvidoso; mostram-se para se ver porque
  //  é que o relogio recusou.
  const uint8_t estado = r.estadoCru;
  const char*   epoca  = (estado == 0xFF)   ? "nao especificado"
                         : (estado & 0x80)  ? "verao"
                                            : "inverno";
  snprintf(texto, sizeof(texto), "0x%02X %s%s%s", (unsigned)estado, epoca,
           (estado != 0xFF && (estado & 0x01)) ? ", invalido" : "",
           (estado != 0xFF && (estado & 0x02)) ? ", duvidoso" : "");
  escreverTexto(e, "estado (cru)", texto);

  if (r.desvioCru == 0x8000) {
    escreverTexto(e, "desvio (cru)", "0x8000 nao especificado");
  } else {
    snprintf(texto, sizeof(texto), "0x%04X (%d min)", (unsigned)r.desvioCru,
             (int)(int16_t)r.desvioCru);
    escreverTexto(e, "desvio (cru)", texto);
  }

  char idade[LARGURA_DA_DURACAO];
  formatarDuracao(agora - r.instanteEmMs, idade, sizeof(idade));
  escreverTexto(e, "idade", idade);
  fecharObjeto(e);
}

// ---------------------------------------------------------------------------
//  As grandezas, para quem as mostra
// ---------------------------------------------------------------------------
//  Só as que existem neste mundo, pela ordem da tabela: primeiro as primárias,
//  depois as derivadas. Uma que exista e não tenha valor sai vazia.
//
//  Copiam-se todas dentro do consultar, para os valores serem da mesma
//  publicação — uma derivada lida noutra publicação que não a dos pais não se
//  confere —, e mostram-se fora da tranca: o escritor pode demorar, e quem
//  publica não pode ficar à espera dele. A cópia leva só o valor e o instante,
//  ~720 B; o existir no mundo vai num conjunto de bits.
//
//  O período do contador é um código, e por isso leva texto: o nome sai da
//  erse, que é onde os períodos estão escritos. O registo tem um byte, portanto
//  o corte para uint8_t não perde nada.
static_assert(sizeof(CODEC_GRANDEZAS) / sizeof(CODEC_GRANDEZAS[0]) <= 64,
              "o conjunto de bits do codecMostrarGrandezas so tem 64 lugares");

//  NO MONOFÁSICO HÁ UMA FASE SÓ, e o "(L1)" no rótulo não diz nada a quem lê.
//  Estas linhas substituem as da tabela quando a ligação é monofásica; no
//  trifásico, ou com o mundo por apurar, mostra-se a tabela tal como está.
//
//  SÓ MUDA O RÓTULO. A chave fica a mesma — é por ela, em resumo, que o ecrã
//  guarda a escolha do cliente — e as marcas e a escala também. Isso confere-se
//  em compilação, contra a linha da tabela com o mesmo identificador.
static constexpr CodecGrandeza CODEC_ROTULOS_DO_MONOFASICO[] = {
    {GRANDEZA_TENSAO_L1,   {"tensao l1",   "Tensão",   MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "V"}},
    {GRANDEZA_CORRENTE_L1, {"corrente l1", "Corrente", MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 1, "A"}}};

static_assert(
    [] {
      auto mesmoTexto = [](const char* a, const char* b) {
        while (*a != '\0' && *a == *b) {
          a++;
          b++;
        }
        return *a == *b;
      };
      for (const CodecGrandeza& m : CODEC_ROTULOS_DO_MONOFASICO) {
        bool achada = false;
        for (const CodecGrandeza& g : CODEC_GRANDEZAS) {
          if (g.identificador != m.identificador) continue;
          if (!mesmoTexto(g.campo.chave, m.campo.chave) || g.campo.marcas != m.campo.marcas ||
              g.campo.forma != m.campo.forma || g.campo.casas != m.campo.casas ||
              !mesmoTexto(g.campo.unidade, m.campo.unidade)) {
            return false;
          }
          achada = true;
        }
        if (!achada) return false;
      }
      return true;
    }(),
    "uma linha do CODEC_ROTULOS_DO_MONOFASICO muda mais do que o rotulo");

//  O descritor a usar para a posição p: o da tabela, ou o do monofásico.
static const DescritorDeCampo& codecDescritorAMostrar(uint8_t p, bool monofasico) {
  if (monofasico) {
    for (const CodecGrandeza& m : CODEC_ROTULOS_DO_MONOFASICO) {
      if (m.identificador == CODEC_GRANDEZAS[p].identificador) return m.campo;
    }
  }
  return CODEC_GRANDEZAS[p].campo;
}

static void codecMostrarGrandezas(Escritor& e) {
  int64_t  valores[CODEC_NUMERO_DE_GRANDEZAS]    = {};
  int64_t  instantes[CODEC_NUMERO_DE_GRANDEZAS]  = {};
  uint64_t existemNoMundo = 0;

  EstadoMundo mundo = {};   // estaApurado falso até haver retrato
  mundoLer(mundo);
  const bool monofasico = mundo.estaApurado && mundo.ligacao == LIGACAO_MONOFASICA;

  codecEstado.consultar([&](const EstadoCodecMundo& estado) {
    for (uint8_t p = 0; p < estado.numeroDeGrandezas && p < CODEC_NUMERO_DE_GRANDEZAS;
         p++) {
      const GrandezaDoCodec& g = estado.grandezas[p];
      if (!g.existeNoMundo) continue;
      existemNoMundo |= (1ULL << p);
      valores[p]   = g.valor;
      instantes[p] = g.instanteEmMs;
    }
  });

  for (uint8_t p = 0; p < CODEC_NUMERO_DE_GRANDEZAS; p++) {
    if ((existemNoMundo & (1ULL << p)) == 0) continue;
    const DescritorDeCampo& d   = codecDescritorAMostrar(p, monofasico);
    const bool              tem = (instantes[p] != 0);
    const char* texto = nullptr;
    if (tem && d.forma == FORMA_CODIGO) {
      texto = erseNomeDoPeriodo((Periodo)(uint8_t)valores[p]);
    }
    mostrarCampo(e, d, tem, valores[p], texto, instantes[p]);
  }
}

//  Primeiro as grandezas, pela função de baixo; depois conta, que é o que diz
//  se a descodificação está viva, e mostra o relógio cru.
//
//  Copia só o que escreve: o estado inteiro são ~1,3 KB, e aterravam na pilha
//  de quem pergunta.
void codecMundoMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, codecHandle, PILHA_DO_CODEC);
  codecMostrarGrandezas(e);

  SituacaoDaListaDaBase situacao = LISTA_POR_ARRANCAR;
  int32_t codigoDaFalha = 0;
  int64_t segundos      = 0;
  uint8_t conhecidas = 0, noMundo = 0, comValor = 0;
  bool    temRelogio = false;
  LeituraDoRelogio relogio = {};

  codecEstado.consultar([&](const EstadoCodecMundo& s) {
    situacao      = s.situacaoDaLista;
    codigoDaFalha = s.codigoDaUltimaFalha;
    segundos      = s.segundosAteNovaTentativa;
    conhecidas    = s.numeroDeGrandezas;
    temRelogio    = (s.relogio.instanteEmMs != 0);
    relogio       = s.relogio;
    for (uint8_t i = 0; i < s.numeroDeGrandezas; i++) {
      if (!s.grandezas[i].existeNoMundo) continue;
      noMundo++;
      if (s.grandezas[i].instanteEmMs != 0) comValor++;
    }
  });

  escreverTexto(e, "lista da base", codecNomeDaSituacao(situacao));

  //  Lido de outra tarefa: um uint8_t lê-se de uma vez.
  const uint8_t indice = codecIndiceDaLista;
  if (indice != CODEC_SEM_LISTA && indice < CODEC_NUMERO_DE_LISTAS) {
    escreverTexto(e, "lista do mundo", CODEC_LISTAS_DOS_MUNDOS[indice].nome);
    escreverInteiro(e, "entradas desejadas",
                    (int64_t)CODEC_LISTAS_DOS_MUNDOS[indice].numeroDeEntradas);
  } else {
    escreverAusente(e, "lista do mundo");
    escreverInteiro(e, "entradas desejadas", 0);
  }

  if (codigoDaFalha != 0) {
    escreverInteiro(e, "codigo da ultima falha", (int64_t)codigoDaFalha);
  } else {
    escreverAusente(e, "codigo da ultima falha");
  }
  escreverInteiro(e, "nova tentativa em (s)", segundos);

  //  Os contadores dos dados lêem-se de outra tarefa: 32 bits de uma vez.
  escreverInteiro(e, "dados respondidos", (int64_t)codecDadosRespondidos);
  escreverInteiro(e, "dados falhados", (int64_t)codecDadosFalhados);
  const int32_t codigoDosDados = codecUltimoCodigoDosDados;
  if (codigoDosDados != 0) {
    escreverInteiro(e, "ultimo codigo dos dados", (int64_t)codigoDosDados);
  } else {
    escreverAusente(e, "ultimo codigo dos dados");
  }

  //  Lido de outra tarefa: um uint8_t lê-se de uma vez.
  escreverTexto(e, "canal dos dados", codecNomeDoCanal(codecCanalDosDados));

  //  Lido de outra tarefa: um bool lê-se de uma vez.
  escreverBooleano(e, "contador em silencio", codecContadorEmSilencio);
  escreverBooleano(e, "relogio com leitura", temRelogio);
  escreverInteiro(e, "grandezas conhecidas", (int64_t)conhecidas);
  escreverInteiro(e, "existem neste mundo", (int64_t)noMundo);
  escreverInteiro(e, "com valor", (int64_t)comValor);
  escreverInteiro(e, "vazias ou expiradas", (int64_t)(noMundo - comValor));

  codecEscreverRelogio(e, relogio, agoraEmMs());
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. Registam-se no criar, mais
//  abaixo. São puros: só o valor, sem estados nem trancas, porque correm na
//  tarefa de quem pede a lista. Sem acentos, que isto sai pela série.
//
//  OS SETE DAS TRAMAS SÃO NEUTROS. A sondagem_mundo usa os mesmos códigos com
//  o REGISTO no lugar do número da trama, e o valor sozinho não diz qual dos
//  dois foi: "28002" tanto é a MX_28 como o registo 0x001C. O texto dá as duas
//  leituras e quem lê escolhe — a sondagem só corre no arranque e na revisão
//  das 03:07, e é isso que normalmente desempata.

static const char* codecNomeDoResultado(int32_t resultado) {
  switch (resultado) {
    case TRAMA_VALIDA:                 return "valida";
    case TRAMA_EXCECAO:                return "excecao";
    case TRAMA_SEM_TEXTO:              return "sem texto";
    case TRAMA_HEXADECIMAL_INVALIDO:   return "hexadecimal invalido";
    case TRAMA_CURTA:                  return "curta";
    case TRAMA_LONGA:                  return "longa";
    case TRAMA_CRC_INVALIDO:           return "crc invalido";
    case TRAMA_COMPRIMENTO_INCOERENTE: return "comprimento incoerente";
    case TRAMA_ENDERECO_INESPERADO:    return "endereco inesperado";
    case TRAMA_FUNCAO_INESPERADA:      return "funcao inesperada";
    default:                           return "?";
  }
}

//  Os códigos de exceção do Modbus.
static const char* codecNomeDaExcecao(int32_t codigo) {
  switch (codigo) {
    case 0x01: return "funcao ilegal";
    case 0x02: return "endereco ilegal";
    case 0x03: return "valor ilegal";
    case 0x04: return "falha no escravo";
    case 0x05: return "confirmacao";
    case 0x06: return "escravo ocupado";
    case 0x08: return "erro de paridade";
    case 0x0A: return "gateway sem caminho";
    case 0x0B: return "gateway sem resposta";
    default:   return "?";
  }
}

//  O início comum dos sete: a trama ou o registo, pelas duas leituras.
static void codecEscreverTrama(int32_t numero, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "MX_%02ld ou reg 0x%04lX", (long)numero,
           (unsigned long)numero);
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
    snprintf(destino, tamanho, "contador voltou a responder");
    return;
  }
  codecEscreverTrama(valor / 1000, destino, tamanho);
}

static void codecTraduzirComprimento(int32_t valor, char* destino, size_t tamanho) {
  char trama[32];
  codecEscreverTrama(valor / 1000, trama, sizeof(trama));
  snprintf(destino, tamanho, "%s, %ld B", trama, (long)(valor % 1000));
}

static void codecTraduzirMalFormada(int32_t valor, char* destino, size_t tamanho) {
  char trama[32];
  codecEscreverTrama(valor / 1000, trama, sizeof(trama));
  snprintf(destino, tamanho, "%s, %s", trama, codecNomeDoResultado(valor % 1000));
}

static void codecTraduzirExcecao(int32_t valor, char* destino, size_t tamanho) {
  char trama[32];
  codecEscreverTrama(valor / 1000, trama, sizeof(trama));
  snprintf(destino, tamanho, "%s, %02ld %s", trama, (long)(valor % 1000),
           codecNomeDaExcecao(valor % 1000));
}

static void codecTraduzirAcertada(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 0) snprintf(destino, tamanho, "conferida, sem alteracoes");
  else            snprintf(destino, tamanho, "%ld entradas mudadas", (long)valor);
}

//  O codigoDaUltimaFalha, por gama, como está escrito no tipos.h. Os do
//  transporte têm o nome na base.
//
//  O -200 já não se regista, mas os logs ficam na flash: uma entrada antiga
//  continua a ler-se pelo que queria dizer.
static void codecTraduzirRecusada(int32_t valor, char* destino, size_t tamanho) {
  const char* nome = nullptr;
  switch (valor) {
    case 400:                     nome = "pedido invalido"; break;
    case 500:                     nome = "erro de armazenamento na base"; break;
    case -200:                    nome = "resposta ilegivel (registo antigo)"; break;
    case LISTA_NAO_CONFERE:       nome = "lista nao confere"; break;
    case LISTA_NAO_COUBE:         nome = "corpo nao coube"; break;
    case LISTA_SEM_RESPOSTA:      nome = "base nao devolveu a tempo"; break;
    case LISTA_FORMA_INESPERADA:  nome = "json sem o que o contrato garante"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::EmptyInput:
      nome = "json vazio"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::IncompleteInput:
      nome = "json incompleto"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::InvalidInput:
      nome = "json invalido"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::NoMemory:
      nome = "json sem memoria"; break;
    case LISTA_JSON_ILEGIVEL - DeserializationError::TooDeep:
      nome = "json demasiado fundo"; break;
    default:                      nome = baseNomeDoCodigo((int)valor); break;
  }
  if (nome != nullptr)  snprintf(destino, tamanho, "%s", nome);
  else if (valor > 0)   snprintf(destino, tamanho, "http %ld", (long)valor);
}

//  Os mesmos códigos da lista recusada; o 200 é o fim da recusa.
static void codecTraduzirDadosRecusados(int32_t valor, char* destino, size_t tamanho) {
  if (valor == 200) {
    snprintf(destino, tamanho, "voltaram a ser aceites");
    return;
  }
  codecTraduzirRecusada(valor, destino, tamanho);
}

//  O índice no catálogo é o número do name menos um.
static void codecTraduzirCatalogo(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "MX_%02ld", (long)(valor + 1));
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void codecMundoCriar() {
  codecEstado.iniciar();

  logsRegistarTradutor(LOG_CONTADOR_EM_SILENCIO,       codecTraduzirTrama);
  logsRegistarTradutor(LOG_CRC_ERRADO,                 codecTraduzirTrama);
  logsRegistarTradutor(LOG_COMPRIMENTO_ERRADO,         codecTraduzirComprimento);
  logsRegistarTradutor(LOG_VALOR_EXPIROU,              codecTraduzirTrama);
  logsRegistarTradutor(LOG_VALOR_VOLTOU,               codecTraduzirVoltou);
  logsRegistarTradutor(LOG_RESPOSTA_MAL_FORMADA,       codecTraduzirMalFormada);
  logsRegistarTradutor(LOG_EXCECAO_MODBUS,             codecTraduzirExcecao);
  logsRegistarTradutor(LOG_LISTA_DA_BASE_ACERTADA,     codecTraduzirAcertada);
  logsRegistarTradutor(LOG_LISTA_DA_BASE_RECUSADA,     codecTraduzirRecusada);
  logsRegistarTradutor(LOG_TRAMA_DO_CATALOGO_INVALIDA, codecTraduzirCatalogo);
  logsRegistarTradutor(LOG_DADOS_DA_BASE_RECUSADOS,    codecTraduzirDadosRecusados);

  xTaskCreatePinnedToCore(codecTarefa, "codec_mundo", PILHA_DO_CODEC, nullptr,
                          PRIORIDADE_DO_CODEC, &codecHandle, NUCLEO_DO_CODEC);
}
