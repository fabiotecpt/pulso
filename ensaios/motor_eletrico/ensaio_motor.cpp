// ============================================================================
//  ensaio_motor.cpp — O motor elétrico, fora da placa
//
//  Compila-se com o motor_eletrico.cpp e o motor_de_energia.cpp (as datas)
//  para wasm32 e corre no Node. Hora legal = UTC, como em novembro.
// ============================================================================

#include "motor_eletrico.h"

#include <string.h>

extern "C" void imprimir(const char* texto, int tamanho) __attribute__((import_module("env"), import_name("imprimir")));

extern "C" void* memset(void* d, int v, size_t n) {
  unsigned char* p = (unsigned char*)d;
  while (n--) *p++ = (unsigned char)v;
  return d;
}
extern "C" void* memcpy(void* d, const void* s, size_t n) {
  unsigned char*       a = (unsigned char*)d;
  const unsigned char* b = (const unsigned char*)s;
  while (n--) *a++ = *b++;
  return d;
}

// --- escrever ---------------------------------------------------------------
static char linha[256];
static int  usado = 0;
static void texto(const char* t) { while (*t && usado < 250) linha[usado++] = *t++; }
static void numero(int64_t v) {
  char     tmp[24];
  int      n        = 0;
  bool     negativo = v < 0;
  uint64_t u        = negativo ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
  do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u);
  if (negativo) linha[usado++] = '-';
  while (n) linha[usado++] = tmp[--n];
}
static void fim() {
  imprimir(linha, usado);
  usado = 0;
}

static int falhas = 0;
static void conferir(const char* nome, int64_t obtido, int64_t esperado) {
  const bool ok = (obtido == esperado);
  if (!ok) falhas++;
  texto(ok ? "  ok     " : "  FALHA  ");
  texto(nome);
  texto(": ");
  numero(obtido);
  if (!ok) {
    texto(" (esperado ");
    numero(esperado);
    texto(")");
  }
  fim();
}

static void titulo(const char* t) {
  texto(t);
  fim();
}

// --- as ligações ------------------------------------------------------------
static bool horaLegal(void*, int64_t utc, HoraLegalDoMotor& h) {
  const int32_t data = motorDataDeDias(utc / MOTOR_DIA_S);
  const int64_t s    = utc % MOTOR_DIA_S;
  h.ano     = data / 10000;
  h.mes     = (uint8_t)((data / 100) % 100);
  h.dia     = (uint8_t)(data % 100);
  h.hora    = (uint8_t)(s / 3600);
  h.minuto  = (uint8_t)((s / 60) % 60);
  h.segundo = (uint8_t)(s % 60);
  return true;
}

static MinutoEletrico    ultimoMinuto;
static ExtremosEletricos ultimosExtremos;
static int               minutosFechados  = 0;
static int               extremosFechados = 0;

static void aoFecharMinuto(void*, const MinutoEletrico& m) {
  ultimoMinuto = m;
  minutosFechados++;
}
static void aoFecharExtremos(void*, const ExtremosEletricos& x) {
  ultimosExtremos = x;
  extremosFechados++;
}

static const LigacoesDoMotorEletrico LIGACOES = {nullptr, horaLegal, aoFecharMinuto, aoFecharExtremos};

//  A hora legal de Lisboa: UTC+1 do último domingo de março ao último
//  domingo de outubro, às 01:00 UTC. Para os dias de 23 h e de 25 h.
static int64_t ultimoDomingoUtc(int32_t ano, int32_t mes) {
  int64_t dias = motorDiasDesdeEpoca(motorData(ano, mes + 1, 1)) - 1;   // o último dia do mês
  while ((dias + 4) % 7 != 0) dias--;                                    // 1970-01-01 foi quinta
  return dias * MOTOR_DIA_S + 3600;
}

static bool horaLegalLisboa(void*, int64_t utc, HoraLegalDoMotor& h) {
  const int32_t ano   = motorDataDeDias(utc / MOTOR_DIA_S) / 10000;
  const bool    verao = utc >= ultimoDomingoUtc(ano, 3) && utc < ultimoDomingoUtc(ano, 10);
  return horaLegal(nullptr, utc + (verao ? 3600 : 0), h);
}

