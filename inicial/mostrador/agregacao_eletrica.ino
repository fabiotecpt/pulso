// ============================================================================
//  agregacao_eletrica.ino — A tensão, a aparente e a potência no tempo
//
//  PAPEL
//    Vai buscar ao codec_mundo, uma a uma, a tensão e a aparente de cada fase
//    — uma no monofásico, três no trifásico —, a aparente agregada e a
//    potência ativa, sempre que há valor novo, e apura em RAM:
//      - as médias de V e S de cada minuto, por fase;
//      - os extremos de V e S de cada intervalo de 5 min, por fase, e no
//        trifásico também o máximo da aparente agregada;
//      - a potência ativa mínima da noite, que não vai para a flash.
//    Monta os registos dos ficheiros elétricos e de extremos tal como vão
//    para lá. Quem os grava é o armazenamento: esta tarefa nunca toca na
//    flash.
//
//  ESCREVE   estado_agregacao_eletrica
//  MOSTRA    como grandeza, para a API e o ecrã, a potência mínima da noite.
//            As janelas e os últimos registos ficam no diagnóstico
//  LÊ        as leituras do codec_mundo, pela codecMundoObter, uma a uma
//            estado_configuracao, estado_mundo, estado_tempo e as funções do
//            relogio
//
//  ---------------------------------------------------------------------------
//  OS REGISTOS
//  ---------------------------------------------------------------------------
//  Todos em uint16 big-endian, 0xFFFF para a ausência:
//
//    mono-eletrico    1 min    V, S                                       4 B
//    mono-extremos    5 min    Vmin, Vmax, Smax                           6 B
//    tri-eletrico     1 min    V1, V2, V3, S1, S2, S3                    12 B
//    tri-extremos     5 min    Vmin1, Vmax1, Vmin2, Vmax2, Vmin3, Vmax3,
//                              Smax1, Smax2, Smax3, Smax agregado         20 B
//
//  A tensão em décimas de V, a aparente em VA. A média da tensão é
//  quadrática; a da aparente, aritmética. Os extremos são sobre leituras, sem
//  limiar de amostras: uma leitura só é um extremo real. O Smax agregado é o
//  máximo das leituras da aparente agregada, e não a soma dos máximos das
//  fases, que podem ter acontecido em instantes diferentes.
//
//  ---------------------------------------------------------------------------
//  AS GRANDEZAS SÃO INDEPENDENTES
//  ---------------------------------------------------------------------------
//  Cada uma chega com o seu instante, e pode vir de tramas com cadências
//  diferentes. Cada leitura nova — o instante mudou — entra uma vez, na janela
//  do SEU instante, e não no instante em que a tarefa a viu.
//
//  Um intervalo fecha quando todas as grandezas de que depende já mostraram
//  uma leitura posterior ao fim dele, ou, no máximo, quando o relógio passa o
//  fim do intervalo seguinte. Por isso há até duas janelas abertas de cada.
//  Uma leitura de um intervalo já fechado ignora-se e conta-se.
// ============================================================================

#include "tipos.h"

static TaskHandle_t agregacaoEletricaHandle = nullptr;

// ---------------------------------------------------------------------------
//  Cadência e regras
// ---------------------------------------------------------------------------

//  Em regime, de quanto em quanto tempo se vai ver se há leituras novas. Mais
//  depressa do que a Base lê, para não deixar escapar nenhuma.
static const int64_t AGREGACAO_ELETRICA_CADENCIA_EM_MS          = 500LL;
static const int64_t AGREGACAO_ELETRICA_CADENCIA_A_ESPERA_EM_MS = 1000LL;

//  Os intervalos, em segundos de UTC.
static const int64_t AGREGACAO_ELETRICA_MINUTO_S    = 60LL;
static const int64_t AGREGACAO_ELETRICA_INTERVALO_S = 300LL;

//  Uma leitura mais velha do que isto não entra em nada: os intervalos a que
//  pertencia já fecharam pelo relógio.
static const int64_t AGREGACAO_ELETRICA_IDADE_MAXIMA_DA_LEITURA_S = 2LL * AGREGACAO_ELETRICA_INTERVALO_S;

static const uint16_t AGREGACAO_ELETRICA_AUSENTE_16 = 0xFFFF;
static const int64_t  AGREGACAO_ELETRICA_MAXIMO_16  = 65534LL;

// ---------------------------------------------------------------------------
//  O estado que esta tarefa escreve
// ---------------------------------------------------------------------------

static Estado<EstadoAgregacaoEletrica> agregacaoEletricaEstado;
static EstadoAgregacaoEletrica         agregacaoEletricaEmCurso;

void agregacaoEletricaLer(EstadoAgregacaoEletrica& destino) { agregacaoEletricaEstado.ler(destino); }

//  Atalhos para as janelas, que vivem no estado em construção.
static JanelaDoMinuto    (&agregacaoEletricaMinutos)[NUMERO_DE_JANELAS_ABERTAS]  = agregacaoEletricaEmCurso.minutos;
static JanelaDosExtremos (&agregacaoEletricaExtremos)[NUMERO_DE_JANELAS_ABERTAS] = agregacaoEletricaEmCurso.extremos;
static int64_t           agregacaoEletricaUltimoMinutoFechado    = 0;
static int64_t           agregacaoEletricaUltimosExtremosFechados = 0;

// ---------------------------------------------------------------------------
//  O que se lê do codec_mundo
// ---------------------------------------------------------------------------
//  Índices, e não enum, porque um enum declarado num .ino não entra em
//  assinatura nenhuma. Os identificadores dependem do mundo e fixam-se ao
//  entrar em regime.

static const uint8_t AGREGACAO_ELETRICA_VIGIADA_TENSAO_1        = 0;   // + fase
static const uint8_t AGREGACAO_ELETRICA_VIGIADA_APARENTE_1      = 3;   // + fase
static const uint8_t AGREGACAO_ELETRICA_VIGIADA_APARENTE_AGREGADA = 6;
static const uint8_t AGREGACAO_ELETRICA_VIGIADA_POTENCIA        = 7;
static const uint8_t AGREGACAO_ELETRICA_NUMERO_DE_VIGIADAS      = 8;

