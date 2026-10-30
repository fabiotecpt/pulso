// ============================================================================
//  sondagem_mundo.ino — Retrato do contador
//
//  PAPEL
//    Corre no arranque. Pede à base o que precisa, interpreta as respostas e
//    escreve o estado_mundo. Insiste até concluir; depois dorme.
//
//    Não se limita a determinar mono ou tri, com ou sem exportação: apura tudo
//    o que o contador sabe sobre si próprio e que o produto precisa de saber —
//    potência contratada, ciclo horário, versão do protocolo HAN.
//
//    NADA DISTO VAI PARA A CONFIGURAÇÃO: o contador é a fonte da verdade, e o
//    cliente não configura o que o contador já diz.
//
//  ESCREVE   estado_mundo
//  MOSTRA    o retrato em seis grandezas, para a API; a potência contratada
//            também para o ecrã
//  CHAMA     base
//            reiniciar, quando o mundo muda
//  LÊ        estado_rede, para saber se já há para onde perguntar
//            estado_tempo, e só para carimbar o retrato
//
//  A ÚNICA EXCEÇÃO AO CODEC_MUNDO DETER TODA A DESCODIFICAÇÃO
//    Tem comandos e descodificação PRÓPRIOS, porque corre antes de haver mundo
//    e não pode usar uma tarefa que precisa de saber qual é. Sabe descodificar
//    o que precisa para concluir o mundo, e mais nada.
//
//    Isto é deliberado e não é duplicação a corrigir: são cinco tramas e a
//    alternativa era o codec depender de si próprio.
//
//  CADÊNCIA
//    Interior. Não pergunta nada enquanto o estado_rede não tiver endereço da
//    Base: sem endereço não há falha nenhuma para contar, e uma escada que
//    subisse por isso chegava aos minutos antes de a primeira pergunta ser
//    sequer possível — foi o que aconteceu em hardware, com quarenta segundos
//    parados depois de a Base já ter aparecido.
//
//    Com endereço, insiste com recuo até cinco minutos. Depois de concluir, revê uma
//    vez por dia às 03:07 UTC — hora escolhida por não ser múltiplo de cinco
//    minutos, e portanto não coincidir com fronteira de quarto de hora, de
//    tarifa nem de dia. Sem hora fidedigna, revê 24 h depois por tempo de vida.
//
//    UMA REVISÃO QUE FALHE NÃO APAGA O RETRATO ANTERIOR. Publica-se só quando
//    o retrato novo estiver completo; até lá vale o que já lá estava. Uma Base
//    a reiniciar às três da manhã não pode deixar o ecrã em branco.
//
//    Se o cliente quiser dados frescos, reinicia o produto.
//
//  UM MUNDO QUE MUDA REINICIA O PRODUTO
//    Se a revisão der pelo contador diferente — em qualquer campo do retrato,
//    a potência contratada incluída —, o mundo NÃO muda em execução. Faz-se
//    isto, por esta ordem:
//      1. regista-se a mudança, com a máscara do que mudou;
//      2. despublica-se o retrato: o estaApurado volta a falso, o que para as
//         leituras do codec_mundo e tudo o que delas depende. Ficar no retrato
//         velho era continuar a ler e a acumular num mundo que já não é este;
//      3. pede-se o reinício, deixando a mesma linha de log para o arranque
//         seguinte, porque o anel perde-se;
//      4. a tarefa fica parada à espera do corte. Se o pedido se perder,
//         volta a pedir de 30 em 30 s enquanto ninguém anunciar o reinício.
//    No arranque seguinte o mundo apura-se do princípio, sem comparação
//    nenhuma: não há como entrar num ciclo de reinícios.
//
//  O QUE É RESPOSTA E O QUE NÃO É
//    Só uma resposta do contador define o mundo. O silêncio não define nada, e
//    repete-se. Nas duas sondas pela recusa só a exceção 02 — endereço ilegal,
//    "esse registo não existe" — é resposta. As outras exceções são o contador
//    a dizer que não pode responder agora (ocupado, falha interna) e não dizem
//    nada sobre o que ele é: são falha, e repetem-se.
//
//  O RETRATO É TUDO OU NADA
//    Meio mundo publicado é pior do que nenhum, porque quem lê não tem como o
//    distinguir. As sondas que correm bem ficam guardadas e não se repetem —
//    repete-se só o que falta — mas nada sai daqui antes de as cinco estarem
//    feitas.
// ============================================================================

#include "tipos.h"

static TaskHandle_t sondagemHandle = nullptr;

// ---------------------------------------------------------------------------
//  Cadência
// ---------------------------------------------------------------------------

static const int64_t SONDAGEM_ESPERA_INICIAL_MS   = 5000;
static const int64_t SONDAGEM_ESPERA_MAXIMA_MS    = 300000;   // teto: 5 min
static const int64_t SONDAGEM_ESPERA_PELA_BASE_MS = 8000;     // por trama

//  As cadências da tarefa: à espera de endereço, com passagem aberta, e
//  apurada à espera da revisão. E o passo com que se colhe a resposta da base.
static const int64_t SONDAGEM_CADENCIA_SEM_ENDERECO_MS = 1000;
static const int64_t SONDAGEM_CADENCIA_A_SONDAR_MS     = 200;
static const int64_t SONDAGEM_CADENCIA_APURADA_MS      = 1000;
static const int64_t SONDAGEM_PASSO_DA_COLHEITA_MS     = 10;

//  03:07 UTC. Fora de qualquer múltiplo de cinco minutos, de propósito.
static const int64_t SONDAGEM_HORA_DA_REVISAO_EM_SEGUNDOS = 3LL * 3600LL + 7LL * 60LL;
static const int64_t SONDAGEM_SEGUNDOS_POR_DIA             = 86400LL;
static const int64_t SONDAGEM_REVISAO_SEM_HORA_MS          = 24LL * 3600LL * 1000LL;

