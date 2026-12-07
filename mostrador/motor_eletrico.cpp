// ============================================================================
//  motor_eletrico.cpp — A tensão e a aparente no tempo, e a curva do ICP
//
//  Puro: só inteiros e as ligações (motor_eletrico.h). As datas legais são as
//  do motor_de_energia, que também é puro.
// ============================================================================

#include "motor_eletrico.h"

// ---------------------------------------------------------------------------
//  Contas
// ---------------------------------------------------------------------------

//  Pelo método dos bits: r fica com a raiz por defeito e x com o resto,
//  q − r². Sobe quando o resto passa de r, que é onde fica (r + 0,5)².
uint64_t eletricoRaizArredondada(uint64_t q) {
  uint64_t r   = 0;
  uint64_t x   = q;
  uint64_t bit = 1ULL << 62;
  while (bit > q) bit >>= 2;
  while (bit != 0) {
    if (x >= r + bit) {
      x -= r + bit;
      r  = (r >> 1) + bit;
    } else {
      r >>= 1;
    }
    bit >>= 2;
  }
  if (x > r) r++;
  return r;
}

//  A média quadrática divide em inteiro ANTES da raiz.
static uint64_t eletricoMediaQuadratica(uint64_t somaDosQuadrados, uint64_t amostras) {
  return eletricoRaizArredondada(somaDosQuadrados / amostras);
}

static uint64_t eletricoMediaAritmetica(uint64_t soma, uint64_t amostras) {
  return (soma + amostras / 2) / amostras;
}

//  Em décimas de ponto percentual, por defeito: 100,0 % só com tudo
//  conhecido. -1 sem janela.
static int16_t eletricoDecimas(int64_t parte, int64_t todo) {
  if (todo <= 0) return -1;
  int64_t d = parte * 1000LL / todo;
  if (d < 0) d = 0;
  if (d > 1000) d = 1000;
  return (int16_t)d;
}

//  As ligações do motor de energia, só com a hora legal: é o que as datas
//  legais dele usam.
static LigacoesDoMotor eletricoLigacoesDasDatas(const LigacoesDoMotorEletrico& l) {
  LigacoesDoMotor e = {};
  e.contexto  = l.contexto;
  e.horaLegal = l.horaLegal;
  return e;
}

//  Num empate, fica o mais recente; no mesmo segundo, a leitura tira o
//  lugar a uma média adaptada, para ficar o instante exato.
static bool eletricoEmpateGanho(const ExtremoEletrico& e, const ExtremoEletrico& candidato) {
  if (candidato.valor != e.valor) return false;
  if (candidato.utc != e.utc) return candidato.utc > e.utc;
  return e.adaptado && !candidato.adaptado;
}

static void eletricoMinimo(ExtremoEletrico& e, const ExtremoEletrico& candidato) {
  if (!candidato.existe) return;
  if (!e.existe || candidato.valor < e.valor || eletricoEmpateGanho(e, candidato)) e = candidato;
}

static void eletricoMaximo(ExtremoEletrico& e, const ExtremoEletrico& candidato) {
  if (!candidato.existe) return;
  if (!e.existe || candidato.valor > e.valor || eletricoEmpateGanho(e, candidato)) e = candidato;
}

static ExtremoEletrico eletricoLido(uint32_t valor, int64_t utc, int64_t instanteEmMs) {
  ExtremoEletrico e = {};
  e.existe       = true;
  e.medido       = true;
  e.valor        = valor;
  e.utc          = utc;
  e.instanteEmMs = instanteEmMs;
  return e;
}

//  A aparente que conta, com o sentido marcado: a importada é consumida, a
//  exportada injetada.
static void eletricoMaximoComSentido(ExtremoEletrico& maxima, const ExtremoEletrico& importada,
                                     const ExtremoEletrico& exportada, bool contaExportacao) {
  ExtremoEletrico e = importada;
  e.injetada        = false;
  eletricoMaximo(maxima, e);
  if (!contaExportacao) return;
  e          = exportada;
  e.injetada = true;
  eletricoMaximo(maxima, e);
}

ExtremoEletrico eletricoAparenteMaxima(const ExtremosEletricos& extremos, uint8_t serie, bool contaExportacao) {
  ExtremoEletrico maxima = {};
  eletricoMaximoComSentido(maxima, extremos.importadaMaxima[serie], extremos.exportadaMaxima[serie], contaExportacao);
  return maxima;
}

//  Numa série com um só sentido de cada vez, a média dos dois juntos é a soma.
//  No total de um trifásico podem existir ao mesmo tempo, e conta o maior.
uint32_t eletricoAparenteMedia(const MinutoEletrico& minuto, uint8_t serie, bool contaExportacao) {
  const uint32_t importada = minuto.importada[serie];
  const uint32_t exportada = minuto.exportada[serie];
  if (!contaExportacao) return importada;
  if (serie == SERIE_TOTAL && minuto.temAparente[SERIE_L1]) return (exportada > importada) ? exportada : importada;
  return importada + exportada;
}

// ---------------------------------------------------------------------------
//  A aparente nos ficheiros
// ---------------------------------------------------------------------------