static uint16_t agregacaoEletricaIdentificadores[AGREGACAO_ELETRICA_NUMERO_DE_VIGIADAS];
static bool     agregacaoEletricaVigiada[AGREGACAO_ELETRICA_NUMERO_DE_VIGIADAS];
static int64_t  agregacaoEletricaUltimoInstante[AGREGACAO_ELETRICA_NUMERO_DE_VIGIADAS];   // 0 = nenhum
static int64_t  agregacaoEletricaUltimoUtc[AGREGACAO_ELETRICA_NUMERO_DE_VIGIADAS];        // 0 = nenhum

static uint8_t agregacaoEletricaFases = 1;

//  O que se tira da configuração ao entrar em regime. Não muda em execução.
static bool    agregacaoEletricaConfiguracaoLida   = false;
static uint8_t agregacaoEletricaLimiarDeAmostras   = 0;
static uint8_t agregacaoEletricaHoraInicialDaNoite = 0;
static uint8_t agregacaoEletricaHoraFinalDaNoite   = 0;

//  Se a hora legal de agora está dentro da janela da noite. Uma vez por volta.
static bool agregacaoEletricaENoiteAgora = false;

//  A noite em curso já teve a sua primeira leitura, e a conta já recomeçou.
//  Cai a falso fora da noite.
static bool agregacaoEletricaNoiteComecada = false;

// ---------------------------------------------------------------------------
//  Contas pequenas
// ---------------------------------------------------------------------------

//  Divisão inteira arredondada ao mais próximo, com o meio para longe do zero.
//  O denominador é sempre positivo.
static int64_t agregacaoEletricaDividirArredondado(int64_t numerador, int64_t denominador) {
  if (numerador >= 0) return (numerador + denominador / 2LL) / denominador;
  return -((-numerador + denominador / 2LL) / denominador);
}

//  Raiz quadrada inteira, arredondada ao mais próximo. A média quadrática
//  divide em inteiro ANTES da raiz.
static uint64_t agregacaoEletricaRaizArredondada(uint64_t q) {
  uint64_t r = (uint64_t)sqrt((double)q);
  while (r > 0 && r * r > q) r--;
  while ((r + 1) * (r + 1) <= q) r++;
  //  Sobe quando q passa de r² + r, que é onde fica (r + 0,5)².
  if (q - r * r > r) r++;
  return r;
}

static int32_t agregacaoEletricaParaInt32(int64_t valor) {
  if (valor > (int64_t)INT32_MAX) return INT32_MAX;
  if (valor < (int64_t)INT32_MIN) return INT32_MIN;
  return (int32_t)valor;
}

//  Um valor para o uint16 dos ficheiros. Fora da gama é ausência — nunca se
//  satura, que dava um número plausível e inventado — e na aparente diz-se.
static uint16_t agregacaoEletricaParaUint16(int64_t valor, bool eAparente) {
  if (valor >= 0 && valor <= AGREGACAO_ELETRICA_MAXIMO_16) return (uint16_t)valor;
  if (eAparente) {
    agregacaoEletricaEmCurso.saturacoesDaAparente++;
    registarLog(LOG_AVISO, LOG_APARENTE_FORA_DA_GAMA, agregacaoEletricaParaInt32(valor));
  }
  return AGREGACAO_ELETRICA_AUSENTE_16;
}

//  Big-endian, como o cabeçalho dos ficheiros e como o contador os dá.
static void agregacaoEletricaEscrever16(uint8_t* destino, uint16_t valor) {
  destino[0] = (uint8_t)(valor >> 8);
  destino[1] = (uint8_t)(valor);
}

static void agregacaoEletricaEntregar(const RegistoParaGravar& registo) {
  armazenamentoGravar(registo);
  if (registo.familia < NUMERO_DE_FAMILIAS_DE_REGISTO) {
    agregacaoEletricaEmCurso.ultimosRegistos[registo.familia] = registo;
  }
  agregacaoEletricaEmCurso.registosMontados++;
}

//  Abaixo do limiar de amostras, a média é ausência. Zero amostras também.
static bool agregacaoEletricaAmostrasChegam(uint32_t amostras) {
  if (amostras == 0) return false;
  return amostras >= (uint32_t)agregacaoEletricaLimiarDeAmostras;
}

// ---------------------------------------------------------------------------
//  Médias do minuto
// ---------------------------------------------------------------------------

static void agregacaoEletricaFecharMinuto(uint8_t lugar);

//  O lugar da janela que começa em inicio, aberta se for preciso. -1 = a
//  leitura é de uma janela já fechada, ou mais velha do que as abertas.
static int8_t agregacaoEletricaLugarDoMinuto(int64_t inicio) {
  if (inicio <= agregacaoEletricaUltimoMinutoFechado) return -1;

  int8_t livre      = -1;
  int8_t maisAntigo = -1;
  for (uint8_t i = 0; i < NUMERO_DE_JANELAS_ABERTAS; i++) {
    if (agregacaoEletricaMinutos[i].inicio == inicio) return (int8_t)i;
    if (agregacaoEletricaMinutos[i].inicio == 0) {
      livre = (int8_t)i;
    } else if (maisAntigo < 0 ||
               agregacaoEletricaMinutos[i].inicio < agregacaoEletricaMinutos[maisAntigo].inicio) {
      maisAntigo = (int8_t)i;
    }
  }

  if (livre < 0) {
    //  As duas ocupadas: só se abre uma mais recente, fechando a mais antiga.
    if (inicio < agregacaoEletricaMinutos[maisAntigo].inicio) return -1;
    agregacaoEletricaFecharMinuto((uint8_t)maisAntigo);
    livre = maisAntigo;
  }

  agregacaoEletricaMinutos[livre]        = JanelaDoMinuto();
  agregacaoEletricaMinutos[livre].inicio = inicio;
  return livre;
}