static const LigacoesDoMotorEletrico LISBOA = {nullptr, horaLegalLisboa, nullptr, nullptr};

//  2026-11-02 00:00:00 UTC.
static const int64_t DIA = 1793577600LL;

static MotorEletrico motor;
static ResumoDoDia   dias[ELETRICO_DIAS_DOS_RESUMOS];

// ---------------------------------------------------------------------------

static void ensaiarContas() {
  titulo("A raiz arredondada");
  conferir("raiz de 2300^2", (int64_t)eletricoRaizArredondada(2300ULL * 2300ULL), 2300);
  conferir("raiz de 5 (2,236)", (int64_t)eletricoRaizArredondada(5), 2);
  conferir("raiz de 7 (2,646)", (int64_t)eletricoRaizArredondada(7), 3);
  conferir("raiz de 5525000 (2350,53)", (int64_t)eletricoRaizArredondada(5525000ULL), 2351);
  conferir("raiz de 0", (int64_t)eletricoRaizArredondada(0), 0);
}

static void ensaiarIcp() {
  titulo("A curva do ICP (anexo B1)");
  conferir("mono 6,9 kVA a 1,3x: 500 s", eletricoTempoDeDisparoMs(50, 12, 6900, 8970), 500000);
  conferir("mono 6,9 kVA a 2x: 62,5 s", eletricoTempoDeDisparoMs(50, 12, 6900, 13800), 62500);
  conferir("mono 6,9 kVA a 1,2x: nunca", eletricoTempoDeDisparoMs(50, 12, 6900, 8280), -1);
  conferir("tri 6,9 kVA a 2x: 71,4 s", eletricoTempoDeDisparoMs(50, 13, 6900, 13800), 71429);
  conferir("limiar mono 6,9 kVA", eletricoLimiarDoIcp(12, 6900), 8280);
  conferir("limite por fase de 6,9 kVA", eletricoLimiteDoIcpPorFase(6900, 0, 13), 2300);
  conferir("tri 6,9 kVA: só a soma", eletricoIcpControlaAsFases(6900, true, 6900), 0);
  conferir("tri 10,35 kVA: também as fases", eletricoIcpControlaAsFases(10350, true, 6900), 1);
  conferir("tri 6,9 kVA, sem a regra: também as fases", eletricoIcpControlaAsFases(6900, false, 6900), 1);
  conferir("sem limite, uma fase nunca dispara", eletricoTempoDeDisparoMs(50, 13, 0, 9000), -1);
  conferir("limite por fase com SPMF 6500", eletricoLimiteDoIcpPorFase(6900, 6500, 13), 5000);

  ContadorDoIcp c = {};
  conferir("abaixo: sem mudança", eletricoAmostrarIcp(c, 1000, 5000, 50, 12, 6900), ICP_SEM_MUDANCA);
  conferir("a 2x: começa", eletricoAmostrarIcp(c, 2000, 13800, 50, 12, 6900), ICP_EXCESSO_COMECOU);
  conferir("disparo previsto", c.disparoPrevistoEmMs, 2000 + 62500);
  conferir("10 s depois: continua", eletricoAmostrarIcp(c, 12000, 13800, 50, 12, 6900), ICP_SEM_MUDANCA);
  conferir("Ti", c.tempoEmExcessoMs, 10000);
  conferir("o disparo previsto não mexe", c.disparoPrevistoEmMs, 2000 + 62500);
  conferir("a 3x: o disparo aproxima-se", eletricoAmostrarIcp(c, 22000, 20700, 50, 12, 6900), ICP_SEM_MUDANCA);
  conferir("disparo a 3x (27,8 s, menos os 20 s)", c.disparoPrevistoEmMs, 22000 + 27778 - 20000);
  conferir("desce: termina", eletricoAmostrarIcp(c, 30000, 4000, 50, 12, 6900), ICP_EXCESSO_TERMINOU);
  conferir("começou em", c.desdeEmMs, 2000);
  conferir("Ti a zero", c.tempoEmExcessoMs, 0);
}