//  Cada escalão começa no código e na potência em que o anterior acaba. O
//  último código, 8191, fica para o "sem valor".
struct EscalaoDaAparente {
  uint16_t codigo;
  uint32_t va;
  uint32_t passo;
};

static const EscalaoDaAparente ESCALOES_DA_APARENTE[] = {
    {0, 0, 1}, {5000, 5000, 5}, {7000, 15000, 50}, {7800, 55000, 500}};
static const uint8_t  NUMERO_DE_ESCALOES_DA_APARENTE = 4;
static const uint16_t MAIOR_CODIGO_DA_APARENTE       = 8190;   // 250 kVA

uint16_t eletricoCodificarVa(uint32_t va) {
  uint8_t i = NUMERO_DE_ESCALOES_DA_APARENTE - 1;
  while (i > 0 && va < ESCALOES_DA_APARENTE[i].va) i--;
  const EscalaoDaAparente& e      = ESCALOES_DA_APARENTE[i];
  const uint32_t           codigo = e.codigo + (va - e.va) / e.passo + ((va - e.va) % e.passo * 2 >= e.passo ? 1 : 0);
  return (codigo > MAIOR_CODIGO_DA_APARENTE) ? MAIOR_CODIGO_DA_APARENTE : (uint16_t)codigo;
}

uint32_t eletricoDescodificarVa(uint16_t codigo) {
  uint8_t i = NUMERO_DE_ESCALOES_DA_APARENTE - 1;
  while (i > 0 && codigo < ESCALOES_DA_APARENTE[i].codigo) i--;
  const EscalaoDaAparente& e = ESCALOES_DA_APARENTE[i];
  return e.va + (uint32_t)(codigo - e.codigo) * e.passo;
}

uint32_t eletricoJuntarAparente(uint32_t importada, uint32_t exportada, uint8_t segundosAImportar) {
  return ((uint32_t)eletricoCodificarVa(importada) << 19) | ((uint32_t)eletricoCodificarVa(exportada) << 6) |
         (uint32_t)(segundosAImportar & 0x3F);
}

uint8_t eletricoPontoDoTotal(uint32_t importada, uint32_t exportada, uint32_t total) {
  //  Os limites são os que quem lê vai ter: já arredondados.
  importada            = eletricoDescodificarVa(eletricoCodificarVa(importada));
  exportada            = eletricoDescodificarVa(eletricoCodificarVa(exportada));
  const uint32_t maior = (importada > exportada) ? importada : exportada;
  const uint32_t menor = (importada > exportada) ? exportada : importada;
  if (menor == 0 || total <= maior) return 0;
  const uint32_t ponto = ((total - maior) * PASSOS_DO_TOTAL + menor / 2) / menor;
  return (ponto > PASSOS_DO_TOTAL) ? PASSOS_DO_TOTAL : (uint8_t)ponto;
}

uint32_t eletricoTotalDoPonto(uint32_t importada, uint32_t exportada, uint8_t ponto) {
  const uint32_t maior = (importada > exportada) ? importada : exportada;
  const uint32_t menor = (importada > exportada) ? exportada : importada;
  if (ponto > PASSOS_DO_TOTAL) return maior;
  return maior + (menor * ponto + PASSOS_DO_TOTAL / 2) / PASSOS_DO_TOTAL;
}

bool eletricoSepararAparente(uint32_t registo, uint32_t& importada, uint32_t& exportada,
                             uint8_t& segundosAImportar) {
  if (registo == APARENTE_SEM_VALOR_NO_REGISTO) return false;
  importada         = eletricoDescodificarVa((uint16_t)(registo >> 19));
  exportada         = eletricoDescodificarVa((uint16_t)((registo >> 6) & 0x1FFF));
  segundosAImportar = (uint8_t)(registo & 0x3F);
  return true;
}

// ---------------------------------------------------------------------------
//  O motor
// ---------------------------------------------------------------------------

void eletricoIniciar(MotorEletrico& m, const ParametrosDoMotorEletrico& parametros,
                     const LigacoesDoMotorEletrico& ligacoes) {
  m            = MotorEletrico();
  m.parametros = parametros;
  m.ligacoes   = ligacoes;

  m.tensaoExiste[0]               = true;
  m.aparenteExiste[SERIE_TOTAL]   = true;
  if (parametros.trifasico) {
    for (uint8_t f = 0; f < ELETRICO_FASES; f++) m.tensaoExiste[f] = true;
    for (uint8_t s = 0; s < ELETRICO_SERIES; s++) m.aparenteExiste[s] = true;
  }
}

//  A aparente total do trifásico não entra nas médias do minuto: a do minuto
//  é a soma das médias das fases.
static bool eletricoAparenteNoMinuto(const MotorEletrico& m, uint8_t serie) {
  return m.aparenteExiste[serie] && !(m.parametros.trifasico && serie == SERIE_TOTAL);
}

static bool eletricoAmostrasChegam(const MotorEletrico& m, uint32_t amostras) {
  return amostras > 0 && amostras >= (uint32_t)m.parametros.minimoDeAmostras;
}