static void agregacaoEletricaFecharMinuto(uint8_t lugar) {
  JanelaDoMinuto& m = agregacaoEletricaMinutos[lugar];
  if (m.inicio == 0) return;

  uint16_t tensao[NUMERO_MAXIMO_DE_FASES];
  uint16_t aparente[NUMERO_MAXIMO_DE_FASES];
  for (uint8_t f = 0; f < NUMERO_MAXIMO_DE_FASES; f++) {
    tensao[f]   = AGREGACAO_ELETRICA_AUSENTE_16;
    aparente[f] = AGREGACAO_ELETRICA_AUSENTE_16;
  }

  //  Média QUADRÁTICA da tensão; ARITMÉTICA da aparente.
  for (uint8_t f = 0; f < agregacaoEletricaFases; f++) {
    if (agregacaoEletricaAmostrasChegam(m.amostrasDaTensao[f])) {
      const uint64_t media = m.somaDosQuadradosDaTensao[f] / (uint64_t)m.amostrasDaTensao[f];
      tensao[f] = agregacaoEletricaParaUint16((int64_t)agregacaoEletricaRaizArredondada(media), false);
    }
    if (agregacaoEletricaAmostrasChegam(m.amostrasDaAparente[f])) {
      aparente[f] = agregacaoEletricaParaUint16(
          agregacaoEletricaDividirArredondado(m.somaDaAparente[f], (int64_t)m.amostrasDaAparente[f]),
          true);
    }
  }

  RegistoParaGravar registo = {};
  registo.utc = m.inicio;
  if (agregacaoEletricaFases == 1) {
    registo.familia = FAMILIA_MONO_ELETRICO;
    registo.tamanho = 4;
    agregacaoEletricaEscrever16(registo.bytes, tensao[0]);
    agregacaoEletricaEscrever16(registo.bytes + 2, aparente[0]);
  } else {
    registo.familia = FAMILIA_TRI_ELETRICO;
    registo.tamanho = 12;
    for (uint8_t f = 0; f < NUMERO_MAXIMO_DE_FASES; f++) {
      agregacaoEletricaEscrever16(registo.bytes + 2 * f, tensao[f]);
      agregacaoEletricaEscrever16(registo.bytes + 6 + 2 * f, aparente[f]);
    }
  }
  agregacaoEletricaEntregar(registo);

  if (m.inicio > agregacaoEletricaUltimoMinutoFechado) agregacaoEletricaUltimoMinutoFechado = m.inicio;
  m = JanelaDoMinuto();
}

// ---------------------------------------------------------------------------
//  Extremos dos 5 min
// ---------------------------------------------------------------------------

static void agregacaoEletricaFecharExtremos(uint8_t lugar);

static int8_t agregacaoEletricaLugarDosExtremos(int64_t inicio) {
  if (inicio <= agregacaoEletricaUltimosExtremosFechados) return -1;

  int8_t livre      = -1;
  int8_t maisAntigo = -1;
  for (uint8_t i = 0; i < NUMERO_DE_JANELAS_ABERTAS; i++) {
    if (agregacaoEletricaExtremos[i].inicio == inicio) return (int8_t)i;
    if (agregacaoEletricaExtremos[i].inicio == 0) {
      livre = (int8_t)i;
    } else if (maisAntigo < 0 ||
               agregacaoEletricaExtremos[i].inicio < agregacaoEletricaExtremos[maisAntigo].inicio) {
      maisAntigo = (int8_t)i;
    }
  }

  if (livre < 0) {
    if (inicio < agregacaoEletricaExtremos[maisAntigo].inicio) return -1;
    agregacaoEletricaFecharExtremos((uint8_t)maisAntigo);
    livre = maisAntigo;
  }

  agregacaoEletricaExtremos[livre]        = JanelaDosExtremos();
  agregacaoEletricaExtremos[livre].inicio = inicio;
  return livre;
}

static void agregacaoEletricaFecharExtremos(uint8_t lugar) {
  JanelaDosExtremos& x = agregacaoEletricaExtremos[lugar];
  if (x.inicio == 0) return;

  uint16_t minima[NUMERO_MAXIMO_DE_FASES];
  uint16_t maxima[NUMERO_MAXIMO_DE_FASES];
  uint16_t aparente[NUMERO_MAXIMO_DE_FASES];
  for (uint8_t f = 0; f < NUMERO_MAXIMO_DE_FASES; f++) {
    minima[f]   = AGREGACAO_ELETRICA_AUSENTE_16;
    maxima[f]   = AGREGACAO_ELETRICA_AUSENTE_16;
    aparente[f] = AGREGACAO_ELETRICA_AUSENTE_16;
  }
  for (uint8_t f = 0; f < agregacaoEletricaFases; f++) {
    if (x.amostrasDaTensao[f] > 0) {
      minima[f] = agregacaoEletricaParaUint16(x.tensaoMinima[f], false);
      maxima[f] = agregacaoEletricaParaUint16(x.tensaoMaxima[f], false);
    }
    if (x.amostrasDaAparente[f] > 0) {
      aparente[f] = agregacaoEletricaParaUint16(x.aparenteMaxima[f], true);
    }
  }

  RegistoParaGravar registo = {};
  registo.utc = x.inicio;
  if (agregacaoEletricaFases == 1) {
    registo.familia = FAMILIA_MONO_EXTREMOS;
    registo.tamanho = 6;
    agregacaoEletricaEscrever16(registo.bytes, minima[0]);
    agregacaoEletricaEscrever16(registo.bytes + 2, maxima[0]);
    agregacaoEletricaEscrever16(registo.bytes + 4, aparente[0]);
  } else {
    const uint16_t agregada =
        (x.amostrasDaAparenteAgregada > 0)
            ? agregacaoEletricaParaUint16(x.aparenteAgregadaMaxima, true)
            : AGREGACAO_ELETRICA_AUSENTE_16;
    registo.familia = FAMILIA_TRI_EXTREMOS;
    registo.tamanho = 20;
    for (uint8_t f = 0; f < NUMERO_MAXIMO_DE_FASES; f++) {
      agregacaoEletricaEscrever16(registo.bytes + 4 * f, minima[f]);
      agregacaoEletricaEscrever16(registo.bytes + 4 * f + 2, maxima[f]);
      agregacaoEletricaEscrever16(registo.bytes + 12 + 2 * f, aparente[f]);
    }
    agregacaoEletricaEscrever16(registo.bytes + 18, agregada);
  }
  agregacaoEletricaEntregar(registo);

  if (x.inicio > agregacaoEletricaUltimosExtremosFechados) {
    agregacaoEletricaUltimosExtremosFechados = x.inicio;
  }
  x = JanelaDosExtremos();
}

// ---------------------------------------------------------------------------
//  As amostras
// ---------------------------------------------------------------------------