static void ensaiarJanelaHoraria() {
  titulo("A janela das horas");
  conferir("3 a 4, às 3", eletricoNaJanelaHoraria(3, 4, 3), 1);
  conferir("3 a 4, às 5", eletricoNaJanelaHoraria(3, 4, 5), 0);
  conferir("22 a 2, à 1", eletricoNaJanelaHoraria(22, 2, 1), 1);
  conferir("22 a 2, às 12", eletricoNaJanelaHoraria(22, 2, 12), 0);
  HoraLegalDoMotor h = {};
  horaLegal(nullptr, DIA + 3600, h);   // 2026-11-02 01:00
  conferir("22 a 2, à 1 de dia 2: começou a 1", eletricoDataDaJanelaHoraria(22, 2, h), 20261101);
  horaLegal(nullptr, DIA + 23 * 3600, h);
  conferir("22 a 2, às 23 de dia 2: começou a 2", eletricoDataDaJanelaHoraria(22, 2, h), 20261102);
  conferir("3 a 4, às 23: fora", eletricoDataDaJanelaHoraria(3, 4, h), 0);
}

static void ensaiarMotorMonofasico() {
  titulo("O motor, monofásico");
  minutosFechados = extremosFechados = 0;
  ParametrosDoMotorEletrico p = {false, 0};
  eletricoIniciar(motor, p, LIGACOES);

  const int64_t t = DIA + 600;   // 00:10:00
  eletricoAmostrarTensao(motor, 0, t + 5, 2300, 1);
  eletricoAmostrarTensao(motor, 0, t + 35, 2400, 2);
  eletricoAmostrarAparente(motor, SERIE_TOTAL, t + 5, 1000, 0, 1);
  eletricoAmostrarAparente(motor, SERIE_TOTAL, t + 35, 2001, 0, 2);
  eletricoAmostrarTensao(motor, 1, t + 35, 2400, 2);   // a L2 não existe: ignora-se sem contar

  eletricoFecharPorTempo(motor, t + 59);
  conferir("o minuto ainda não fecha", minutosFechados, 0);

  //  Uma leitura de cada canal no minuto seguinte fecha-o.
  eletricoAmostrarTensao(motor, 0, t + 65, 2350, 3);
  eletricoAmostrarAparente(motor, SERIE_TOTAL, t + 65, 1500, 0, 3);
  eletricoFecharPorTempo(motor, t + 66);
  conferir("o minuto fecha pelas leituras", minutosFechados, 1);
  conferir("a tensão quadrática", ultimoMinuto.tensao[0], 2351);
  conferir("a aparente aritmética", ultimoMinuto.aparente[SERIE_TOTAL], 1501);
  conferir("a L1 da aparente não existe", ultimoMinuto.temAparente[SERIE_L1], 0);

  //  Uma leitura atrasada de um minuto já fechado.
  eletricoAmostrarTensao(motor, 0, t + 10, 2000, 4);
  conferir("leitura de um minuto fechado", motor.amostrasIgnoradas, 1);

  //  Os extremos fecham pelo relógio, no fim do intervalo seguinte.
  eletricoFecharPorTempo(motor, DIA + 1200 - 1);
  conferir("os extremos ainda não fecham", extremosFechados, 0);
  eletricoFecharPorTempo(motor, DIA + 1200);
  conferir("os extremos fecham pelo relógio", extremosFechados, 1);
  conferir("a tensão mínima", ultimosExtremos.tensaoMinima[0].valor, 2000);
  conferir("a tensão máxima", ultimosExtremos.tensaoMaxima[0].valor, 2400);
  conferir("o instante da máxima", ultimosExtremos.tensaoMaxima[0].instanteEmMs, 2);
  conferir("a aparente máxima", eletricoAparenteMaxima(ultimosExtremos, SERIE_TOTAL, false).valor, 2001);
  conferir("medida", eletricoAparenteMaxima(ultimosExtremos, SERIE_TOTAL, false).medido, 1);
}