// --- as médias do minuto ------------------------------------------------------

void eletricoTotalDasFases(MinutoEletrico& r) {
  if (!r.temAparente[SERIE_L1] || !r.temAparente[SERIE_L2] || !r.temAparente[SERIE_L3]) return;
  const uint64_t importada = (uint64_t)r.importada[SERIE_L1] + r.importada[SERIE_L2] + r.importada[SERIE_L3];
  const uint64_t exportada = (uint64_t)r.exportada[SERIE_L1] + r.exportada[SERIE_L2] + r.exportada[SERIE_L3];
  if (importada + exportada >= 0xFFFFFFFFULL) return;
  r.temAparente[SERIE_TOTAL] = true;
  r.aparente[SERIE_TOTAL]    = (uint32_t)(importada + exportada);
  r.importada[SERIE_TOTAL]   = (uint32_t)importada;
  r.exportada[SERIE_TOTAL]   = (uint32_t)exportada;
}

//  As médias de uma janela, como vão para o ficheiro.
static MinutoEletrico eletricoMediasDaJanela(const MotorEletrico& m, const JanelaDoMinuto& j) {
  MinutoEletrico r = {};
  r.utc            = j.inicio;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (!m.tensaoExiste[f] || !eletricoAmostrasChegam(m, j.amostrasDaTensao[f])) continue;
    const uint64_t v = eletricoMediaQuadratica(j.somaDosQuadrados[f], j.amostrasDaTensao[f]);
    if (v >= 0xFFFFULL) continue;   // não cabe no registo: fica sem valor
    r.temTensao[f] = true;
    r.tensao[f]    = (uint16_t)v;
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!eletricoAparenteNoMinuto(m, s) || !eletricoAmostrasChegam(m, j.amostrasDaAparente[s])) continue;
    const uint32_t n          = j.amostrasDaAparente[s];
    const uint64_t importada  = eletricoMediaAritmetica(j.somaDaImportada[s], n);
    const uint64_t exportada  = eletricoMediaAritmetica(j.somaDaExportada[s], n);
    uint64_t       segundos   = eletricoMediaAritmetica(j.segundosAImportar[s], n);
    if (importada + exportada >= 0xFFFFFFFFULL) continue;
    if (importada > 0 && segundos == 0) segundos = 1;   // quem lê divide por eles
    r.temAparente[s]       = true;
    r.aparente[s]          = (uint32_t)(importada + exportada);
    r.importada[s]         = (uint32_t)importada;
    r.exportada[s]         = (uint32_t)exportada;
    r.segundosAImportar[s] = (uint8_t)segundos;
  }
  if (m.parametros.trifasico) eletricoTotalDasFases(r);
  return r;
}

static void eletricoFecharMinuto(MotorEletrico& m, uint8_t lugar) {
  JanelaDoMinuto& j = m.minutos[lugar];
  if (j.inicio == 0) return;

  const MinutoEletrico r = eletricoMediasDaJanela(m, j);
  if (j.inicio > m.ultimoMinutoFechado) m.ultimoMinutoFechado = j.inicio;
  j = JanelaDoMinuto();
  if (m.ligacoes.minutoFechado != nullptr) m.ligacoes.minutoFechado(m.ligacoes.contexto, r);
}

//  O lugar da janela que começa em inicio, aberta se for preciso. -1 = a
//  leitura é de uma janela já fechada, ou mais velha do que as abertas.
static int8_t eletricoLugarDoMinuto(MotorEletrico& m, int64_t inicio) {
  if (inicio <= m.ultimoMinutoFechado) return -1;

  int8_t livre = -1, maisAntigo = -1;
  for (uint8_t i = 0; i < ELETRICO_JANELAS_ABERTAS; i++) {
    if (m.minutos[i].inicio == inicio) return (int8_t)i;
    if (m.minutos[i].inicio == 0) {
      livre = (int8_t)i;
    } else if (maisAntigo < 0 || m.minutos[i].inicio < m.minutos[maisAntigo].inicio) {
      maisAntigo = (int8_t)i;
    }
  }
  if (livre < 0) {
    //  As duas ocupadas: só se abre uma mais recente, fechando a mais antiga.
    if (inicio < m.minutos[maisAntigo].inicio) return -1;
    eletricoFecharMinuto(m, (uint8_t)maisAntigo);
    livre = maisAntigo;
  }
  m.minutos[livre]        = JanelaDoMinuto();
  m.minutos[livre].inicio = inicio;
  return livre;
}

// --- os extremos dos 5 min ----------------------------------------------------

static void eletricoFecharExtremos(MotorEletrico& m, uint8_t lugar) {
  JanelaDosExtremos& j = m.extremos[lugar];
  if (j.inicio == 0) return;

  ExtremosEletricos r = {};
  r.utc               = j.inicio;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    r.tensaoMinima[f] = j.tensaoMinima[f];
    r.tensaoMaxima[f] = j.tensaoMaxima[f];
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    r.importadaMaxima[s] = j.importadaMaxima[s];
    r.exportadaMaxima[s] = j.exportadaMaxima[s];
  }
  r.totalMaximo = j.totalMaximo;

  if (j.inicio > m.ultimosExtremosFechados) m.ultimosExtremosFechados = j.inicio;
  j = JanelaDosExtremos();
  if (m.ligacoes.extremosFechados != nullptr) m.ligacoes.extremosFechados(m.ligacoes.contexto, r);
}