//  Com o reinício pedido e ainda ninguém a anunciá-lo, de quanto em quanto
//  tempo se volta a pedir. Cobre um pedido perdido com a fila cheia.
static const int64_t SONDAGEM_INSISTENCIA_DO_REINICIO_MS = 30000LL;

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoMundo> sondagemEstado;

void mundoLer(EstadoMundo& destino) { sondagemEstado.ler(destino); }

static void mundoPublicar(const EstadoMundo& novo) { sondagemEstado.publicar(novo); }

// ---------------------------------------------------------------------------
//  Tramas próprias da sondagem
// ---------------------------------------------------------------------------
//  Só as que fazem falta para concluir o mundo. As tramas do trabalho normal
//  vivem no codec_mundo e não entram aqui.
//
//  O hexadecimal está escrito à mão COM O CRC JÁ CALCULADO: são cinco tramas
//  fixas, e calcular em execução o que nunca muda era gastar tempo para chegar
//  sempre ao mesmo número. Conferidas contra o contador na bancada.
//
//  As duas últimas são perguntas cuja RECUSA é a resposta: um registo por fase
//  que não existe e um registo de exportação que não existe devolvem exceção
//  02, e é assim que se sabe que o contador é monofásico e que não exporta.

static const uint8_t SONDAGEM_ENDERECO_DO_CONTADOR = 0x01;
static const uint8_t SONDAGEM_FUNCAO_DE_LEITURA    = 0x04;

//  A única exceção que é resposta: endereço ilegal, o registo não existe.
static const uint8_t SONDAGEM_EXCECAO_ENDERECO_ILEGAL = 0x02;

//  Índices na tabela. Não é enum porque um enum declarado num .ino não pode
//  aparecer em assinatura nenhuma, nem de função static — regra do projeto.
static const uint8_t SONDA_STATUS      = 0;
static const uint8_t SONDA_CALENDARIO  = 1;
static const uint8_t SONDA_POTENCIA    = 2;
static const uint8_t SONDA_TRIFASICO   = 3;
static const uint8_t SONDA_EXPORTACAO  = 4;
static const uint8_t SONDAGEM_NUMERO_DE_SONDAS = 5;

struct SondagemTrama {
  uint16_t    registo;          // só para o log e para o diagnóstico
  const char* hexadecimal;      // trama completa, com CRC
  uint8_t     bytesEsperados;   // 0 = a resposta boa é a exceção
  bool        excecaoEResposta; // true: exceção 02 é informação, não avaria
  const char* nome;             // sai pela série, sem acentos
};

static const SondagemTrama SONDAGEM_TRAMAS[SONDAGEM_NUMERO_DE_SONDAS] = {
    {REGISTO_STATUS_CONTROL,              "010400090001e1c8", 2, false, "status control"},
    {REGISTO_CALENDARIO_ATIVO,            "0104000a000111c8", 6, false, "activity calendar"},
    {REGISTO_POTENCIA_CONTRATADA,         "01040012000191cf", 4, false, "potencia contratada"},
    {GRANDEZA_ENERGIA_ATIVA_IMPORTADA_L1, "0104001c0001f00c", 0, true,  "+A L1"},
    {GRANDEZA_ENERGIA_ATIVA_EXPORTADA,    "01040017000181ce", 0, true,  "-A"}};

// ---------------------------------------------------------------------------
//  Estado privado da passagem em curso
// ---------------------------------------------------------------------------
//  Uma "passagem" é uma tentativa de tirar o retrato completo. Enquanto está
//  aberta, o que já correu bem fica guardado no sondagemEmCurso e não se
//  repete; repete-se só o que falta.

static EstadoMundo sondagemEmCurso;
static bool        sondagemFeita[SONDAGEM_NUMERO_DE_SONDAS];
static bool        sondagemPassagemAberta = false;
static bool        sondagemEUmaRevisao    = false;

//  OS DOIS PRAZOS ATRAVESSAM A FRONTEIRA DA TAREFA: são escritos aqui e lidos
//  pelo diagnóstico, que corre na tarefa de quem pergunta. Num núcleo de 32
//  bits a leitura de um int64_t são duas instruções, e por isso escrevem-se e
//  leem-se sob este spinlock — a regra está junto do agoraEmMs(), no tipos.h.
//  A própria tarefa lê-os sem tranca: é a única que os escreve, e um leitor
//  não se atropela a si mesmo.
static portMUX_TYPE sondagemTrancaDosPrazos = portMUX_INITIALIZER_UNLOCKED;

static int64_t  sondagemProximaTentativaEmMillis = 0;
static int64_t  sondagemEsperaAtualEmMs          = SONDAGEM_ESPERA_INICIAL_MS;
static bool     sondagemJaAvisouQueFalhou        = false;

//  O endereço com que se estava a trabalhar. Se a rede redescobrir e este
//  mudar, o recuo acumulado deixou de ter fundamento e recomeça do princípio:
//  as falhas anteriores eram contra outra máquina.
static char sondagemEnderecoEmUso[16] = "";

static int64_t  sondagemProximaRevisaoEmMillis = 0;
static bool     sondagemRevisaoAncorada        = false;   // já foi presa à hora?

//  O mundo mudou e pediu-se o reinício. Lidos também pelo diagnóstico, noutra
//  tarefa: um bool e um int32_t leem-se de uma vez. A máscara escreve-se antes
//  da bandeira. O prazo da insistência é só desta tarefa.
static volatile bool sondagemReinicioPedido            = false;
static int32_t       sondagemMudancasQueReiniciam      = 0;
static int64_t       sondagemProximoPedidoDeReinicioEm = 0;