static void agregacaoEletricaAmostrarTensao(uint8_t fase, int64_t utc, int64_t valor) {
  if (valor < 0 || fase >= NUMERO_MAXIMO_DE_FASES) return;

  const int8_t m = agregacaoEletricaLugarDoMinuto(utc - utc % AGREGACAO_ELETRICA_MINUTO_S);
  if (m < 0) {
    agregacaoEletricaEmCurso.amostrasIgnoradas++;
  } else {
    agregacaoEletricaMinutos[m].somaDosQuadradosDaTensao[fase] += (uint64_t)valor * (uint64_t)valor;
    agregacaoEletricaMinutos[m].amostrasDaTensao[fase]++;
  }

  const int8_t x = agregacaoEletricaLugarDosExtremos(utc - utc % AGREGACAO_ELETRICA_INTERVALO_S);
  if (x < 0) {
    agregacaoEletricaEmCurso.amostrasIgnoradas++;
  } else {
    JanelaDosExtremos& e = agregacaoEletricaExtremos[x];
    if (e.amostrasDaTensao[fase] == 0 || valor < e.tensaoMinima[fase]) e.tensaoMinima[fase] = valor;
    if (e.amostrasDaTensao[fase] == 0 || valor > e.tensaoMaxima[fase]) e.tensaoMaxima[fase] = valor;
    e.amostrasDaTensao[fase]++;
  }
}

static void agregacaoEletricaAmostrarAparente(uint8_t fase, int64_t utc, int64_t valor) {
  if (valor < 0 || fase >= NUMERO_MAXIMO_DE_FASES) return;

  const int8_t m = agregacaoEletricaLugarDoMinuto(utc - utc % AGREGACAO_ELETRICA_MINUTO_S);
  if (m < 0) {
    agregacaoEletricaEmCurso.amostrasIgnoradas++;
  } else {
    agregacaoEletricaMinutos[m].somaDaAparente[fase] += valor;
    agregacaoEletricaMinutos[m].amostrasDaAparente[fase]++;
  }

  const int8_t x = agregacaoEletricaLugarDosExtremos(utc - utc % AGREGACAO_ELETRICA_INTERVALO_S);
  if (x < 0) {
    agregacaoEletricaEmCurso.amostrasIgnoradas++;
  } else {
    JanelaDosExtremos& e = agregacaoEletricaExtremos[x];
    if (e.amostrasDaAparente[fase] == 0 || valor > e.aparenteMaxima[fase]) e.aparenteMaxima[fase] = valor;
    e.amostrasDaAparente[fase]++;
  }
}

//  Só no trifásico, e só para os extremos.
static void agregacaoEletricaAmostrarAparenteAgregada(int64_t utc, int64_t valor) {
  if (valor < 0) return;
  const int8_t x = agregacaoEletricaLugarDosExtremos(utc - utc % AGREGACAO_ELETRICA_INTERVALO_S);
  if (x < 0) {
    agregacaoEletricaEmCurso.amostrasIgnoradas++;
    return;
  }
  JanelaDosExtremos& e = agregacaoEletricaExtremos[x];
  if (e.amostrasDaAparenteAgregada == 0 || valor > e.aparenteAgregadaMaxima) {
    e.aparenteAgregadaMaxima = valor;
  }
  e.amostrasDaAparenteAgregada++;
}

// ---------------------------------------------------------------------------
//  A noite
// ---------------------------------------------------------------------------

//  A janela da noite tem as duas horas incluídas; um início depois do fim
//  atravessa a meia-noite.
static bool agregacaoEletricaEDeNoite(uint8_t hora) {
  const uint8_t inicio = agregacaoEletricaHoraInicialDaNoite;
  const uint8_t fim    = agregacaoEletricaHoraFinalDaNoite;
  if (inicio <= fim) return hora >= inicio && hora <= fim;
  return hora >= inicio || hora <= fim;
}

//  Uma leitura conta se ela E o agora estiverem dentro da noite: uma leitura
//  atrasada da noite que já acabou não mexe em nada.
//
//  A primeira leitura de cada noite recomeça a conta: até ela chegar, o valor
//  da noite anterior fica. Com uma janela que cubra o dia inteiro, a noite
//  nunca acaba e a conta nunca recomeça.
static void agregacaoEletricaAmostrarPotencia(int64_t utc, int64_t valor, int64_t instanteEmMs) {
  if (!agregacaoEletricaENoiteAgora) return;

  HoraLegal h = {};
  if (!relogioParaHoraLegal(utc, h) || !agregacaoEletricaEDeNoite(h.hora)) return;

  PotenciaMinimaDaNoite& n = agregacaoEletricaEmCurso.daNoite;
  if (!agregacaoEletricaNoiteComecada || !n.existe || valor < n.valor) {
    n.existe       = true;
    n.valor        = valor;
    n.instanteEmMs = instanteEmMs;
  }
  agregacaoEletricaNoiteComecada = true;
}

//  Uma vez por volta: fora da noite, a seguinte ainda não começou.
static void agregacaoEletricaVigiarANoite(int64_t agora) {
  HoraLegal h = {};
  if (!relogioParaHoraLegal(agora, h)) return;
  agregacaoEletricaENoiteAgora = agregacaoEletricaEDeNoite(h.hora);
  if (!agregacaoEletricaENoiteAgora) agregacaoEletricaNoiteComecada = false;
}

// ---------------------------------------------------------------------------
//  Recolha e fechos
// ---------------------------------------------------------------------------

static void agregacaoEletricaRecolherLeituras(int64_t agora) {
  for (uint8_t v = 0; v < AGREGACAO_ELETRICA_NUMERO_DE_VIGIADAS; v++) {
    if (!agregacaoEletricaVigiada[v]) continue;

    int64_t valor    = 0;
    int64_t instante = 0;
    if (!codecMundoObter(agregacaoEletricaIdentificadores[v], valor, instante)) continue;
    if (instante == 0 || instante == agregacaoEletricaUltimoInstante[v]) continue;

    //  Um instante que anda para trás não é leitura nova.
    if (agregacaoEletricaUltimoInstante[v] != 0 && instante < agregacaoEletricaUltimoInstante[v]) continue;
    agregacaoEletricaUltimoInstante[v] = instante;

    const int64_t utc = relogioUtcDe(instante);
    if (utc == 0) continue;
    if (agora - utc > AGREGACAO_ELETRICA_IDADE_MAXIMA_DA_LEITURA_S) {
      agregacaoEletricaEmCurso.amostrasIgnoradas++;
      continue;
    }
    agregacaoEletricaUltimoUtc[v] = utc;

    if (v < AGREGACAO_ELETRICA_VIGIADA_APARENTE_1) {
      agregacaoEletricaAmostrarTensao(v - AGREGACAO_ELETRICA_VIGIADA_TENSAO_1, utc, valor);
    } else if (v < AGREGACAO_ELETRICA_VIGIADA_APARENTE_AGREGADA) {
      agregacaoEletricaAmostrarAparente(v - AGREGACAO_ELETRICA_VIGIADA_APARENTE_1, utc, valor);
    } else if (v == AGREGACAO_ELETRICA_VIGIADA_APARENTE_AGREGADA) {
      agregacaoEletricaAmostrarAparenteAgregada(utc, valor);
    } else if (v == AGREGACAO_ELETRICA_VIGIADA_POTENCIA) {
      agregacaoEletricaAmostrarPotencia(utc, valor, instante);
    }
  }
}