static int8_t eletricoLugarDosExtremos(MotorEletrico& m, int64_t inicio) {
  if (inicio <= m.ultimosExtremosFechados) return -1;

  int8_t livre = -1, maisAntigo = -1;
  for (uint8_t i = 0; i < ELETRICO_JANELAS_ABERTAS; i++) {
    if (m.extremos[i].inicio == inicio) return (int8_t)i;
    if (m.extremos[i].inicio == 0) {
      livre = (int8_t)i;
    } else if (maisAntigo < 0 || m.extremos[i].inicio < m.extremos[maisAntigo].inicio) {
      maisAntigo = (int8_t)i;
    }
  }
  if (livre < 0) {
    if (inicio < m.extremos[maisAntigo].inicio) return -1;
    eletricoFecharExtremos(m, (uint8_t)maisAntigo);
    livre = maisAntigo;
  }
  m.extremos[livre]        = JanelaDosExtremos();
  m.extremos[livre].inicio = inicio;
  return livre;
}

// --- as leituras ----------------------------------------------------------------

void eletricoAmostrarTensao(MotorEletrico& m, uint8_t fase, int64_t utc, uint16_t valor,
                            int64_t instanteEmMs) {
  if (fase >= ELETRICO_FASES || !m.tensaoExiste[fase] || utc <= 0) return;
  if (utc > m.vistoTensao[fase]) m.vistoTensao[fase] = utc;

  bool          ignorada = false;
  const int8_t  i        = eletricoLugarDoMinuto(m, utc - utc % ELETRICO_MINUTO_S);
  if (i < 0) {
    ignorada = true;
  } else {
    m.minutos[i].somaDosQuadrados[fase] += (uint64_t)valor * (uint64_t)valor;
    m.minutos[i].amostrasDaTensao[fase]++;
  }

  const int8_t x = eletricoLugarDosExtremos(m, utc - utc % ELETRICO_INTERVALO_S);
  if (x < 0) {
    ignorada = true;
  } else {
    const ExtremoEletrico lido = eletricoLido(valor, utc, instanteEmMs);
    eletricoMinimo(m.extremos[x].tensaoMinima[fase], lido);
    eletricoMaximo(m.extremos[x].tensaoMaxima[fase], lido);
  }
  if (ignorada) m.amostrasIgnoradas++;
}

void eletricoAmostrarAparente(MotorEletrico& m, uint8_t serie, int64_t utc, uint32_t importada,
                              uint32_t exportada, int64_t instanteEmMs) {
  if (serie >= ELETRICO_SERIES || !m.aparenteExiste[serie] || utc <= 0) return;
  if (utc > m.vistoAparente[serie]) m.vistoAparente[serie] = utc;

  bool ignorada = false;
  if (eletricoAparenteNoMinuto(m, serie)) {
    const int8_t i = eletricoLugarDoMinuto(m, utc - utc % ELETRICO_MINUTO_S);
    if (i < 0) {
      ignorada = true;
    } else {
      JanelaDoMinuto& j = m.minutos[i];
      j.somaDaImportada[serie] += importada;
      j.somaDaExportada[serie] += exportada;
      if (importada > 0 || exportada == 0) j.segundosAImportar[serie] += (uint32_t)ELETRICO_MINUTO_S;
      j.amostrasDaAparente[serie]++;
    }
  }

  const int8_t x = eletricoLugarDosExtremos(m, utc - utc % ELETRICO_INTERVALO_S);
  if (x < 0) {
    ignorada = true;
  } else {
    eletricoMaximo(m.extremos[x].importadaMaxima[serie], eletricoLido(importada, utc, instanteEmMs));
    eletricoMaximo(m.extremos[x].exportadaMaxima[serie], eletricoLido(exportada, utc, instanteEmMs));
    if (serie == SERIE_TOTAL) {
      eletricoMaximo(m.extremos[x].totalMaximo, eletricoLido(importada + exportada, utc, instanteEmMs));
    }
  }
  if (ignorada) m.amostrasIgnoradas++;
}

// --- os fechos ------------------------------------------------------------------

//  O instante até onde já chegaram todos os canais de que um intervalo
//  depende. Zero se algum ainda não chegou: nesse caso só o relógio fecha.
static int64_t eletricoVisto(const MotorEletrico& m, bool dosExtremos) {
  int64_t visto = INT64_MAX;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (m.tensaoExiste[f] && m.vistoTensao[f] < visto) visto = m.vistoTensao[f];
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (dosExtremos ? !m.aparenteExiste[s] : !eletricoAparenteNoMinuto(m, s)) continue;
    if (m.vistoAparente[s] < visto) visto = m.vistoAparente[s];
  }
  return (visto == INT64_MAX) ? 0 : visto;
}