//  As únicas portas de escrita dos dois prazos. Dentro da tranca só se copia.
static void sondagemFixarProximaTentativa(int64_t instante) {
  portENTER_CRITICAL(&sondagemTrancaDosPrazos);
  sondagemProximaTentativaEmMillis = instante;
  portEXIT_CRITICAL(&sondagemTrancaDosPrazos);
}

static void sondagemFixarProximaRevisao(int64_t instante) {
  portENTER_CRITICAL(&sondagemTrancaDosPrazos);
  sondagemProximaRevisaoEmMillis = instante;
  portEXIT_CRITICAL(&sondagemTrancaDosPrazos);
}

// ---------------------------------------------------------------------------
//  Hora
// ---------------------------------------------------------------------------

//  As durações escrevem-se SÓ pela formatarDuracao do rotas.ino: uma forma
//  única em todo o produto.

static bool sondagemHoraAgora(int64_t& utc) {
  EstadoTempo tempo = {};   // existeHora falso até o relogio publicar
  relogioLer(tempo);

  if (!tempo.existeHora || tempo.utc == 0) return false;

  //  As duas pontas em agoraEmMs(), como manda o tipos.h.
  utc = tempo.utc + (agoraEmMs() - tempo.millisDoCarimbo) / 1000LL;
  return true;
}

// ---------------------------------------------------------------------------
//  Há para onde perguntar?
// ---------------------------------------------------------------------------

//  O endereço vem do estado_rede e não da configuração: o base_ip configurado
//  é só sobreposição — vazio quer dizer "descobre tu" —, e é a rede que sabe
//  qual dos dois está a valer. Vazio aqui significa que a descoberta ainda não
//  acabou, exatamente como no mDNS e na chave do túnel.
static bool sondagemHaEnderecoDaBase(char* destino, size_t capacidade) {
  EstadoRede rede = {};   // endereço vazio até a rede publicar
  redeLer(rede);

  if (rede.enderecoDaBase[0] == '\0') {
    if (destino != nullptr && capacidade > 0) destino[0] = '\0';
    return false;
  }

  if (destino != nullptr && capacidade > 0) {
    snprintf(destino, capacidade, "%s", rede.enderecoDaBase);
  }
  return true;
}

// ---------------------------------------------------------------------------
//  Conversa com a Base
// ---------------------------------------------------------------------------

//  Injeta uma trama na Base e devolve-a já validada.
//
//  POSSE DO CAMINHO: ao contrário de todas as outras rotas, esta monta-se em
//  execução. O buffer é local a ESTA função, e esta função só sai depois de
//  colher ou libertar — que é precisamente a regra que o PedidoHttp impõe.
//  Pedir aqui e colher noutro sítio mandava lixo, em silêncio.
//
//  O baseRespondeu separa duas coisas que saem as duas como TRAMA_SEM_TEXTO:
//  a Base a não responder — caixa cheia, prazo esgotado, código que não é 200,
//  JSON que não se lê — e o contador a não responder à Base, que é o "rx" a
//  null. Só a segunda é um facto sobre o contador e vai ao log como silêncio;
//  a primeira já é a rede e a base que a registam.
static ResultadoDaTrama sondagemPerguntarAoContador(const char* hexadecimal,
                                                    TramaModbus& trama,
                                                    bool& baseRespondeu) {
  baseRespondeu = false;

  char caminho[64];
  snprintf(caminho, sizeof(caminho), "%s%s", ROTA_DA_BASE_COMANDO_COM_CRC,
           hexadecimal);

  PedidoHttp aPedir;
  aPedir.metodo         = HTTP_GET;
  aPedir.caminho        = caminho;
  aPedir.corpo          = nullptr;
  aPedir.tamanhoDoCorpo = 0;
  aPedir.limiteEmMs     = 0;   // o da tarefa base

  const Bilhete bilhete = basePedir(aPedir);
  if (bilhete == BILHETE_RECUSADO) return TRAMA_SEM_TEXTO;

  RespostaHttp   resposta;
  bool           chegou  = false;
  const int64_t  comecou = agoraEmMs();

  while ((agoraEmMs() - comecou) < SONDAGEM_ESPERA_PELA_BASE_MS) {
    if (baseColher(bilhete, resposta)) { chegou = true; break; }
    vTaskDelay(pdMS_TO_TICKS(SONDAGEM_PASSO_DA_COLHEITA_MS));
  }

  if (!chegou) {
    //  Desistir é libertar: a tarefa base pode ainda estar a trabalhar o
    //  pedido, e o lugar só se larga quando ela responder.
    baseLibertar(bilhete);
    return TRAMA_SEM_TEXTO;
  }

  ResultadoDaTrama resultado = TRAMA_SEM_TEXTO;

  //  O corpo tem sempre a forma {"tx":"...","rx":"...","error":null}. O que
  //  interessa é o "rx", e interessa distinguir texto de null: null é o
  //  contador a não responder, e cai direito em TRAMA_SEM_TEXTO.
  trama.resultado = TRAMA_SEM_TEXTO;

  if (resposta.codigo == 200 && resposta.corpo != nullptr) {
    JsonDocument documento;
    if (deserializeJson(documento, resposta.corpo, resposta.tamanho) ==
        DeserializationError::Ok) {
      baseRespondeu = true;
      const char* recebido = documento["rx"].is<const char*>()
                                 ? documento["rx"].as<const char*>()
                                 : nullptr;
      resultado = validarTramaModbus(recebido, SONDAGEM_ENDERECO_DO_CONTADOR,
                                     SONDAGEM_FUNCAO_DE_LEITURA, trama);
    }
  }

  //  O corpo vive na PSRAM da tarefa base e o lugar fica ocupado até aqui. Ler
  //  primeiro, libertar depois — por esta ordem, sempre.
  baseLibertar(bilhete);
  return resultado;
}