static void ensaiarMotorTrifasico() {
  titulo("O motor, trifásico");
  minutosFechados = extremosFechados = 0;
  ParametrosDoMotorEletrico p = {true, 2};
  eletricoIniciar(motor, p, LIGACOES);

  const int64_t t = DIA + 3600;
  for (uint8_t f = 0; f < ELETRICO_FASES; f++) {
    eletricoAmostrarTensao(motor, f, t + 1, 2300, 1);
    eletricoAmostrarTensao(motor, f, t + 31, 2300, 2);
    eletricoAmostrarAparente(motor, (uint8_t)(SERIE_L1 + f), t + 1, (uint32_t)(1000 * (f + 1)), 0, 1);
  }
  eletricoAmostrarAparente(motor, SERIE_L3, t + 31, 3000, 0, 2);
  eletricoAmostrarAparente(motor, SERIE_TOTAL, t + 1, 6100, 0, 1);
  eletricoFecharPorTempo(motor, t + 120);
  conferir("o minuto fecha pelo relógio", minutosFechados, 1);
  conferir("tensão da L2", ultimoMinuto.tensao[1], 2300);
  conferir("a L1 com uma amostra só não chega ao mínimo de 2", ultimoMinuto.temAparente[SERIE_L1], 0);
  conferir("a L3 com duas", ultimoMinuto.aparente[SERIE_L3], 3000);
  conferir("sem a L1, não há total", ultimoMinuto.temAparente[SERIE_TOTAL], 0);
}

static void ensaiarResumos() {
  titulo("Os resumos e os indicadores");
  eletricoLimparResumos(dias);

  //  Ontem inteiro a 230,0 V e 500 VA, e hoje até ao meio-dia a 240,0 V.
  const int64_t ontem = DIA - MOTOR_DIA_S;
  for (int64_t i = 0; i < 1440; i++) {
    MinutoEletrico m = {};
    m.utc            = ontem + i * 60;
    m.temTensao[0]   = true;
    m.tensao[0]      = 2300;
    m.temAparente[SERIE_TOTAL] = true;
    m.aparente[SERIE_TOTAL]    = 500;
    m.importada[SERIE_TOTAL]   = 500;
    eletricoSomarMinuto(dias, LIGACOES, m);
  }
  for (int64_t i = 0; i < 720; i++) {
    MinutoEletrico m = {};
    m.utc            = DIA + i * 60;
    m.temTensao[0]   = true;
    m.tensao[0]      = 2400;
    m.temAparente[SERIE_TOTAL] = true;
    m.aparente[SERIE_TOTAL]    = 800;
    m.importada[SERIE_TOTAL]   = 800;
    eletricoSomarMinuto(dias, LIGACOES, m);
  }
  //  Os extremos de ontem, de um ficheiro, e um de hoje, medido.
  for (int64_t i = 0; i < 288; i++) {
    ExtremosEletricos x = {};
    x.utc               = ontem + i * 300;
    x.tensaoMinima[0]   = {true, false, (uint32_t)(i == 100 ? 2210 : 2290), x.utc, 0};
    x.tensaoMaxima[0]   = {true, false, 2310, x.utc, 0};
    x.importadaMaxima[SERIE_TOTAL] = {true, false, (uint32_t)(i == 200 ? 9000 : 700), x.utc, 0};
    eletricoSomarExtremos(dias, LIGACOES, x);
  }
  ExtremosEletricos hoje = {};
  hoje.utc               = DIA + 300;
  hoje.tensaoMinima[0]   = {true, true, 2380, DIA + 310, 777};
  hoje.tensaoMaxima[0]   = {true, true, 2450, DIA + 320, 888};
  eletricoSomarExtremos(dias, LIGACOES, hoje);

  IndicadoresEletricos r = {};
  eletricoIndicadores(dias, LIGACOES, 2, DIA + 43200, nullptr, r);
  conferir("janela de 2 dias começa ontem", r.inicioUtc, ontem);
  conferir("tensão média quadrática", r.tensao[0].media, 2334);
  conferir("tempo conhecido da média", r.tensao[0].conhecidoDaMedia, 1000);
  conferir("tensão mínima, de um ficheiro", r.tensao[0].minima.valor, 2210);
  conferir("reconstruída", r.tensao[0].minima.medido, 0);
  conferir("no intervalo dela", r.tensao[0].minima.utc, ontem + 100 * 300);
  conferir("tensão máxima, medida hoje", r.tensao[0].maxima.valor, 2450);
  conferir("o instante dela", r.tensao[0].maxima.instanteEmMs, 888);
  conferir("tempo conhecido dos extremos (289 de 432)", r.tensao[0].conhecidoDosExtremos, 668);
  conferir("aparente média", r.aparente[SERIE_TOTAL].media, 600);
  conferir("aparente máxima", r.aparente[SERIE_TOTAL].maxima.valor, 9000);
  conferir("a L1 não tem nada", r.aparente[SERIE_L1].temMedia, 0);

  eletricoIndicadores(dias, LIGACOES, 30, DIA + 43200, nullptr, r);
  conferir("30 dias: tempo conhecido da média", r.tensao[0].conhecidoDaMedia, 50);
  conferir("30 dias: a mesma média", r.tensao[0].media, 2334);

  //  Hoje só, e um minuto de há 31 dias, que cai na casa de hoje e não a
  //  pode sujar.
  MinutoEletrico velho = {};
  velho.utc            = DIA - 31 * MOTOR_DIA_S;
  velho.temTensao[0]   = true;
  velho.tensao[0]      = 1000;
  eletricoSomarMinuto(dias, LIGACOES, velho);
  eletricoIndicadores(dias, LIGACOES, 1, DIA + 43200, nullptr, r);
  conferir("só hoje: 240,0 V", r.tensao[0].media, 2400);

  //  Um intervalo perdido num corte: os extremos tirados das médias dele
  //  entram na mínima, mas não no tempo conhecido.
  MinutoEletrico perdido = {};
  perdido.utc            = DIA + 7200;
  perdido.temTensao[0]   = true;
  perdido.tensao[0]      = 2100;
  ExtremosEletricos dasMedias;
  eletricoExtremosDoMinuto(perdido, dasMedias);
  eletricoSomarExtremos(dias, LIGACOES, dasMedias, false);
  eletricoIndicadores(dias, LIGACOES, 1, DIA + 43200, nullptr, r);
  conferir("a mínima das médias", r.tensao[0].minima.valor, 2100);
  conferir("reconstruída", r.tensao[0].minima.medido, 0);
  conferir("no minuto dela", r.tensao[0].minima.utc, DIA + 7200);
  conferir("sem tempo conhecido a mais (1 de 144)", r.tensao[0].conhecidoDosExtremos, 6);

  //  Uma leitura numa janela de 5 min ainda aberta conta logo na máxima.
  ParametrosDoMotorEletrico p = {false, 0};
  eletricoIniciar(motor, p, LIGACOES);
  eletricoAmostrarTensao(motor, 0, DIA + 43000, 2600, 999);
  conferir("a janela aberta", eletricoExtremosAbertos(motor), DIA + 42900);
  conferir("o minuto aberto", eletricoMinutoAberto(motor), DIA + 42960);
  eletricoIndicadores(dias, LIGACOES, 1, DIA + 43200, &motor, r);
  conferir("a máxima da janela aberta", r.tensao[0].maxima.valor, 2600);
  conferir("medida", r.tensao[0].maxima.medido, 1);
  conferir("a média não a conta", r.tensao[0].media, 2400);
}