void eletricoFecharPorTempo(MotorEletrico& m, int64_t agoraUtc) {
  const int64_t vistoNoMinuto    = eletricoVisto(m, false);
  const int64_t vistoNosExtremos = eletricoVisto(m, true);

  //  Do mais antigo para o mais recente, e só enquanto se fechar.
  for (uint8_t volta = 0; volta < ELETRICO_JANELAS_ABERTAS; volta++) {
    int8_t o = -1;
    for (uint8_t i = 0; i < ELETRICO_JANELAS_ABERTAS; i++) {
      if (m.minutos[i].inicio == 0) continue;
      if (o < 0 || m.minutos[i].inicio < m.minutos[o].inicio) o = (int8_t)i;
    }
    if (o < 0) break;
    const int64_t fim = m.minutos[o].inicio + ELETRICO_MINUTO_S;
    if (vistoNoMinuto < fim && agoraUtc < fim + ELETRICO_MINUTO_S) break;
    eletricoFecharMinuto(m, (uint8_t)o);
  }

  for (uint8_t volta = 0; volta < ELETRICO_JANELAS_ABERTAS; volta++) {
    int8_t o = -1;
    for (uint8_t i = 0; i < ELETRICO_JANELAS_ABERTAS; i++) {
      if (m.extremos[i].inicio == 0) continue;
      if (o < 0 || m.extremos[i].inicio < m.extremos[o].inicio) o = (int8_t)i;
    }
    if (o < 0) break;
    const int64_t fim = m.extremos[o].inicio + ELETRICO_INTERVALO_S;
    if (vistoNosExtremos < fim && agoraUtc < fim + ELETRICO_INTERVALO_S) break;
    eletricoFecharExtremos(m, (uint8_t)o);
  }
}

// --- o que vai a meio, e a retoma -----------------------------------------------------

//  O lugar da janela aberta mais recente de um par; -1 sem nenhuma.
template <typename Janela>
static int8_t eletricoLugarMaisRecente(const Janela (&janelas)[ELETRICO_JANELAS_ABERTAS]) {
  int8_t lugar = -1;
  for (uint8_t i = 0; i < ELETRICO_JANELAS_ABERTAS; i++) {
    if (janelas[i].inicio == 0) continue;
    if (lugar < 0 || janelas[i].inicio > janelas[lugar].inicio) lugar = (int8_t)i;
  }
  return lugar;
}

bool eletricoMinutoParcial(const MotorEletrico& m, MinutoEletrico& destino) {
  const int8_t lugar = eletricoLugarMaisRecente(m.minutos);
  if (lugar < 0) return false;
  destino = eletricoMediasDaJanela(m, m.minutos[lugar]);
  return true;
}

bool eletricoExtremosParciais(const MotorEletrico& m, ExtremosEletricos& destino) {
  const int8_t lugar = eletricoLugarMaisRecente(m.extremos);
  if (lugar < 0) return false;
  const JanelaDosExtremos& j = m.extremos[lugar];
  destino     = ExtremosEletricos();
  destino.utc = j.inicio;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    destino.tensaoMinima[f] = j.tensaoMinima[f];
    destino.tensaoMaxima[f] = j.tensaoMaxima[f];
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    destino.importadaMaxima[s] = j.importadaMaxima[s];
    destino.exportadaMaxima[s] = j.exportadaMaxima[s];
  }
  destino.totalMaximo = j.totalMaximo;
  return true;
}

void eletricoRetomarMinuto(MotorEletrico& m, const MinutoEletrico& minuto) {
  const int8_t i = eletricoLugarDoMinuto(m, minuto.utc - minuto.utc % ELETRICO_MINUTO_S);
  if (i < 0) return;
  JanelaDoMinuto& j = m.minutos[i];
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (!m.tensaoExiste[f] || !minuto.temTensao[f]) continue;
    j.somaDosQuadrados[f] += (uint64_t)minuto.tensao[f] * (uint64_t)minuto.tensao[f];
    j.amostrasDaTensao[f]++;
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!eletricoAparenteNoMinuto(m, s) || !minuto.temAparente[s]) continue;
    j.somaDaImportada[s]   += minuto.importada[s];
    j.somaDaExportada[s]   += minuto.exportada[s];
    j.segundosAImportar[s] += minuto.segundosAImportar[s];
    j.amostrasDaAparente[s]++;
  }
}

void eletricoRetomarExtremos(MotorEletrico& m, const ExtremosEletricos& extremos) {
  const int8_t x = eletricoLugarDosExtremos(m, extremos.utc - extremos.utc % ELETRICO_INTERVALO_S);
  if (x < 0) return;
  JanelaDosExtremos& j = m.extremos[x];
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (!m.tensaoExiste[f]) continue;
    eletricoMinimo(j.tensaoMinima[f], extremos.tensaoMinima[f]);
    eletricoMaximo(j.tensaoMaxima[f], extremos.tensaoMaxima[f]);
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!m.aparenteExiste[s]) continue;
    eletricoMaximo(j.importadaMaxima[s], extremos.importadaMaxima[s]);
    eletricoMaximo(j.exportadaMaxima[s], extremos.exportadaMaxima[s]);
  }
  eletricoMaximo(j.totalMaximo, extremos.totalMaximo);
}