// ---------------------------------------------------------------------------
//  Interpretação
// ---------------------------------------------------------------------------

static void sondagemGuardarStatus(const TramaModbus& trama, EstadoMundo& destino) {
  destino.statusControlCru[0] = trama.dados[0];
  destino.statusControlCru[1] = trama.dados[1];

  //  Bits 5:4 do primeiro octeto, com o 5 como mais significativo.
  destino.versaoHan = (uint8_t)((trama.dados[0] >> 4) & 0x03);
}

static void sondagemGuardarCalendario(const TramaModbus& trama, EstadoMundo& destino) {
  memcpy(destino.calendarioAtivo, trama.dados, 6);
  destino.calendarioAtivo[6] = '\0';

  //  Cru guarda-se sempre; interpreta-se por cima. Hoje só o ciclo: CD é
  //  diário, CS é semanal. O que vier fora disto deixa o ciclo por apurar, e
  //  a string continua lá para se ver o que era.
  if (destino.calendarioAtivo[0] == 'C' && destino.calendarioAtivo[1] == 'D') {
    destino.ciclo = CICLO_DIARIO;
  } else if (destino.calendarioAtivo[0] == 'C' && destino.calendarioAtivo[1] == 'S') {
    destino.ciclo = CICLO_SEMANAL;
  } else {
    destino.ciclo = CICLO_POR_APURAR;
  }
}

static void sondagemGuardarPotencia(const TramaModbus& trama, EstadoMundo& destino) {
  destino.potenciaContratadaEmVa = ((uint32_t)trama.dados[0] << 24) |
                                   ((uint32_t)trama.dados[1] << 16) |
                                   ((uint32_t)trama.dados[2] << 8) |
                                   ((uint32_t)trama.dados[3]);
}

//  Verdadeiro quando a exceção é a resposta da sonda: a sonda é das que
//  perguntam pela recusa, e a recusa é a de endereço ilegal.
static bool sondagemExcecaoEResposta(uint8_t indice, const TramaModbus& trama) {
  return SONDAGEM_TRAMAS[indice].excecaoEResposta &&
         trama.codigoDeExcecao == SONDAGEM_EXCECAO_ENDERECO_ILEGAL;
}

//  Verdadeiro quando a sonda deu resultado utilizável. A exceção só é
//  resultado nas duas sondas em que a recusa É a resposta, e só a 02.
//
//  Não regista nada: o que falhou e porquê diz-se na passagem, que é quem sabe
//  se a falha é nova e se todas as sondas ficaram em silêncio.
static bool sondagemAplicar(uint8_t indice, ResultadoDaTrama resultado,
                            const TramaModbus& trama, EstadoMundo& destino) {
  const SondagemTrama& sonda = SONDAGEM_TRAMAS[indice];

  if (resultado == TRAMA_EXCECAO) {
    if (!sondagemExcecaoEResposta(indice, trama)) return false;

    if (indice == SONDA_TRIFASICO) destino.ligacao       = LIGACAO_MONOFASICA;
    if (indice == SONDA_EXPORTACAO) destino.temExportacao = false;
    return true;
  }

  if (resultado != TRAMA_VALIDA) return false;

  //  Uma trama boa com o comprimento errado é o contador a dizer outra coisa
  //  qualquer. Não se adivinha o que é: descarta-se e tenta-se outra vez.
  if (sonda.bytesEsperados != 0 && trama.numeroDeBytes != sonda.bytesEsperados) {
    return false;
  }

  switch (indice) {
    case SONDA_STATUS:     sondagemGuardarStatus(trama, destino);     break;
    case SONDA_CALENDARIO: sondagemGuardarCalendario(trama, destino); break;
    case SONDA_POTENCIA:   sondagemGuardarPotencia(trama, destino);   break;
    case SONDA_TRIFASICO:  destino.ligacao       = LIGACAO_TRIFASICA; break;
    case SONDA_EXPORTACAO: destino.temExportacao = true;              break;
    default: return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
//  O que se regista de uma sonda que falhou
// ---------------------------------------------------------------------------
//  Os mesmos códigos do codec_mundo, com o registo no lugar do número da trama:
//  valor = registo × 1000 + detalhe. A convenção e a lista dos detalhes estão
//  no vocabulario.h, junto dos códigos.
//
//  Só nas TRANSIÇÕES, por sonda: a passagem repete-se com recuo, e uma sonda a
//  falhar sempre da mesma maneira dava uma linha a cada tentativa. A memória
//  limpa-se em cada passagem nova, e quando a sonda dá resultado.
//
//  O silêncio de todas as sondas perguntadas numa tentativa sai numa linha só,
//  com valor 0 — o canal caiu, e cinco linhas diriam o mesmo.

//  O código de log de uma falha, ou zero se não houver nada a dizer.
static uint16_t sondagemCodigoDaFalha(uint8_t indice, ResultadoDaTrama resultado,
                                      const TramaModbus& trama, int32_t& detalhe) {
  const SondagemTrama& sonda = SONDAGEM_TRAMAS[indice];
  detalhe = 0;

  switch (resultado) {
    case TRAMA_SEM_TEXTO:    return LOG_CONTADOR_EM_SILENCIO;
    case TRAMA_CRC_INVALIDO: return LOG_CRC_ERRADO;
    case TRAMA_EXCECAO:
      if (sondagemExcecaoEResposta(indice, trama)) return 0;
      detalhe = (int32_t)trama.codigoDeExcecao;
      return LOG_EXCECAO_MODBUS;
    case TRAMA_VALIDA:
      if (sonda.bytesEsperados != 0 && trama.numeroDeBytes != sonda.bytesEsperados) {
        detalhe = (int32_t)trama.numeroDeBytes;
        return LOG_COMPRIMENTO_ERRADO;
      }
      return 0;
    default:
      detalhe = (int32_t)resultado;
      return LOG_RESPOSTA_MAL_FORMADA;
  }
}

//  A última falha registada de cada sonda, e se o silêncio de todas já foi
//  dito. Só a tarefa as escreve e só ela as lê.
static uint16_t sondagemCodigoAnterior[SONDAGEM_NUMERO_DE_SONDAS];
static int32_t  sondagemDetalheAnterior[SONDAGEM_NUMERO_DE_SONDAS];
static bool     sondagemTodasEmSilencio = false;

static void sondagemEsquecerFalhas() {
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    sondagemCodigoAnterior[i]  = 0;
    sondagemDetalheAnterior[i] = 0;
  }
  sondagemTodasEmSilencio = false;
}

// ---------------------------------------------------------------------------
//  A passagem
// ---------------------------------------------------------------------------

static void sondagemAbrirPassagem(bool eRevisao) {
  sondagemEmCurso = EstadoMundo();
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) sondagemFeita[i] = false;
  sondagemEsquecerFalhas();

  sondagemPassagemAberta          = true;
  sondagemEUmaRevisao             = eRevisao;
  sondagemEsperaAtualEmMs         = SONDAGEM_ESPERA_INICIAL_MS;
  sondagemFixarProximaTentativa(agoraEmMs());
  sondagemJaAvisouQueFalhou       = false;
}