static void ensaiarDiaEmCurso() {
  titulo("O dia legal pela fronteira (Lisboa, com a mudança de hora)");
  const LigacoesDoMotor datas = {nullptr, horaLegalLisboa};
  //  Outubro de 2026 (dia 25 de 25 h) e março (dia 29 de 23 h), minuto a minuto.
  const int64_t inicios[2] = {motorDiasDesdeEpoca(20261023) * MOTOR_DIA_S, motorDiasDesdeEpoca(20260327) * MOTOR_DIA_S};
  int64_t       diferentes = 0, perguntas = 0;
  for (uint8_t k = 0; k < 2; k++) {
    DiaLegalEmCurso dia = {};
    for (int64_t utc = inicios[k]; utc < inicios[k] + 4 * MOTOR_DIA_S; utc += 60) {
      const int32_t antes = dia.data;
      const int32_t pela  = eletricoDataLegal(LISBOA, utc, &dia);
      if (dia.data != antes) perguntas++;
      if (pela != motorDataLegal(datas, utc)) diferentes++;
    }
  }
  conferir("minutos com o dia errado", diferentes, 0);
  conferir("dias atravessados (4 + 5, o último de março já é dia 31; em vez de 11520 perguntas)", perguntas, 9);

  DiaLegalEmCurso dia = {};
  eletricoDataLegal(LISBOA, motorDiasDesdeEpoca(20261025) * MOTOR_DIA_S + 43200, &dia);
  conferir("25 de outubro tem 25 h", dia.fimUtc - dia.inicioUtc, 25 * 3600);
  eletricoDataLegal(LISBOA, motorDiasDesdeEpoca(20260329) * MOTOR_DIA_S + 43200, &dia);
  conferir("29 de março tem 23 h", dia.fimUtc - dia.inicioUtc, 23 * 3600);
}