//  O instante até onde já chegaram todas as grandezas de que um intervalo
//  depende: as tensões e as aparentes das fases, e, nos extremos do
//  trifásico, a aparente agregada. Zero se alguma ainda não chegou: nesse caso
//  só o relógio fecha.
static int64_t agregacaoEletricaVisto(bool comAgregada) {
  int64_t visto = INT64_MAX;
  for (uint8_t v = 0; v < AGREGACAO_ELETRICA_VIGIADA_POTENCIA; v++) {
    if (!agregacaoEletricaVigiada[v]) continue;
    if (v == AGREGACAO_ELETRICA_VIGIADA_APARENTE_AGREGADA && !comAgregada) continue;
    if (agregacaoEletricaUltimoUtc[v] < visto) visto = agregacaoEletricaUltimoUtc[v];
  }
  return (visto == INT64_MAX) ? 0 : visto;
}

static void agregacaoEletricaFecharPorTempo(int64_t agora) {
  const int64_t vistoNoMinuto    = agregacaoEletricaVisto(false);
  const int64_t vistoNosExtremos = agregacaoEletricaVisto(true);

  //  Do mais antigo para o mais recente, e só enquanto se fechar.
  for (uint8_t volta = 0; volta < NUMERO_DE_JANELAS_ABERTAS; volta++) {
    int8_t o = -1;
    for (uint8_t i = 0; i < NUMERO_DE_JANELAS_ABERTAS; i++) {
      if (agregacaoEletricaMinutos[i].inicio == 0) continue;
      if (o < 0 || agregacaoEletricaMinutos[i].inicio < agregacaoEletricaMinutos[o].inicio) o = (int8_t)i;
    }
    if (o < 0) break;
    const int64_t fim = agregacaoEletricaMinutos[o].inicio + AGREGACAO_ELETRICA_MINUTO_S;
    if (vistoNoMinuto < fim && agora < fim + AGREGACAO_ELETRICA_MINUTO_S) break;
    agregacaoEletricaFecharMinuto((uint8_t)o);
  }

  for (uint8_t volta = 0; volta < NUMERO_DE_JANELAS_ABERTAS; volta++) {
    int8_t o = -1;
    for (uint8_t i = 0; i < NUMERO_DE_JANELAS_ABERTAS; i++) {
      if (agregacaoEletricaExtremos[i].inicio == 0) continue;
      if (o < 0 || agregacaoEletricaExtremos[i].inicio < agregacaoEletricaExtremos[o].inicio) o = (int8_t)i;
    }
    if (o < 0) break;
    const int64_t fim = agregacaoEletricaExtremos[o].inicio + AGREGACAO_ELETRICA_INTERVALO_S;
    if (vistoNosExtremos < fim && agora < fim + AGREGACAO_ELETRICA_INTERVALO_S) break;
    agregacaoEletricaFecharExtremos((uint8_t)o);
  }
}

// ---------------------------------------------------------------------------
//  Condições e entrada em regime
// ---------------------------------------------------------------------------

static void agregacaoEletricaLerConfiguracao() {
  if (agregacaoEletricaConfiguracaoLida) return;
  EstadoConfiguracao c = {};
  configuracaoLer(c);
  if (!c.estaPublicada) return;

  agregacaoEletricaLimiarDeAmostras   = c.limiarDeAmostras;
  agregacaoEletricaHoraInicialDaNoite = c.horaInicialDaNoite;
  agregacaoEletricaHoraFinalDaNoite   = c.horaFinalDaNoite;
  agregacaoEletricaConfiguracaoLida   = true;
}

static EsperaDaAgregacao agregacaoEletricaAEsperaDe(const EstadoMundo& mundo) {
  if (!agregacaoEletricaConfiguracaoLida) return AGREGACAO_ESPERA_CONFIGURACAO;
  if (!mundo.estaApurado) return AGREGACAO_ESPERA_MUNDO;

  EstadoTempo tempo = {};
  relogioLer(tempo);
  if (!tempo.existeHora) return AGREGACAO_ESPERA_HORA;
  return AGREGACAO_SEM_ESPERA;
}