//  Corre as sondas que ainda faltam, uma vez cada. Devolve quantas continuam
//  em falta.
//
//  O log faz-se no fim, com as sondas todas vistas: só aí se sabe se o
//  silêncio foi de todas. Contam só as que a Base respondeu — uma Base calada
//  não diz nada sobre o contador.
static uint8_t sondagemCorrerEmFalta() {
  uint8_t  emFalta     = 0;
  uint8_t  respondidas = 0;
  uint8_t  emSilencio  = 0;
  uint16_t codigo[SONDAGEM_NUMERO_DE_SONDAS]  = {};
  int32_t  detalhe[SONDAGEM_NUMERO_DE_SONDAS] = {};

  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if (sondagemFeita[i]) continue;

    TramaModbus trama;
    bool        baseRespondeu = false;
    const ResultadoDaTrama resultado = sondagemPerguntarAoContador(
        SONDAGEM_TRAMAS[i].hexadecimal, trama, baseRespondeu);

    if (sondagemAplicar(i, resultado, trama, sondagemEmCurso)) {
      sondagemFeita[i]           = true;
      sondagemCodigoAnterior[i]  = 0;
      sondagemDetalheAnterior[i] = 0;
    } else {
      emFalta++;
      if (baseRespondeu) {
        codigo[i] = sondagemCodigoDaFalha(i, resultado, trama, detalhe[i]);
        if (codigo[i] == LOG_CONTADOR_EM_SILENCIO) emSilencio++;
      }
    }
    if (baseRespondeu) respondidas++;
  }

  if (respondidas > 0 && emSilencio == respondidas) {
    if (!sondagemTodasEmSilencio) {
      registarLog(LOG_AVISO, LOG_CONTADOR_EM_SILENCIO, 0);
      sondagemTodasEmSilencio = true;
    }
    return emFalta;
  }

  //  O silêncio geral acabou: as sondas que continuam caladas passam a ser
  //  ditas uma a uma, porque já não é o canal todo.
  if (respondidas > 0 && sondagemTodasEmSilencio) {
    sondagemTodasEmSilencio = false;
    for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
      if (sondagemCodigoAnterior[i] == LOG_CONTADOR_EM_SILENCIO) {
        sondagemCodigoAnterior[i] = 0;
      }
    }
  }

  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if (codigo[i] == 0) continue;
    if (codigo[i] == sondagemCodigoAnterior[i] &&
        detalhe[i] == sondagemDetalheAnterior[i]) {
      continue;
    }
    registarLog(LOG_AVISO, codigo[i],
                (int32_t)SONDAGEM_TRAMAS[i].registo * 1000 + detalhe[i]);
    sondagemCodigoAnterior[i]  = codigo[i];
    sondagemDetalheAnterior[i] = detalhe[i];
  }
  return emFalta;
}

static uint16_t sondagemPrimeiroRegistoEmFalta() {
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if (!sondagemFeita[i]) return SONDAGEM_TRAMAS[i].registo;
  }
  return 0;
}

//  Máscara do que mudou entre dois retratos, para o log da revisão.
static int32_t sondagemDiferencas(const EstadoMundo& velho, const EstadoMundo& novo) {
  int32_t mascara = 0;
  if (velho.ligacao != novo.ligacao)                               mascara |= 1;
  if (velho.temExportacao != novo.temExportacao)                   mascara |= 2;
  if (velho.potenciaContratadaEmVa != novo.potenciaContratadaEmVa) mascara |= 4;
  if (velho.versaoHan != novo.versaoHan)                           mascara |= 8;
  if (strcmp(velho.calendarioAtivo, novo.calendarioAtivo) != 0)    mascara |= 16;
  return mascara;
}