static void ensaiarEmpateERetoma() {
  titulo("O empate, e o que ficou a meio antes de um reinício");
  eletricoLimparResumos(dias);
  MinutoEletrico m = {};
  m.utc            = DIA + 600;
  m.temTensao[0]   = true;
  m.tensao[0]      = 2300;
  ExtremosEletricos x;
  eletricoExtremosDoMinuto(m, x);
  eletricoSomarExtremos(dias, LIGACOES, x, false);
  ExtremosEletricos lido = {};
  lido.utc               = DIA + 600;
  lido.tensaoMinima[0]   = {true, false, 2300, DIA + 600, 0};
  eletricoSomarExtremos(dias, LIGACOES, lido);
  IndicadoresEletricos r = {};
  eletricoIndicadores(dias, LIGACOES, 1, DIA + 3600, nullptr, r);
  conferir("no empate do mesmo segundo, a leitura ganha à média", r.tensao[0].minima.adaptado, 0);

  //  O mesmo valor mais tarde: fica o mais recente, seja de onde for.
  MinutoEletrico depois = m;
  depois.utc            = DIA + 1800;
  eletricoExtremosDoMinuto(depois, x);
  eletricoSomarExtremos(dias, LIGACOES, x, false);
  eletricoIndicadores(dias, LIGACOES, 1, DIA + 3600, nullptr, r);
  conferir("no empate, fica o mais recente", r.tensao[0].minima.utc, DIA + 1800);

  //  Antes do reinício: uma leitura de 230,0 V no minuto e nos 5 min abertos.
  ParametrosDoMotorEletrico p = {false, 0};
  eletricoIniciar(motor, p, LIGACOES);
  eletricoAmostrarTensao(motor, 0, DIA + 610, 2300, 1);
  MinutoEletrico    minuto;
  ExtremosEletricos extremos;
  conferir("há minuto parcial", eletricoMinutoParcial(motor, minuto), 1);
  conferir("há extremos parciais", eletricoExtremosParciais(motor, extremos), 1);
  conferir("o minuto parcial", minuto.tensao[0], 2300);

  //  Depois: retoma-se, e chega uma leitura de 240,0 V no mesmo minuto.
  minutosFechados = extremosFechados = 0;
  eletricoIniciar(motor, p, LIGACOES);
  eletricoRetomarMinuto(motor, minuto);
  eletricoRetomarExtremos(motor, extremos);
  eletricoAmostrarTensao(motor, 0, DIA + 640, 2400, 2);
  eletricoFecharPorTempo(motor, DIA + 1200);
  conferir("o minuto junta a parcial e a nova", ultimoMinuto.tensao[0], 2351);
  conferir("os extremos juntam as duas: mínima", ultimosExtremos.tensaoMinima[0].valor, 2300);
  conferir("máxima", ultimosExtremos.tensaoMaxima[0].valor, 2400);
}