// ---------------------------------------------------------------------------
//  Os resumos dos dias
// ---------------------------------------------------------------------------

int32_t eletricoDataLegal(const LigacoesDoMotorEletrico& ligacoes, int64_t utc, DiaLegalEmCurso* emCurso) {
  if (emCurso != nullptr && emCurso->data != 0 && utc >= emCurso->inicioUtc && utc < emCurso->fimUtc) {
    return emCurso->data;
  }
  const LigacoesDoMotor datas = eletricoLigacoesDasDatas(ligacoes);
  const int32_t         data  = motorDataLegal(datas, utc);
  if (emCurso != nullptr) {
    emCurso->data = 0;
    if (data != 0) {
      const int64_t inicio = motorMeiaNoite(datas, data, utc);
      const int64_t fim    = motorMeiaNoite(datas, motorDataMenosDias(data, -1), utc);
      if (inicio > 0 && fim > inicio && utc >= inicio && utc < fim) {
        emCurso->data      = data;
        emCurso->inicioUtc = inicio;
        emCurso->fimUtc    = fim;
      }
    }
  }
  return data;
}

void eletricoLimparResumos(ResumoDoDia* dias) {
  if (dias == nullptr) return;
  for (uint16_t i = 0; i < ELETRICO_DIAS_DOS_RESUMOS; i++) dias[i] = ResumoDoDia();
}

static uint16_t eletricoIndiceDoDia(int32_t data) {
  int64_t n = motorDiasDesdeEpoca(data) % (int64_t)ELETRICO_DIAS_DOS_RESUMOS;
  if (n < 0) n += ELETRICO_DIAS_DOS_RESUMOS;
  return (uint16_t)n;
}

//  A casa de um dia, para escrever: limpa se era de um dia mais antigo; nula
//  se já é de um dia mais recente.
static ResumoDoDia* eletricoCasaParaEscrever(ResumoDoDia* dias, int32_t data) {
  if (dias == nullptr || data == 0) return nullptr;
  ResumoDoDia& r = dias[eletricoIndiceDoDia(data)];
  if (r.data == data) return &r;
  if (r.data > data) return nullptr;
  r      = ResumoDoDia();
  r.data = data;
  return &r;
}

static const ResumoDoDia* eletricoCasaParaLer(const ResumoDoDia* dias, int32_t data) {
  if (dias == nullptr || data == 0) return nullptr;
  const ResumoDoDia& r = dias[eletricoIndiceDoDia(data)];
  return (r.data == data) ? &r : nullptr;
}

void eletricoSomarMinuto(ResumoDoDia* dias, const LigacoesDoMotorEletrico& ligacoes,
                         const MinutoEletrico& minuto, DiaLegalEmCurso* emCurso) {
  ResumoDoDia* r = eletricoCasaParaEscrever(dias, eletricoDataLegal(ligacoes, minuto.utc, emCurso));
  if (r == nullptr) return;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (!minuto.temTensao[f]) continue;
    r->tensao[f].somaDosQuadrados += (uint64_t)minuto.tensao[f] * (uint64_t)minuto.tensao[f];
    r->tensao[f].minutos++;
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!minuto.temAparente[s]) continue;
    r->aparente[s].somaDasMedias += eletricoAparenteMedia(minuto, s, ligacoes.contaExportacao);
    r->aparente[s].minutos++;
  }
}

void eletricoSomarExtremos(ResumoDoDia* dias, const LigacoesDoMotorEletrico& ligacoes,
                           const ExtremosEletricos& extremos, bool contaNoTempo, DiaLegalEmCurso* emCurso) {
  ResumoDoDia* r = eletricoCasaParaEscrever(dias, eletricoDataLegal(ligacoes, extremos.utc, emCurso));
  if (r == nullptr) return;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (!extremos.tensaoMinima[f].existe && !extremos.tensaoMaxima[f].existe) continue;
    eletricoMinimo(r->tensao[f].minima, extremos.tensaoMinima[f]);
    eletricoMaximo(r->tensao[f].maxima, extremos.tensaoMaxima[f]);
    if (contaNoTempo) r->tensao[f].intervalos++;
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    const ExtremoEletrico maxima = eletricoAparenteMaxima(extremos, s, ligacoes.contaExportacao);
    if (!maxima.existe) continue;
    eletricoMaximo(r->aparente[s].maxima, maxima);
    if (contaNoTempo) r->aparente[s].intervalos++;
  }
}