static void sondagemAgendarRevisao() {
  int64_t utc = 0;

  if (sondagemHoraAgora(utc)) {
    const int64_t segundosDoDia = utc % SONDAGEM_SEGUNDOS_POR_DIA;
    int64_t       ateLa = (SONDAGEM_HORA_DA_REVISAO_EM_SEGUNDOS +
                           SONDAGEM_SEGUNDOS_POR_DIA - segundosDoDia) %
                          SONDAGEM_SEGUNDOS_POR_DIA;
    if (ateLa == 0) ateLa = SONDAGEM_SEGUNDOS_POR_DIA;

    sondagemFixarProximaRevisao(agoraEmMs() + ateLa * 1000LL);
    sondagemRevisaoAncorada        = true;
  } else {
    //  Sem hora não há madrugada. Conta-se um dia a partir de agora, e assim
    //  que o relógio ficar fidedigno a agenda é presa à hora certa.
    sondagemFixarProximaRevisao(agoraEmMs() + SONDAGEM_REVISAO_SEM_HORA_MS);
    sondagemRevisaoAncorada        = false;
  }
}

//  Pede o reinício, com a linha do que mudou para o arranque seguinte, e marca
//  quando se volta a pedir se ninguém o anunciar.
static void sondagemPedirReinicio() {
  pedirReinicioComLog(REINICIO_POR_MUNDO, LOG_MUNDO_MUDOU, sondagemMudancasQueReiniciam);
  sondagemProximoPedidoDeReinicioEm = agoraEmMs() + SONDAGEM_INSISTENCIA_DO_REINICIO_MS;
}

//  O mundo mudou: regista, despublica e pede o reinício. A partir daqui a
//  tarefa só espera pelo corte. A revisão não se agenda: não há próxima.
static void sondagemMundoMudou(int32_t mascara) {
  registarLog(LOG_NOTA, LOG_MUNDO_MUDOU, mascara);

  //  Despublicar é publicar um retrato vazio: o estaApurado a falso é o que
  //  para quem lê. Os campos vão a zero com ele, como antes do primeiro
  //  apuramento — ninguém lê um campo sem antes conferir o estaApurado.
  mundoPublicar(EstadoMundo());

  sondagemPassagemAberta       = false;
  sondagemMudancasQueReiniciam = mascara;
  sondagemReinicioPedido       = true;   // depois da máscara
  sondagemPedirReinicio();
}