static void agregacaoEletricaEntrarEmRegime(const EstadoMundo& mundo) {
  agregacaoEletricaEmCurso         = EstadoAgregacaoEletrica();
  agregacaoEletricaEmCurso.fase    = AGREGACAO_EM_REGIME;
  agregacaoEletricaEmCurso.espera  = AGREGACAO_SEM_ESPERA;
  agregacaoEletricaEmCurso.ligacao = mundo.ligacao;

  const bool trifasico   = (mundo.ligacao == LIGACAO_TRIFASICA);
  agregacaoEletricaFases = trifasico ? NUMERO_MAXIMO_DE_FASES : 1;
  agregacaoEletricaEmCurso.numeroDeFases = agregacaoEletricaFases;

  static const uint16_t TENSOES[NUMERO_MAXIMO_DE_FASES] = {GRANDEZA_TENSAO_L1, GRANDEZA_TENSAO_L2,
                                                           GRANDEZA_TENSAO_L3};
  static const uint16_t APARENTES[NUMERO_MAXIMO_DE_FASES] = {
      GRANDEZA_DERIVADA_APARENTE_L1, GRANDEZA_DERIVADA_APARENTE_L2, GRANDEZA_DERIVADA_APARENTE_L3};

  for (uint8_t v = 0; v < AGREGACAO_ELETRICA_NUMERO_DE_VIGIADAS; v++) {
    agregacaoEletricaIdentificadores[v] = 0;
    agregacaoEletricaVigiada[v]         = false;
    agregacaoEletricaUltimoInstante[v]  = 0;
    agregacaoEletricaUltimoUtc[v]       = 0;
  }
  for (uint8_t f = 0; f < agregacaoEletricaFases; f++) {
    agregacaoEletricaIdentificadores[AGREGACAO_ELETRICA_VIGIADA_TENSAO_1 + f] = TENSOES[f];
    agregacaoEletricaVigiada[AGREGACAO_ELETRICA_VIGIADA_TENSAO_1 + f]         = true;
    //  No monofásico a aparente da única fase é a agregada: não há outra.
    agregacaoEletricaIdentificadores[AGREGACAO_ELETRICA_VIGIADA_APARENTE_1 + f] =
        trifasico ? APARENTES[f] : (uint16_t)GRANDEZA_DERIVADA_APARENTE;
    agregacaoEletricaVigiada[AGREGACAO_ELETRICA_VIGIADA_APARENTE_1 + f] = true;
  }
  if (trifasico) {
    agregacaoEletricaIdentificadores[AGREGACAO_ELETRICA_VIGIADA_APARENTE_AGREGADA] = GRANDEZA_DERIVADA_APARENTE;
    agregacaoEletricaVigiada[AGREGACAO_ELETRICA_VIGIADA_APARENTE_AGREGADA]         = true;
  }
  agregacaoEletricaIdentificadores[AGREGACAO_ELETRICA_VIGIADA_POTENCIA] = GRANDEZA_DERIVADA_POTENCIA_ATIVA;
  agregacaoEletricaVigiada[AGREGACAO_ELETRICA_VIGIADA_POTENCIA]         = true;

  agregacaoEletricaUltimoMinutoFechado     = 0;
  agregacaoEletricaUltimosExtremosFechados = 0;
  agregacaoEletricaENoiteAgora             = false;
  agregacaoEletricaNoiteComecada           = false;
}

// ---------------------------------------------------------------------------
//  Corpo
// ---------------------------------------------------------------------------

static void agregacaoEletricaTarefa(void* /*parametro*/) {
  for (;;) {
    agregacaoEletricaLerConfiguracao();

    EstadoMundo mundo = {};   // estaApurado falso até haver retrato
    mundoLer(mundo);

    //  O mundo despublicado em regime é sempre parar: vem aí um reinício.
    if (agregacaoEletricaEmCurso.fase == AGREGACAO_EM_REGIME && !mundo.estaApurado) {
      agregacaoEletricaEmCurso.fase = AGREGACAO_PARADA;
      agregacaoEletricaEstado.publicar(agregacaoEletricaEmCurso);
    }
    if (agregacaoEletricaEmCurso.fase == AGREGACAO_PARADA) {
      vTaskDelay(pdMS_TO_TICKS(AGREGACAO_ELETRICA_CADENCIA_A_ESPERA_EM_MS));
      continue;
    }

    if (agregacaoEletricaEmCurso.fase != AGREGACAO_EM_REGIME) {
      const EsperaDaAgregacao espera = agregacaoEletricaAEsperaDe(mundo);
      if (espera != AGREGACAO_SEM_ESPERA) {
        agregacaoEletricaEmCurso.fase   = AGREGACAO_A_ESPERA;
        agregacaoEletricaEmCurso.espera = espera;
        agregacaoEletricaEstado.publicar(agregacaoEletricaEmCurso);
        vTaskDelay(pdMS_TO_TICKS(AGREGACAO_ELETRICA_CADENCIA_A_ESPERA_EM_MS));
        continue;
      }
      agregacaoEletricaEntrarEmRegime(mundo);
    }

    const int64_t agora = relogioAgora();
    if (agora != 0) {
      agregacaoEletricaVigiarANoite(agora);
      agregacaoEletricaRecolherLeituras(agora);
      agregacaoEletricaFecharPorTempo(agora);
    }

    agregacaoEletricaEstado.publicar(agregacaoEletricaEmCurso);
    vTaskDelay(pdMS_TO_TICKS(AGREGACAO_ELETRICA_CADENCIA_EM_MS));
  }
}

// ---------------------------------------------------------------------------
//  As grandezas — o que vai para a API e para o ecrã
// ---------------------------------------------------------------------------

static constexpr DescritorDeCampo AGREGACAO_ELETRICA_CAMPOS[] = {
    {"noite potencia minima", "Potência mínima da noite", MOSTRAR_NA_API_E_NO_ECRA, FORMA_NUMERO, 0, "W"}};

static_assert(nomesCabem(AGREGACAO_ELETRICA_CAMPOS),
              "uma chave da agregacao_eletrica passa do LARGURA_DO_NOME (vocabulario.h)");

// ---------------------------------------------------------------------------
//  Diagnóstico — o que esta tarefa mostra de si
// ---------------------------------------------------------------------------

static const char* agregacaoEletricaNomeDaFase(FaseDaAgregacao f) {
  switch (f) {
    case AGREGACAO_A_ESPERA:  return "a espera";
    case AGREGACAO_EM_REGIME: return "em regime";
    case AGREGACAO_PARADA:    return "parada (mundo despublicado)";
    default:                  return "por arrancar";
  }
}

static const char* agregacaoEletricaNomeDaEspera(EsperaDaAgregacao e) {
  switch (e) {
    case AGREGACAO_ESPERA_CONFIGURACAO: return "configuracao";
    case AGREGACAO_ESPERA_MUNDO:        return "mundo";
    case AGREGACAO_ESPERA_HORA:         return "hora";
    default:                            return "nada";
  }
}

static void agregacaoEletricaEscreverHora(Escritor& e, const char* nome, int64_t utc) {
  char texto[TAMANHO_DO_TEXTO_DA_GRANDEZA];
  if (utc != 0 && relogioFormatarIsoLegal(utc, texto, sizeof(texto))) {
    escreverTexto(e, nome, texto);
  } else {
    escreverAusente(e, nome);
  }
}

static void agregacaoEletricaEscreverTensao(Escritor& e, const char* nome, int64_t decimas) {
  char texto[24];
  formatarValorEscalado(decimas, 1, "V", texto, sizeof(texto));
  escreverTexto(e, nome, texto);
}