static void ensaiarFormatoDaAparente() {
  titulo("A aparente nos ficheiros");
  //  Todos os VA até 250 kVA: o erro máximo de cada escalão, e a ordem.
  int64_t erro[4] = {0, 0, 0, 0}, desordem = 0;
  uint16_t anterior = 0;
  for (uint32_t va = 0; va <= 250000; va++) {
    const uint16_t c = eletricoCodificarVa(va);
    int64_t        e = (int64_t)eletricoDescodificarVa(c) - (int64_t)va;
    if (e < 0) e = -e;
    const uint8_t i = va < 5000 ? 0 : va < 15000 ? 1 : va < 55000 ? 2 : 3;
    if (e > erro[i]) erro[i] = e;
    if (c < anterior) desordem++;
    anterior = c;
  }
  conferir("até 5 kVA é exato", erro[0], 0);
  conferir("até 15 kVA, erro máximo", erro[1], 2);
  conferir("até 55 kVA", erro[2], 25);
  conferir("até 250 kVA", erro[3], 250);
  conferir("os códigos crescem com a potência", desordem, 0);
  int64_t diferentes = 0;
  for (uint16_t c = 0; c <= 8190; c++) if (eletricoCodificarVa(eletricoDescodificarVa(c)) != c) diferentes++;
  conferir("ida e volta dos 8191 códigos", diferentes, 0);
  conferir("300 kVA ficam em 250", eletricoDescodificarVa(eletricoCodificarVa(300000)), 250000);
  conferir("o maior VA possível também", eletricoDescodificarVa(eletricoCodificarVa(0xFFFFFFFFUL)), 250000);

  uint32_t i = 0, e = 0;
  uint8_t  s = 0;
  conferir("junta e separa", eletricoSepararAparente(eletricoJuntarAparente(5000, 2000, 30), i, e, s), 1);
  conferir("importada", i, 5000);
  conferir("exportada", e, 2000);
  conferir("segundos", s, 30);
  conferir("tudo a 1 é sem valor", eletricoSepararAparente(0xFFFFFFFFUL, i, e, s), 0);
  conferir("os dois no máximo não são o sem valor",
           eletricoJuntarAparente(999999, 999999, SEGUNDOS_SEM_VALOR) != APARENTE_SEM_VALOR_NO_REGISTO, 1);
}