static void sondagemFecharPassagem() {
  EstadoMundo anterior = {};   // estaApurado falso no primeiro apuramento
  mundoLer(anterior);

  int64_t utc = 0;
  sondagemHoraAgora(utc);          // zero quando ainda não há hora, e é normal

  sondagemEmCurso.estaApurado     = true;
  sondagemEmCurso.apuradoEmUtc    = utc;
  sondagemEmCurso.apuradoEmMillis = agoraEmMs();
  formatarDuracao(sondagemEmCurso.apuradoEmMillis,
                  sondagemEmCurso.apuradoEmMillisTexto,
                  sizeof(sondagemEmCurso.apuradoEmMillisTexto));

  //  Numa revisão, qualquer diferença reinicia o produto. Igual, publica-se
  //  por cima do anterior: os campos são os mesmos e só o carimbo é novo.
  if (sondagemEUmaRevisao && anterior.estaApurado) {
    const int32_t mudou = sondagemDiferencas(anterior, sondagemEmCurso);
    if (mudou != 0) {
      sondagemMundoMudou(mudou);
      return;
    }
  } else {
    registarLog(LOG_NOTA, LOG_MUNDO_APURADO,
                (int32_t)sondagemEmCurso.potenciaContratadaEmVa);
  }

  mundoPublicar(sondagemEmCurso);

  sondagemPassagemAberta = false;
  sondagemAgendarRevisao();
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void sondagemTarefa(void* /*parametro*/) {
  sondagemAbrirPassagem(false);

  for (;;) {
    //  O mundo mudou e o reinício está pedido: não se pergunta mais nada ao
    //  contador. Só se volta a pedir se ninguém o tiver anunciado — um pedido
    //  perdido não pode deixar o produto parado para sempre.
    if (sondagemReinicioPedido) {
      if (!vaiReiniciar() && agoraEmMs() >= sondagemProximoPedidoDeReinicioEm) {
        sondagemPedirReinicio();
      }
      vTaskDelay(pdMS_TO_TICKS(SONDAGEM_CADENCIA_APURADA_MS));
      continue;
    }

    if (sondagemPassagemAberta) {
      //  Sem endereço não se pergunta, não se conta falha, não se sobe escada
      //  e não se avisa: a ausência de Base já é a rede que a regista, e
      //  duplicá-la aqui era encher o anel dos logs duas vezes com o mesmo
      //  facto. Espera-se, e mais nada.
      char endereco[16];
      if (!sondagemHaEnderecoDaBase(endereco, sizeof(endereco))) {
        vTaskDelay(pdMS_TO_TICKS(SONDAGEM_CADENCIA_SEM_ENDERECO_MS));
        continue;
      }

      //  Endereço novo ou mudado: a escada recomeça.
      if (strcmp(endereco, sondagemEnderecoEmUso) != 0) {
        snprintf(sondagemEnderecoEmUso, sizeof(sondagemEnderecoEmUso), "%s", endereco);
        sondagemEsperaAtualEmMs          = SONDAGEM_ESPERA_INICIAL_MS;
        sondagemFixarProximaTentativa(agoraEmMs());
      }

      if (agoraEmMs() >= sondagemProximaTentativaEmMillis) {
        const uint8_t emFalta = sondagemCorrerEmFalta();

        if (emFalta == 0) {
          sondagemFecharPassagem();
        } else {
          //  Recuo com teto. Sem ele, uma Base ausente punha isto a martelar
          //  de cinco em cinco segundos durante horas e a encher o anel dos
          //  logs com a mesma linha.
          if (!sondagemJaAvisouQueFalhou) {
            registarLog(LOG_AVISO, LOG_MUNDO_NAO_APURADO,
                        (int32_t)sondagemPrimeiroRegistoEmFalta());
            sondagemJaAvisouQueFalhou = true;
          }

          sondagemFixarProximaTentativa(agoraEmMs() + sondagemEsperaAtualEmMs);
          if (sondagemEsperaAtualEmMs < SONDAGEM_ESPERA_MAXIMA_MS) {
            sondagemEsperaAtualEmMs *= 2;
            if (sondagemEsperaAtualEmMs > SONDAGEM_ESPERA_MAXIMA_MS) {
              sondagemEsperaAtualEmMs = SONDAGEM_ESPERA_MAXIMA_MS;
            }
          }
        }
      }
      vTaskDelay(pdMS_TO_TICKS(SONDAGEM_CADENCIA_A_SONDAR_MS));
      continue;
    }

    //  Apurado. Só falta esperar pela revisão — e, se a agenda foi feita sem
    //  hora, prendê-la à hora certa mal o relógio apareça. No arranque é
    //  sempre este o caso: o mundo fica apurado ANTES de haver relógio, por
    //  construção, e sem isto a revisão caía a uma hora qualquer.
    //
    //  A hora TEM de se confirmar aqui e não lá dentro. Chamar a agenda a cada
    //  segundo sem hora fidedigna voltava a pôr o prazo em "daqui a 24 h", que
    //  fugia um segundo de cada vez e nunca chegava — num aparelho que nunca
    //  conseguisse hora, a revisão diária simplesmente não existia.
    if (!sondagemRevisaoAncorada) {
      int64_t utcParaAncorar = 0;
      if (sondagemHoraAgora(utcParaAncorar)) sondagemAgendarRevisao();
    }

    if (agoraEmMs() >= sondagemProximaRevisaoEmMillis) {
      sondagemAbrirPassagem(true);
    }

    vTaskDelay(pdMS_TO_TICKS(SONDAGEM_CADENCIA_APURADA_MS));
  }
}

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

static const char* sondagemNomeDaLigacao(Ligacao l) {
  switch (l) {
    case LIGACAO_MONOFASICA: return "monofasica";
    case LIGACAO_TRIFASICA:  return "trifasica";
    default:                 return "por apurar";
  }
}

static const char* sondagemNomeDoCiclo(CicloHorario c) {
  switch (c) {
    case CICLO_DIARIO:  return "diario";
    case CICLO_SEMANAL: return "semanal";
    default:            return "por apurar";
  }
}

//  O retrato, como grandezas. Os valores já estão nos campos do estado; aqui
//  só se lhes junta o nome. Vazias enquanto o mundo não estiver apurado, e o
//  instante de todas é o do apuramento.
//
//  O número de períodos tira-se do calendário: "CD3T" são três. Um calendário
//  que não tenha ali um algarismo deixa-o vazio, e o cru vê-se no diagnóstico.
static constexpr DescritorDeCampo SONDAGEM_CAMPOS[] = {
    {"potencia contratada", "Potência contratada",        MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "VA"},
    {"ligacao",             "Ligação",                    MOSTRAR_NA_API,           FORMA_CODIGO, 0, ""},
    {"exportacao",          "Exportação",                 MOSTRAR_NA_API,           FORMA_CODIGO, 0, ""},
    {"ciclo",               "Ciclo horário do contador",  MOSTRAR_NA_API,           FORMA_CODIGO, 0, ""},
    {"versao han",          "Versão HAN",                 MOSTRAR_NA_API,           FORMA_CODIGO, 0, ""},
    {"numero de periodos",  "Número de períodos",         MOSTRAR_NA_API,           FORMA_NUMERO, 0, ""}};

static_assert(nomesCabem(SONDAGEM_CAMPOS),
              "uma chave da sondagem_mundo passa do LARGURA_DO_NOME (vocabulario.h)");

static void sondagemMostrarGrandezas(Escritor& e, const EstadoMundo& m) {
  const bool    ha     = m.estaApurado;
  const int64_t quando = m.apuradoEmMillis;

  char versao[8];
  snprintf(versao, sizeof(versao), "V%u", (unsigned)m.versaoHan);
  const bool temPeriodos = (m.calendarioAtivo[2] >= '1' && m.calendarioAtivo[2] <= '9');

  mostrarCampo(e, SONDAGEM_CAMPOS[0], ha, (int64_t)m.potenciaContratadaEmVa, nullptr, quando);
  mostrarCampo(e, SONDAGEM_CAMPOS[1], ha && m.ligacao != LIGACAO_POR_APURAR,
               (int64_t)m.ligacao, sondagemNomeDaLigacao(m.ligacao), quando);
  mostrarCampo(e, SONDAGEM_CAMPOS[2], ha, m.temExportacao ? 1 : 0,
               m.temExportacao ? "sim" : "nao", quando);
  mostrarCampo(e, SONDAGEM_CAMPOS[3], ha && m.ciclo != CICLO_POR_APURAR, (int64_t)m.ciclo,
               sondagemNomeDoCiclo(m.ciclo), quando);
  mostrarCampo(e, SONDAGEM_CAMPOS[4], ha, (int64_t)m.versaoHan, versao, quando);
  mostrarCampo(e, SONDAGEM_CAMPOS[5], ha && temPeriodos,
               temPeriodos ? (int64_t)(m.calendarioAtivo[2] - '0') : 0, nullptr, quando);
}

void sondagemMundoMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, sondagemHandle, PILHA_DA_SONDAGEM);

  EstadoMundo m = {};   // estaApurado falso até haver retrato
  mundoLer(m);
  sondagemMostrarGrandezas(e, m);

  //  Os dois prazos copiam-se juntos, sob a tranca: são escritos pela tarefa
  //  e isto corre na tarefa de quem pergunta.
  int64_t proximaTentativa;
  int64_t proximaRevisao;
  portENTER_CRITICAL(&sondagemTrancaDosPrazos);
  proximaTentativa = sondagemProximaTentativaEmMillis;
  proximaRevisao   = sondagemProximaRevisaoEmMillis;
  portEXIT_CRITICAL(&sondagemTrancaDosPrazos);
  escreverBooleano(e, "apurado", m.estaApurado);

  //  O mundo mudou: o retrato foi despublicado de propósito e o produto vai
  //  reiniciar. Diz-se o que mudou e se o reinício já foi anunciado — um
  //  "falso" que dure mais de 30 s é o pedido a perder-se.
  if (sondagemReinicioPedido) {
    char mudancas[64];
    sondagemTraduzirMudancas(sondagemMudancasQueReiniciam, mudancas, sizeof(mudancas));
    escreverTexto(e, "mundo mudou", mudancas);
    escreverBooleano(e, "reinicio anunciado", vaiReiniciar());
    return;
  }

  if (!m.estaApurado) {
    //  Meio mundo publicado não existe: ou tudo, ou nada. Mas o que falta
    //  mostra-se, porque é a informação de bancada que mais vale quando isto
    //  não conclui.
    if (!sondagemHaEnderecoDaBase(nullptr, 0)) {
      escreverTexto(e, "a espera de", "endereco da base");
      return;
    }

    for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
      if (!sondagemFeita[i]) escreverTexto(e, "em falta", SONDAGEM_TRAMAS[i].nome);
    }
    //  Não se prende a zero: um negativo diz há quanto tempo a tentativa devia
    //  ter começado. Enquanto as sondas correm é normal — cada uma pode esperar
    //  pela Base vários segundos —, mas um negativo que só cresce é avaria.
    escreverInteiro(e, "nova tentativa em (s)",
                    (proximaTentativa - agoraEmMs()) / 1000LL);
    return;
  }

  //  O calendário cru, tal como o contador o devolve: é dele que sai o ciclo e o
  //  número de períodos.
  escreverTexto(e, "calendario", m.calendarioAtivo);

  //  As três formas do mesmo instante: a hora absoluta, o cru, e o legível.
  if (m.apuradoEmUtc != 0) {
    escreverInteiro(e, "apurado em (utc)", m.apuradoEmUtc);
  } else {
    escreverAusente(e, "apurado em (utc)");
  }
  escreverInteiro(e, "apurado em (millis)", m.apuradoEmMillis);
  escreverTexto(e, "apurado em (legivel)", m.apuradoEmMillisTexto);

  char decorrido[LARGURA_DA_DURACAO];
  formatarDuracao(agoraEmMs() - m.apuradoEmMillis, decorrido, sizeof(decorrido));
  escreverTexto(e, "apurado ha", decorrido);

  char ateARevisao[LARGURA_DA_DURACAO];
  //  Também sem prender a zero: uma revisão atrasada sai negativa, e é esse
  //  sinal que denuncia o problema.
  formatarDuracao(proximaRevisao - agoraEmMs(), ateARevisao, sizeof(ateARevisao));
  escreverTexto(e, "revisao dentro de", ateARevisao);
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  O texto que a logs mostra ao lado do valor cru. Registam-se no criar, mais
//  abaixo. São puros: só o valor, sem estados nem trancas, porque correm na
//  tarefa de quem pede a lista. Sem acentos, que isto sai pela série.
//
//  Os sete códigos das tramas que esta tarefa também regista têm o tradutor
//  no codec_mundo, que é quem os possui; ver lá porque é que o texto é neutro.