static void agregacaoEletricaEscreverAparente(Escritor& e, const char* nome, int64_t va) {
  char texto[24];
  formatarValorEscalado(va, 0, "VA", texto, sizeof(texto));
  escreverTexto(e, nome, texto);
}

//  Um valor de 16 bits de um registo: a ausência do ficheiro sai em branco.
static void agregacaoEletricaEscreverDoRegisto(Escritor& e, const char* nome, const uint8_t* bytes,
                                               bool eTensao) {
  const uint16_t valor = (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
  if (valor == AGREGACAO_ELETRICA_AUSENTE_16) {
    escreverAusente(e, nome);
    return;
  }
  if (eTensao) agregacaoEletricaEscreverTensao(e, nome, (int64_t)valor);
  else         agregacaoEletricaEscreverAparente(e, nome, (int64_t)valor);
}

//  O nome de um campo de uma fase: "tensao L2", "aparente maxima L1". No
//  monofásico sai sem fase.
static void agregacaoEletricaNomeDaFaseDoCampo(char* destino, size_t tamanho, const char* base,
                                               uint8_t fase, uint8_t fases) {
  if (fases == 1) snprintf(destino, tamanho, "%s", base);
  else            snprintf(destino, tamanho, "%s L%u", base, (unsigned)(fase + 1));
}

//  A janela mais antiga primeiro: é ela que fecha a seguir. Devolve quantas
//  estão abertas, e as posições pela ordem em `ordem`.
static uint8_t agregacaoEletricaOrdenarJanelas(int64_t inicio0, int64_t inicio1, uint8_t* ordem) {
  uint8_t n = 0;
  if (inicio0 != 0) ordem[n++] = 0;
  if (inicio1 != 0) ordem[n++] = 1;
  if (n == 2 && inicio1 < inicio0) {
    ordem[0] = 1;
    ordem[1] = 0;
  }
  return n;
}

static void agregacaoEletricaEscreverMinutoAberto(Escritor& e, const char* nome, const JanelaDoMinuto& m,
                                                  uint8_t fases) {
  abrirObjeto(e, nome);
  agregacaoEletricaEscreverHora(e, "inicio", m.inicio);
  char rotulo[32];
  for (uint8_t f = 0; f < fases; f++) {
    agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "amostras de V", f, fases);
    escreverInteiro(e, rotulo, (int64_t)m.amostrasDaTensao[f]);
    agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "tensao rms", f, fases);
    if (m.amostrasDaTensao[f] > 0) {
      const uint64_t media = m.somaDosQuadradosDaTensao[f] / (uint64_t)m.amostrasDaTensao[f];
      agregacaoEletricaEscreverTensao(e, rotulo, (int64_t)agregacaoEletricaRaizArredondada(media));
    } else {
      escreverAusente(e, rotulo);
    }
    agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "amostras de S", f, fases);
    escreverInteiro(e, rotulo, (int64_t)m.amostrasDaAparente[f]);
    agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "aparente media", f, fases);
    if (m.amostrasDaAparente[f] > 0) {
      agregacaoEletricaEscreverAparente(
          e, rotulo,
          agregacaoEletricaDividirArredondado(m.somaDaAparente[f], (int64_t)m.amostrasDaAparente[f]));
    } else {
      escreverAusente(e, rotulo);
    }
  }
  fecharObjeto(e);
}

static void agregacaoEletricaEscreverExtremosAbertos(Escritor& e, const char* nome,
                                                     const JanelaDosExtremos& x, uint8_t fases) {
  abrirObjeto(e, nome);
  agregacaoEletricaEscreverHora(e, "inicio", x.inicio);
  char rotulo[32];
  for (uint8_t f = 0; f < fases; f++) {
    agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "tensao minima", f, fases);
    if (x.amostrasDaTensao[f] > 0) agregacaoEletricaEscreverTensao(e, rotulo, x.tensaoMinima[f]);
    else                           escreverAusente(e, rotulo);
    agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "tensao maxima", f, fases);
    if (x.amostrasDaTensao[f] > 0) agregacaoEletricaEscreverTensao(e, rotulo, x.tensaoMaxima[f]);
    else                           escreverAusente(e, rotulo);
    agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "aparente maxima", f, fases);
    if (x.amostrasDaAparente[f] > 0) agregacaoEletricaEscreverAparente(e, rotulo, x.aparenteMaxima[f]);
    else                             escreverAusente(e, rotulo);
  }
  if (fases > 1) {
    if (x.amostrasDaAparenteAgregada > 0) {
      agregacaoEletricaEscreverAparente(e, "aparente agregada maxima", x.aparenteAgregadaMaxima);
    } else {
      escreverAusente(e, "aparente agregada maxima");
    }
  }
  fecharObjeto(e);
}

//  O último registo fechado de cada família, lido como vai para o ficheiro.
static void agregacaoEletricaEscreverUltimos(Escritor& e, const EstadoAgregacaoEletrica& a) {
  const bool    tri   = (a.numeroDeFases > 1);
  const uint8_t fases = a.numeroDeFases;
  char          rotulo[32];

  const RegistoParaGravar& m = a.ultimosRegistos[tri ? FAMILIA_TRI_ELETRICO : FAMILIA_MONO_ELETRICO];
  if (m.utc == 0) {
    escreverAusente(e, "ultimo minuto fechado");
  } else {
    abrirObjeto(e, "ultimo minuto fechado");
    agregacaoEletricaEscreverHora(e, "inicio", m.utc);
    for (uint8_t f = 0; f < fases; f++) {
      agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "tensao rms", f, fases);
      agregacaoEletricaEscreverDoRegisto(e, rotulo, m.bytes + 2 * f, true);
      agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "aparente media", f, fases);
      agregacaoEletricaEscreverDoRegisto(e, rotulo, m.bytes + (tri ? 6 : 2) + 2 * f, false);
    }
    fecharObjeto(e);
  }

  const RegistoParaGravar& x = a.ultimosRegistos[tri ? FAMILIA_TRI_EXTREMOS : FAMILIA_MONO_EXTREMOS];
  if (x.utc == 0) {
    escreverAusente(e, "ultimos extremos fechados");
  } else {
    abrirObjeto(e, "ultimos extremos fechados");
    agregacaoEletricaEscreverHora(e, "inicio", x.utc);
    for (uint8_t f = 0; f < fases; f++) {
      agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "tensao minima", f, fases);
      agregacaoEletricaEscreverDoRegisto(e, rotulo, x.bytes + 4 * f, true);
      agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "tensao maxima", f, fases);
      agregacaoEletricaEscreverDoRegisto(e, rotulo, x.bytes + 4 * f + 2, true);
      agregacaoEletricaNomeDaFaseDoCampo(rotulo, sizeof(rotulo), "aparente maxima", f, fases);
      agregacaoEletricaEscreverDoRegisto(e, rotulo, x.bytes + (tri ? 12 + 2 * f : 4), false);
    }
    if (tri) agregacaoEletricaEscreverDoRegisto(e, "aparente agregada maxima", x.bytes + 18, false);
    fecharObjeto(e);
  }
}