void eletricoExtremosDoMinuto(const MinutoEletrico& minuto, ExtremosEletricos& destino) {
  destino     = ExtremosEletricos();
  destino.utc = minuto.utc;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    if (!minuto.temTensao[f]) continue;
    ExtremoEletrico e = {};
    e.existe          = true;
    e.valor           = minuto.tensao[f];
    e.utc             = minuto.utc;
    e.adaptado        = true;
    destino.tensaoMinima[f] = e;
    destino.tensaoMaxima[f] = e;
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    if (!minuto.temAparente[s]) continue;
    ExtremoEletrico e = {};
    e.existe          = true;
    e.utc             = minuto.utc;
    e.adaptado        = true;
    e.valor           = minuto.importada[s];
    destino.importadaMaxima[s] = e;
    e.valor           = minuto.exportada[s];
    destino.exportadaMaxima[s] = e;
  }
}

//  A janela aberta mais recente de um par; 0 sem nenhuma.
template <typename Janela>
static int64_t eletricoMaisRecente(const Janela (&janelas)[ELETRICO_JANELAS_ABERTAS]) {
  int64_t inicio = 0;
  for (uint8_t i = 0; i < ELETRICO_JANELAS_ABERTAS; i++) {
    if (janelas[i].inicio > inicio) inicio = janelas[i].inicio;
  }
  return inicio;
}

int64_t eletricoMinutoAberto(const MotorEletrico& m) { return eletricoMaisRecente(m.minutos); }
int64_t eletricoExtremosAbertos(const MotorEletrico& m) { return eletricoMaisRecente(m.extremos); }

// ---------------------------------------------------------------------------
//  Os indicadores
// ---------------------------------------------------------------------------

void eletricoIndicadores(const ResumoDoDia* dias, const LigacoesDoMotorEletrico& ligacoes,
                         uint16_t numeroDeDias, int64_t agoraUtc, const MotorEletrico* abertas,
                         IndicadoresEletricos& destino) {
  destino = IndicadoresEletricos();
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    destino.tensao[f].conhecidoDosExtremos = -1;
    destino.tensao[f].conhecidoDaMedia     = -1;
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    destino.aparente[s].conhecidoDaMaxima = -1;
    destino.aparente[s].conhecidoDaMedia  = -1;
  }

  const LigacoesDoMotor datas = eletricoLigacoesDasDatas(ligacoes);
  const int32_t         hoje  = motorDataLegal(datas, agoraUtc);
  if (dias == nullptr || hoje == 0 || numeroDeDias == 0) return;
  const int64_t inicio = motorMeiaNoite(datas, motorDataMenosDias(hoje, (int32_t)numeroDeDias - 1), agoraUtc);
  if (inicio <= 0 || inicio >= agoraUtc) return;
  destino.inicioUtc      = inicio;
  const int64_t duracao  = agoraUtc - inicio;

  uint64_t quadrados[ELETRICO_FASES]      = {};
  uint32_t minutosDaTensao[ELETRICO_FASES] = {};
  uint32_t intervalosDaTensao[ELETRICO_FASES] = {};
  uint64_t medias[ELETRICO_SERIES]         = {};
  uint32_t minutosDaAparente[ELETRICO_SERIES] = {};
  uint32_t intervalosDaAparente[ELETRICO_SERIES] = {};

  for (uint16_t i = 0; i < numeroDeDias; i++) {
    const ResumoDoDia* r = eletricoCasaParaLer(dias, motorDataMenosDias(hoje, (int32_t)i));
    if (r == nullptr) continue;
    for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
      const ResumoDaTensao& t = r->tensao[f];
      eletricoMinimo(destino.tensao[f].minima, t.minima);
      eletricoMaximo(destino.tensao[f].maxima, t.maxima);
      quadrados[f]          += t.somaDosQuadrados;
      minutosDaTensao[f]    += t.minutos;
      intervalosDaTensao[f] += t.intervalos;
    }
    for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
      const ResumoDaAparente& a = r->aparente[s];
      eletricoMaximo(destino.aparente[s].maxima, a.maxima);
      medias[s]               += a.somaDasMedias;
      minutosDaAparente[s]    += a.minutos;
      intervalosDaAparente[s] += a.intervalos;
    }
  }

  //  As janelas de 5 min ainda abertas, dentro da janela dos dias.
  if (abertas != nullptr) {
    for (uint8_t i = 0; i < ELETRICO_JANELAS_ABERTAS; i++) {
      const JanelaDosExtremos& j = abertas->extremos[i];
      if (j.inicio == 0 || j.inicio < inicio) continue;
      for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
        eletricoMinimo(destino.tensao[f].minima, j.tensaoMinima[f]);
        eletricoMaximo(destino.tensao[f].maxima, j.tensaoMaxima[f]);
      }
      for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
        eletricoMaximoComSentido(destino.aparente[s].maxima, j.importadaMaxima[s], j.exportadaMaxima[s],
                                 ligacoes.contaExportacao);
      }
    }
  }

  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    IndicadoresDaTensao& t = destino.tensao[f];
    if (minutosDaTensao[f] > 0) {
      const uint64_t v = eletricoMediaQuadratica(quadrados[f], minutosDaTensao[f]);
      t.temMedia       = v < 0xFFFFULL;
      t.media          = t.temMedia ? (uint16_t)v : 0;
    }
    t.conhecidoDosExtremos = eletricoDecimas((int64_t)intervalosDaTensao[f] * ELETRICO_INTERVALO_S, duracao);
    t.conhecidoDaMedia     = eletricoDecimas((int64_t)minutosDaTensao[f] * ELETRICO_MINUTO_S, duracao);
  }
  for (uint8_t s = 0; s < ELETRICO_SERIES; s++) {
    IndicadoresDaAparente& a = destino.aparente[s];
    if (minutosDaAparente[s] > 0) {
      const uint64_t v = eletricoMediaAritmetica(medias[s], minutosDaAparente[s]);
      a.temMedia       = v < 0xFFFFFFFFULL;
      a.media          = a.temMedia ? (uint32_t)v : 0;
    }
    a.conhecidoDaMaxima = eletricoDecimas((int64_t)intervalosDaAparente[s] * ELETRICO_INTERVALO_S, duracao);
    a.conhecidoDaMedia  = eletricoDecimas((int64_t)minutosDaAparente[s] * ELETRICO_MINUTO_S, duracao);
  }
}