static void sondagemTraduzirPotencia(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%lu VA contratados", (unsigned long)(uint32_t)valor);
}

//  O registo que faltou, com o nome que a tabela das sondas lhe dá.
static void sondagemTraduzirRegisto(int32_t valor, char* destino, size_t tamanho) {
  for (uint8_t i = 0; i < SONDAGEM_NUMERO_DE_SONDAS; i++) {
    if ((int32_t)SONDAGEM_TRAMAS[i].registo != valor) continue;
    snprintf(destino, tamanho, "0x%04lX %s", (unsigned long)valor, SONDAGEM_TRAMAS[i].nome);
    return;
  }
  snprintf(destino, tamanho, "0x%04lX", (unsigned long)valor);
}

//  A máscara da sondagemDiferencas, bit a bit, pela mesma ordem.
static void sondagemTraduzirMudancas(int32_t valor, char* destino, size_t tamanho) {
  static const char* const NOMES[] = {"ligacao", "exportacao", "potencia contratada",
                                      "versao han", "calendario"};
  if (tamanho == 0) return;
  destino[0] = '\0';
  size_t ocupado = 0;
  for (uint8_t bit = 0; bit < 5; bit++) {
    if ((valor & (1L << bit)) == 0) continue;
    const int escritos = snprintf(destino + ocupado, tamanho - ocupado, "%s%s",
                                  ocupado == 0 ? "" : ", ", NOMES[bit]);
    if (escritos <= 0 || (size_t)escritos >= tamanho - ocupado) return;
    ocupado += (size_t)escritos;
  }
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void sondagemMundoCriar() {
  sondagemEstado.iniciar();

  logsRegistarTradutor(LOG_MUNDO_APURADO,     sondagemTraduzirPotencia);
  logsRegistarTradutor(LOG_MUNDO_NAO_APURADO, sondagemTraduzirRegisto);
  logsRegistarTradutor(LOG_MUNDO_MUDOU,       sondagemTraduzirMudancas);

  xTaskCreatePinnedToCore(sondagemTarefa, "sondagem_mundo", PILHA_DA_SONDAGEM,
                          nullptr, PRIORIDADE_DA_SONDAGEM, &sondagemHandle, NUCLEO_DA_SONDAGEM);
}