static void ensaiarSentidos() {
  titulo("Um minuto com os dois sentidos");
  ParametrosDoMotorEletrico p = {false, 0};
  eletricoIniciar(motor, p, LIGACOES);
  const int64_t t = DIA + 7200;
  //  30 s a importar 10 kVA e 30 s a exportar 4 kVA, de 10 em 10 s.
  for (int64_t k = 0; k < 6; k++) {
    eletricoAmostrarAparente(motor, SERIE_TOTAL, t + k * 10, k < 3 ? 10000 : 0, k < 3 ? 0 : 4000, k + 1);
  }
  MinutoEletrico parcial;
  eletricoMinutoParcial(motor, parcial);
  eletricoFecharPorTempo(motor, t + 600);
  conferir("importada", ultimoMinuto.importada[SERIE_TOTAL], 5000);
  conferir("exportada", ultimoMinuto.exportada[SERIE_TOTAL], 2000);
  conferir("a soma", ultimoMinuto.aparente[SERIE_TOTAL], 7000);
  conferir("segundos a importar", ultimoMinuto.segundosAImportar[SERIE_TOTAL], 30);
  conferir("máxima importada", ultimosExtremos.importadaMaxima[SERIE_TOTAL].valor, 10000);
  conferir("máxima exportada", ultimosExtremos.exportadaMaxima[SERIE_TOTAL].valor, 4000);

  eletricoIniciar(motor, p, LIGACOES);
  eletricoRetomarMinuto(motor, parcial);
  eletricoFecharPorTempo(motor, t + 600);
  conferir("retomado: importada", ultimoMinuto.importada[SERIE_TOTAL], 5000);
  conferir("retomado: segundos", ultimoMinuto.segundosAImportar[SERIE_TOTAL], 30);

  eletricoIniciar(motor, p, LIGACOES);
  eletricoAmostrarAparente(motor, SERIE_TOTAL, t, 0, 4000, 1);
  eletricoFecharPorTempo(motor, t + 600);
  conferir("só a exportar: 0 s", ultimoMinuto.segundosAImportar[SERIE_TOTAL], 0);

  titulo("Trifásico: duas fases a importar 3 kVA e uma a exportar 4");
  ParametrosDoMotorEletrico tri = {true, 0};
  eletricoIniciar(motor, tri, LIGACOES);
  eletricoAmostrarAparente(motor, SERIE_L1, t, 3000, 0, 1);
  eletricoAmostrarAparente(motor, SERIE_L2, t, 3000, 0, 1);
  eletricoAmostrarAparente(motor, SERIE_L3, t, 0, 4000, 1);
  eletricoAmostrarAparente(motor, SERIE_TOTAL, t, 6000, 4000, 1);
  eletricoFecharPorTempo(motor, t + 600);
  conferir("total importada", ultimoMinuto.importada[SERIE_TOTAL], 6000);
  conferir("total exportada", ultimoMinuto.exportada[SERIE_TOTAL], 4000);
  conferir("a máxima que conta é a importada", eletricoAparenteMaxima(ultimosExtremos, SERIE_TOTAL, false).valor, 6000);
  conferir("a média também", eletricoAparenteMedia(ultimoMinuto, SERIE_TOTAL, false), 6000);
  conferir("a fase que só exporta: zero", eletricoAparenteMaxima(ultimosExtremos, SERIE_L3, false).valor, 0);
  conferir("com o controlo da exportação, a dela", eletricoAparenteMaxima(ultimosExtremos, SERIE_L3, true).valor, 4000);
  conferir("e injetada", eletricoAparenteMaxima(ultimosExtremos, SERIE_L3, true).injetada, 1);
  conferir("a fase que importa, consumida", eletricoAparenteMaxima(ultimosExtremos, SERIE_L1, true).injetada, 0);
  conferir("o total, consumido", eletricoAparenteMaxima(ultimosExtremos, SERIE_TOTAL, true).injetada, 0);
  conferir("e no total, o maior sentido", eletricoAparenteMedia(ultimoMinuto, SERIE_TOTAL, true), 6000);
  conferir("nos cabos, os dois", ultimosExtremos.totalMaximo.valor, 10000);

  titulo("O máximo nos cabos, em 6 bits");
  conferir("7 a importar, 4 a exportar, 10 nos cabos: ponto", eletricoPontoDoTotal(7000, 4000, 10000), 47);
  conferir("lido", eletricoTotalDoPonto(7000, 4000, 47), 10032);
  conferir("nunca juntos", eletricoTotalDoPonto(7000, 4000, eletricoPontoDoTotal(7000, 4000, 7000)), 7000);
  conferir("no mesmo instante", eletricoTotalDoPonto(7000, 4000, eletricoPontoDoTotal(7000, 4000, 11000)), 11000);
  conferir("sem exportação", eletricoTotalDoPonto(7000, 0, eletricoPontoDoTotal(7000, 0, 7000)), 7000);
  conferir("um registo antigo: o maior dos dois", eletricoTotalDoPonto(7000, 4000, 63), 7000);
  //  Um varrimento largo: o erro nunca passa de 0,8 % do valor, mais o
  //  arredondamento dos próprios VA.
  uint32_t piores = 0;
  for (uint32_t i = 0; i <= 60000; i += 377) {
    for (uint32_t e = 0; e <= 60000; e += 491) {
      const uint32_t maior = i > e ? i : e, menor = i > e ? e : i;
      for (uint32_t k = 0; k <= 8; k++) {
        const uint32_t total = maior + menor * k / 8;
        const uint32_t ri = eletricoDescodificarVa(eletricoCodificarVa(i)), re = eletricoDescodificarVa(eletricoCodificarVa(e));
        const uint32_t lido  = eletricoTotalDoPonto(ri, re, eletricoPontoDoTotal(i, e, total));
        const uint32_t erro  = lido > total ? lido - total : total - lido;
        const uint32_t folga = (maior > 55000) ? 502 : (maior > 15000) ? 52 : 7;
        if (erro > total * 81 / 10000 + folga) piores++;
      }
    }
  }
  conferir("valores com erro a mais", piores, 0);
}

extern "C" int correr() {
  ensaiarFormatoDaAparente();
  ensaiarSentidos();
  ensaiarContas();
  ensaiarIcp();
  ensaiarJanelaHoraria();
  ensaiarMotorMonofasico();
  ensaiarMotorTrifasico();
  ensaiarResumos();
  ensaiarDiaEmCurso();
  ensaiarEmpateERetoma();
  texto(falhas == 0 ? "Tudo certo." : "Há falhas: ");
  if (falhas != 0) numero(falhas);
  fim();
  return falhas;
}