// ---------------------------------------------------------------------------
//  A janela das horas da potência mínima
// ---------------------------------------------------------------------------

bool eletricoNaJanelaHoraria(uint8_t inicio, uint8_t fim, uint8_t hora) {
  if (inicio <= fim) return hora >= inicio && hora <= fim;
  return hora >= inicio || hora <= fim;
}

int32_t eletricoDataDaJanelaHoraria(uint8_t inicio, uint8_t fim, const HoraLegalDoMotor& hora) {
  if (!eletricoNaJanelaHoraria(inicio, fim, hora.hora)) return 0;
  const int32_t data = motorData(hora.ano, hora.mes, hora.dia);
  //  Depois da meia-noite, numa janela que a atravessa: começou na véspera.
  if (inicio > fim && hora.hora <= fim) return motorDataMenosDias(data, 1);
  return data;
}

// ---------------------------------------------------------------------------
//  O ICP
// ---------------------------------------------------------------------------

int64_t eletricoLimiarDoIcp(uint8_t toleranciaEmDecimas, int64_t limiteVa) {
  return limiteVa * (int64_t)toleranciaEmDecimas / 10LL;
}

bool eletricoIcpControlaAsFases(int64_t contratadaVa, bool soASoma, int64_t contratadaMaximaDaSomaVa) {
  return !soASoma || contratadaVa > contratadaMaximaDaSomaVa;
}

int64_t eletricoLimiteDoIcpPorFase(int64_t contratadaVa, int64_t potenciaMaximaPorFaseVa,
                                   uint8_t toleranciaEmDecimas) {
  const int64_t porTerco = contratadaVa / 3LL;
  const int64_t pelaInstalacao =
      (toleranciaEmDecimas > 0) ? potenciaMaximaPorFaseVa * 10LL / (int64_t)toleranciaEmDecimas : 0;
  return (pelaInstalacao > porTerco) ? pelaInstalacao : porTerco;
}

//  Q / (S / Sl − k) em s é Q × 10 × Sl / (10 × S − k10 × Sl), com o k em
//  décimas; em ms, mais mil vezes.
int64_t eletricoTempoDeDisparoMs(uint16_t constanteQ, uint8_t toleranciaEmDecimas, int64_t limiteVa,
                                 int64_t aparenteVa) {
  if (limiteVa <= 0 || toleranciaEmDecimas == 0) return -1;
  const int64_t denominador = 10LL * aparenteVa - (int64_t)toleranciaEmDecimas * limiteVa;
  if (denominador <= 0) return -1;
  return motorMultiplicarDividir((int64_t)constanteQ * 10000LL, limiteVa, denominador);
}

uint8_t eletricoAmostrarIcp(ContadorDoIcp& c, int64_t instanteEmMs, int64_t aparenteVa,
                            uint16_t constanteQ, uint8_t toleranciaEmDecimas, int64_t limiteVa) {
  c.aparenteVa          = aparenteVa;
  const int64_t disparo = eletricoTempoDeDisparoMs(constanteQ, toleranciaEmDecimas, limiteVa, aparenteVa);

  if (disparo < 0) {
    const bool estava     = c.emExcesso;
    c.emExcesso           = false;
    c.tempoEmExcessoMs    = 0;
    c.disparoPrevistoEmMs = 0;
    c.ultimaLeituraEmMs   = instanteEmMs;
    return estava ? ICP_EXCESSO_TERMINOU : ICP_SEM_MUDANCA;
  }

  uint8_t mudanca = ICP_SEM_MUDANCA;
  if (!c.emExcesso) {
    c.emExcesso        = true;
    c.desdeEmMs        = instanteEmMs;
    c.tempoEmExcessoMs = 0;
    mudanca            = ICP_EXCESSO_COMECOU;
  } else if (instanteEmMs > c.ultimaLeituraEmMs) {
    c.tempoEmExcessoMs += instanteEmMs - c.ultimaLeituraEmMs;
  }
  c.ultimaLeituraEmMs   = instanteEmMs;
  c.disparoPrevistoEmMs = instanteEmMs + disparo - c.tempoEmExcessoMs;
  return mudanca;
}