static void agregacaoEletricaEscreverNoite(Escritor& e, const char* nome, const PotenciaMinimaDaNoite& n) {
  if (!n.existe) {
    escreverAusente(e, nome);
    return;
  }
  char valor[24];
  formatarValorEscalado(n.valor, 0, "W", valor, sizeof(valor));
  char hora[TAMANHO_DO_TEXTO_DA_GRANDEZA];
  const int64_t utc = relogioUtcDe(n.instanteEmMs);
  if (utc == 0 || !relogioFormatarIsoLegal(utc, hora, sizeof(hora))) hora[0] = '\0';
  char linha[64];
  snprintf(linha, sizeof(linha), "%s as %s", valor, hora);
  escreverTexto(e, nome, linha);
}

void agregacaoEletricaMostrar(Escritor& e) {
  diagnosticoDaTarefa(e, agregacaoEletricaHandle, PILHA_DA_AGREGACAO_ELETRICA);

  EstadoAgregacaoEletrica a = {};   // fase por arrancar até a tarefa publicar
  agregacaoEletricaLer(a);

  // --- a grandeza ---
  const bool emRegime = (a.fase == AGREGACAO_EM_REGIME);
  mostrarCampo(e, AGREGACAO_ELETRICA_CAMPOS[0], emRegime && a.daNoite.existe, a.daNoite.valor,
               nullptr, a.daNoite.instanteEmMs);

  escreverTexto(e, "fase", agregacaoEletricaNomeDaFase(a.fase));
  if (a.fase == AGREGACAO_A_ESPERA) {
    escreverTexto(e, "a espera de", agregacaoEletricaNomeDaEspera(a.espera));
    return;
  }
  if (a.fase != AGREGACAO_EM_REGIME && a.fase != AGREGACAO_PARADA) return;

  escreverTexto(e, "ligacao", a.numeroDeFases > 1 ? "trifasica" : "monofasica");
  escreverInteiro(e, "amostras ignoradas", (int64_t)a.amostrasIgnoradas);
  escreverInteiro(e, "saturacoes do S", (int64_t)a.saturacoesDaAparente);
  escreverInteiro(e, "registos montados", (int64_t)a.registosMontados);

  // --- a tensão e a aparente ---
  abrirObjeto(e, "tensao e aparente");
  //  Lido de outra tarefa: um uint8_t lê-se de uma vez, e só muda no arranque.
  escreverInteiro(e, "limiar de amostras", (int64_t)agregacaoEletricaLimiarDeAmostras);

  //  As abertas: com duas, a mais antiga ainda espera por leituras atrasadas.
  uint8_t ordem[NUMERO_DE_JANELAS_ABERTAS];
  uint8_t abertas = agregacaoEletricaOrdenarJanelas(a.minutos[0].inicio, a.minutos[1].inicio, ordem);
  if (abertas == 0) escreverAusente(e, "minuto em curso");
  for (uint8_t i = 0; i < abertas; i++) {
    const bool emCurso = (i == abertas - 1);
    agregacaoEletricaEscreverMinutoAberto(e, emCurso ? "minuto em curso" : "minuto a fechar",
                                          a.minutos[ordem[i]], a.numeroDeFases);
  }

  abertas = agregacaoEletricaOrdenarJanelas(a.extremos[0].inicio, a.extremos[1].inicio, ordem);
  if (abertas == 0) escreverAusente(e, "extremos em curso");
  for (uint8_t i = 0; i < abertas; i++) {
    const bool emCurso = (i == abertas - 1);
    agregacaoEletricaEscreverExtremosAbertos(e, emCurso ? "extremos em curso" : "extremos a fechar",
                                             a.extremos[ordem[i]], a.numeroDeFases);
  }

  agregacaoEletricaEscreverUltimos(e, a);
  fecharObjeto(e);

  // --- a noite ---
  //  As horas e o bool lêem-se de outra tarefa: um byte lê-se de uma vez.
  abrirObjeto(e, "noite");
  char janela[16];
  snprintf(janela, sizeof(janela), "%02u:00-%02u:59", (unsigned)agregacaoEletricaHoraInicialDaNoite,
           (unsigned)agregacaoEletricaHoraFinalDaNoite);
  escreverTexto(e, "janela", janela);
  escreverBooleano(e, "e de noite", agregacaoEletricaENoiteAgora);
  agregacaoEletricaEscreverNoite(e, "potencia minima", a.daNoite);
  fecharObjeto(e);
}

// ---------------------------------------------------------------------------
//  Tradutores dos logs desta tarefa
// ---------------------------------------------------------------------------
//  Puros: só o valor, sem estados nem trancas. Sem acentos: sai pela série.

static void agregacaoEletricaTraduzirAparente(int32_t valor, char* destino, size_t tamanho) {
  snprintf(destino, tamanho, "%ld VA nao cabe em 16 bits", (long)valor);
}

// ---------------------------------------------------------------------------
//  Criação
// ---------------------------------------------------------------------------

void agregacaoEletricaCriar() {
  agregacaoEletricaEstado.iniciar();

  logsRegistarTradutor(LOG_APARENTE_FORA_DA_GAMA, agregacaoEletricaTraduzirAparente);

  xTaskCreatePinnedToCore(agregacaoEletricaTarefa, "agregacao_eletrica", PILHA_DA_AGREGACAO_ELETRICA,
                          nullptr, PRIORIDADE_DA_AGREGACAO_ELETRICA, &agregacaoEletricaHandle,
                          NUCLEO_DA_AGREGACAO_ELETRICA);
}
