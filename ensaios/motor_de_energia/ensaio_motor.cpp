// ============================================================================
//  ensaio_motor.cpp — O dia típico e a repartição de lacunas, fora da placa
//
//  Compila-se com o motor_de_energia.cpp para wasm32 e corre no Node. As
//  ligações são de brincar: hora legal = UTC (novembro), e uns períodos
//  inventados, mas com mudanças à meia hora como os verdadeiros.
// ============================================================================

#include "motor_de_energia.h"

#include <string.h>

//  Os números da PeriodoHorario.
static const int8_t PERIODO_VAZIO = 1, PERIODO_PONTA = 2, PERIODO_CHEIA = 3;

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
static char    linha[256];
static int     usado = 0;
static void    texto(const char* t) { while (*t && usado < 250) linha[usado++] = *t++; }
static void    numero(int64_t v) {
  char tmp[24];
  int  n = 0;
  bool negativo = v < 0;
  uint64_t u = negativo ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
  do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u);
  if (negativo) linha[usado++] = '-';
  while (n) linha[usado++] = tmp[--n];
}
static void fim() {
  imprimir(linha, usado);
  usado = 0;
}

static int falhas = 0;
static void conferir(const char* nome, int64_t obtido, int64_t esperado, int64_t folga = 0) {
  const int64_t d = obtido - esperado;
  const bool    ok = (d <= folga && d >= -folga);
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

//  Diário: vazio 22–8, ponta 9:00–10:30 e 18:00–20:30, cheia o resto.
//  Semanal: domingo vazio; sábado vazio até 9:30 e depois cheia; úteis vazio
//  até 7:00, ponta 9:30–12:00, cheia o resto.
static bool classificar(void*, int64_t utc, int8_t& diario, int8_t& semanal) {
  const int64_t m   = (utc % MOTOR_DIA_S) / 60;
  const int64_t dow = (utc / MOTOR_DIA_S + 4) % 7;   // 0 = domingo
  if (m < 8 * 60 || m >= 22 * 60)                                         diario = PERIODO_VAZIO;
  else if ((m >= 9 * 60 && m < 630) || (m >= 18 * 60 && m < 20 * 60 + 30)) diario = PERIODO_PONTA;
  else                                                                     diario = PERIODO_CHEIA;
  if (dow == 0)      semanal = PERIODO_VAZIO;
  else if (dow == 6) semanal = (m < 570) ? PERIODO_VAZIO : PERIODO_CHEIA;
  else if (m < 7 * 60) semanal = PERIODO_VAZIO;
  else if (m >= 570 && m < 12 * 60) semanal = PERIODO_PONTA;
  else semanal = PERIODO_CHEIA;
  return true;
}

static const LigacoesDoMotor LIGACOES = {nullptr, horaLegal, classificar, nullptr, nullptr, nullptr, nullptr, nullptr};

// --- o motor ----------------------------------------------------------------
static CasaDoAnel     anel[NUMERO_DE_CASAS_DO_ANEL];
static DiaTipico      dia;
static MotorDeEnergia motor;

static const int64_t INICIO = 1793577600LL;              // 2026-11-02 00:00 UTC, segunda
static const int64_t ATE    = (INICIO + 7 * MOTOR_DIA_S) / MOTOR_QUARTO_S;

static void comecar(bool peloPerfil) {
  ParametrosDoMotor p = {};
  p.lacunasPeloPerfil = peloPerfil;
  motorIniciar(motor, 0, anel, &dia, p, LIGACOES);
  motorLimparAte(motor, ATE);
}

static CasaDoAnel& casa(int64_t q) { return *const_cast<CasaDoAnel*>(motorCasa(motor, q)); }

//  Um quarto com uma potência de consumo, e os segundos conhecidos.
static void encher(int64_t q, int64_t watts, int64_t segundos) {
  CasaDoAnel& c              = casa(q);
  c.energia[CONTA_CONSUMO]   = (uint32_t)(watts * segundos / 3600);
  c.segundosConhecidos       = (uint16_t)segundos;
}

static int64_t simples(uint8_t h) { return motorSimplesDaHora(dia.horas[h], CONTA_CONSUMO); }

static int64_t somaDoCiclo(uint8_t ciclo, int8_t periodo) {
  int64_t soma = 0;
  for (uint8_t h = 0; h < MOTOR_HORAS_DO_DIA; h++) {
    for (uint8_t p = 0; p < PERIODOS_POR_CICLO; p++) {
      if (periodo < 0 || p + 1 == periodo) soma += dia.horas[h].porCiclo[ciclo][CONTA_CONSUMO][p];
    }
  }
  return soma;
}

// --- os ensaios -------------------------------------------------------------

static void semanaConstante() {
  texto("1. sete dias a 1 kW");
  fim();
  comecar(true);
  for (int64_t q = ATE - 672; q < ATE; q++) encher(q, 1000, 900);
  motorRefazerDiaTipico(motor, ATE);
  conferir("horas válidas", dia.horasValidas, 24);
  conferir("útil", dia.util, 1);
  conferir("hora 0, mWh", simples(0), 1000000);
  conferir("hora 13, mWh", simples(13), 1000000);
  conferir("dia, mWh", somaDoCiclo(MOTOR_CICLO_DIARIO, -1), 24000000);
  conferir("diário vazio (10 h)", somaDoCiclo(MOTOR_CICLO_DIARIO, PERIODO_VAZIO), 10000000);
  conferir("diário ponta (4 h)", somaDoCiclo(MOTOR_CICLO_DIARIO, PERIODO_PONTA), 4000000);
  conferir("diário cheia (10 h)", somaDoCiclo(MOTOR_CICLO_DIARIO, PERIODO_CHEIA), 10000000);
  conferir("semanal, o dia todo", somaDoCiclo(MOTOR_CICLO_SEMANAL, -1), 24000000, 24);
  //  Semanal vazio: úteis 7 h × 5, sábado 9,5 h, domingo 24 h, a dividir por 7.
  conferir("semanal vazio, mWh", somaDoCiclo(MOTOR_CICLO_SEMANAL, PERIODO_VAZIO), (35000000 + 9500000 + 24000000) / 7, 24);
  conferir("perfil hora 5, W", motorPerfilEmWatts(motor, 5, CONTA_CONSUMO), 1000);
}

static void umDiaSo() {
  texto("2. só o último dia");
  fim();
  comecar(true);
  for (int64_t q = ATE - 96; q < ATE; q++) encher(q, 1000, 900);
  motorRefazerDiaTipico(motor, ATE);
  conferir("horas válidas", dia.horasValidas, 0);
  conferir("útil", dia.util, 0);
  conferir("perfil hora 5, W (a zero)", motorPerfilEmWatts(motor, 5, CONTA_CONSUMO), 0);
}

//  Dois dias, só com as horas 0 a (ultima), a 100 W × (hora + 1).
static void meioDia(uint8_t ultima) {
  comecar(true);
  for (int64_t d = 0; d < 2; d++) {
    const int64_t q0 = ATE - 96 * (d + 1);
    for (uint8_t h = 0; h <= ultima; h++) {
      for (uint8_t k = 0; k < 4; k++) encher(q0 + h * 4 + k, 100 * (h + 1), 900);
    }
  }
  motorRefazerDiaTipico(motor, ATE);
}

static void interpolacao() {
  texto("3. dois dias, só das 0 às 12 h");
  fim();
  meioDia(11);
  conferir("horas válidas", dia.horasValidas, 12);
  conferir("útil", dia.util, 1);
  conferir("hora 11, mWh", simples(11), 1200000);
  conferir("hora 12, entre a 11 e a 0", simples(12), (1200000LL * 12 + 100000) / 13, 1);
  conferir("hora 18, entre a 11 e a 0", simples(18), (1200000LL * 6 + 100000 * 7) / 13, 1);
  conferir("hora 23, entre a 11 e a 0", simples(23), (1200000LL * 1 + 100000 * 12) / 13, 1);

  texto("4. dois dias, só das 0 às 11 h");
  fim();
  meioDia(10);
  conferir("horas válidas", dia.horasValidas, 11);
  conferir("útil", dia.util, 0);
}

static void horaIncertaEMeioQuarto() {
  texto("5. a hora incerta não conta; meio quarto vale pela taxa");
  fim();
  comecar(true);
  for (int64_t q = ATE - 672; q < ATE - 96; q++) encher(q, 1000, 900);
  for (int64_t q = ATE - 96; q < ATE; q++) {
    encher(q, 10000, 900);
    CasaDoAnel& c                   = casa(q);
    c.energiaHoraIncerta[CONTA_CONSUMO] = c.energia[CONTA_CONSUMO];
    c.segundosHoraIncerta           = 900;
  }
  //  O dia antes do último, a meio tempo e meia energia.
  for (int64_t q = ATE - 192; q < ATE - 96; q++) encher(q, 1000, 450);
  motorRefazerDiaTipico(motor, ATE);
  conferir("horas válidas", dia.horasValidas, 24);
  conferir("hora 7, mWh", simples(7), 1000000);
  conferir("dias da hora 7 (6: o incerto não conta)", dia.horas[7].dias, 6);
  conferir("segundos da janela", dia.segundos, (5LL * 96 * 900) + (96LL * 450));
}

//  Postes de 5 em 5 min com 600 W, e 2400 W das 18 às 22 h.
static int64_t potencia(int64_t utc) {
  const int64_t h = (utc % MOTOR_DIA_S) / 3600;
  return (h >= 18 && h < 22) ? 2400 : 600;
}

static void lacunaPeloPerfil(bool comDias) {
  comecar(true);
  const int64_t desde   = comDias ? INICIO : INICIO + 6 * MOTOR_DIA_S + 18 * 3600;   // cada hora uma vez
  const int64_t lacuna  = INICIO + 7 * MOTOR_DIA_S + 17 * 3600;   // 9/11 17:00
  const int64_t fecho   = lacuna + 5 * 3600;                      // 22:00
  int64_t       total   = 1000000;
  for (int64_t t = desde; t <= lacuna; t += MOTOR_INTERVALO_S) {
    if (t > desde) total += potencia(t - 1) * MOTOR_INTERVALO_S / 3600;
    motorReceberPoste(motor, t, total, 0, 0, 0, 0);
  }
  for (int64_t t = lacuna + MOTOR_INTERVALO_S; t < fecho; t += MOTOR_INTERVALO_S) motorRegistoEmFalta(motor, t);
  const int64_t energia = 600 + 4 * 2400;                         // 1 h a 600 W, 4 h a 2400 W
  motorReceberPoste(motor, fecho, total + energia, 0, 0, 0, 0);

  int64_t soma = 0;
  for (int64_t q = lacuna / MOTOR_QUARTO_S; q < fecho / MOTOR_QUARTO_S; q++) soma += casa(q).energia[CONTA_CONSUMO];
  conferir("a lacuna soma a energia toda, Wh", soma, energia);
  if (comDias) {
    conferir("lacunas pelo perfil", motor.contadores.lacunasPeloPerfil, 1);
    conferir("última lacuna pelo perfil", motor.ultimaLacunaPeloPerfilUtc, lacuna);
    conferir("dia típico até ao quarto da lacuna", motor.diaTipico->ateQuarto, lacuna / MOTOR_QUARTO_S);
    conferir("quarto das 17:00, Wh", casa(lacuna / MOTOR_QUARTO_S).energia[CONTA_CONSUMO], 150, 1);
    conferir("quarto das 19:00, Wh", casa((lacuna + 7200) / MOTOR_QUARTO_S).energia[CONTA_CONSUMO], 600, 1);
  } else {
    conferir("lacunas a potência constante", motor.contadores.lacunasAPotenciaConstante, 1);
    conferir("quarto das 17:00, Wh (por igual)", casa(lacuna / MOTOR_QUARTO_S).energia[CONTA_CONSUMO], energia / 20, 1);
  }
}

static void lacunas() {
  texto("6. lacuna das 17 às 22 h, com sete dias de forma");
  fim();
  lacunaPeloPerfil(true);
  texto("7. a mesma lacuna, com um dia só");
  fim();
  lacunaPeloPerfil(false);
}

//  O atalho da motorMultiplicarDividir (x < 2^31 e y < 2^32) tem de dar o
//  mesmo que a divisão de 128 bits. Com x entre 2^31 e 2^32 e y pequeno, a
//  ordem (x, y) vai pela divisão longa e a (y, x) pelo atalho: o produto é o
//  mesmo, e as duas têm de coincidir.
static void multiplicarDividir() {
  texto("8. o atalho da multiplicação e divisão");
  fim();
  conferir("(2^31-1)(2^32-1), atalho", motorMultiplicarDividir(2147483647LL, 4294967295LL, 1),
           9223372030412324865LL);
  conferir("2^31 (2^32-1), divisão longa", motorMultiplicarDividir(2147483648LL, 4294967295LL, 1),
           9223372034707292160LL);
  conferir("-(2^31-1)(2^32-1)/(2^32-1)", motorMultiplicarDividir(-2147483647LL, 4294967295LL, 4294967295LL),
           -2147483647LL);
  conferir("7/2 arredonda para longe do zero", motorMultiplicarDividir(7, 1, 2), 4);
  conferir("-7/2 arredonda para longe do zero", motorMultiplicarDividir(-7, 1, 2), -4);
  conferir("(2^40+1)/2, divisão longa", motorMultiplicarDividir(1099511627777LL, 1, 2), 549755813889LL);
  conferir("uma hora normalizada, mWh", motorMultiplicarDividir(48000, MOTOR_HORA_S * 1000LL, 604800), 285714);

  uint64_t semente = 12345;
  int      diferentes = 0;
  for (int i = 0; i < 20000; i++) {
    semente = semente * 6364136223846793005ULL + 1442695040888963407ULL;
    const int64_t x = 2147483648LL + (int64_t)((semente >> 16) % 2147483648ULL);    // 2^31 .. 2^32-1
    semente = semente * 6364136223846793005ULL + 1442695040888963407ULL;
    const int64_t y = 1 + (int64_t)((semente >> 20) % 2000000ULL);
    semente = semente * 6364136223846793005ULL + 1442695040888963407ULL;
    const int64_t c = 1 + (int64_t)((semente >> 8) % 1000000000000ULL);
    const int64_t a = (i & 1) ? -x : x;
    const int64_t b = (i & 2) ? -y : y;
    if (motorMultiplicarDividir(a, b, c) != motorMultiplicarDividir(b, a, c)) diferentes++;
  }
  conferir("atalho e divisão longa diferentes, em 20000", diferentes, 0);
}

extern "C" int correr() {
  semanaConstante();
  umDiaSo();
  interpolacao();
  horaIncertaEMeioQuarto();
  lacunas();
  multiplicarDividir();
  texto(falhas == 0 ? "tudo certo" : "HÁ FALHAS: ");
  if (falhas) numero(falhas);
  fim();
  return falhas;
}
