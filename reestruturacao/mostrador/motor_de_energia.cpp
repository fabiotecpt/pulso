// ============================================================================
//  motor_de_energia.cpp — O método dos postes, das lacunas e do anel
//
//  Puro: só o motor e as ligações. Ver o motor_de_energia.h.
// ============================================================================

#include "motor_de_energia.h"

#include <string.h>

// ---------------------------------------------------------------------------
//  Contas pequenas
// ---------------------------------------------------------------------------

int64_t motorDividirArredondado(int64_t numerador, int64_t denominador) {
  if (denominador <= 0) return 0;
  if (numerador >= 0) return (numerador + denominador / 2LL) / denominador;
  return -((-numerador + denominador / 2LL) / denominador);
}

//  a × b ÷ c ao mais próximo, com o produto em 128 bits feitos de dois de 64:
//  o perfil em µWh/s faz pesos que, vezes a energia de uma lacuna longa, não
//  cabem em 64. Só inteiros, para dar o mesmo no ESP32 e no browser.
int64_t motorMultiplicarDividir(int64_t a, int64_t b, int64_t c) {
  if (c <= 0) return 0;
  const bool     negativo = (a < 0) != (b < 0);
  const uint64_t x        = (a < 0) ? (uint64_t)0 - (uint64_t)a : (uint64_t)a;
  const uint64_t y        = (b < 0) ? (uint64_t)0 - (uint64_t)b : (uint64_t)b;
  const uint64_t d        = (uint64_t)c;

  // --- o produto: alto e baixo ---
  const uint64_t x0 = x & 0xFFFFFFFFULL, x1 = x >> 32;
  const uint64_t y0 = y & 0xFFFFFFFFULL, y1 = y >> 32;
  const uint64_t p00 = x0 * y0, p01 = x0 * y1, p10 = x1 * y0, p11 = x1 * y1;
  const uint64_t meio = (p00 >> 32) + (p01 & 0xFFFFFFFFULL) + (p10 & 0xFFFFFFFFULL);
  uint64_t       baixo = (meio << 32) | (p00 & 0xFFFFFFFFULL);
  uint64_t       alto  = p11 + (p01 >> 32) + (p10 >> 32) + (meio >> 32);

  // --- mais meio divisor, para arredondar ---
  const uint64_t antes = baixo;
  baixo += d / 2;
  if (baixo < antes) alto++;

  // --- a divisão: o quociente tem de caber em 63 bits ---
  if (alto >= d) return negativo ? INT64_MIN : INT64_MAX;
  uint64_t resto = alto;
  uint64_t quociente = 0;
  for (int8_t bit = 63; bit >= 0; bit--) {
    const bool transporte = (resto >> 63) != 0;
    resto = (resto << 1) | ((baixo >> bit) & 1ULL);
    quociente <<= 1;
    if (transporte || resto >= d) {
      resto -= d;
      quociente |= 1ULL;
    }
  }
  if (quociente > (uint64_t)INT64_MAX) return negativo ? INT64_MIN : INT64_MAX;
  return negativo ? -(int64_t)quociente : (int64_t)quociente;
}

//  Uma soma para os campos de 32 bits das casas, que nunca passa dos limites.
static uint32_t motorSomar32(uint32_t atual, int64_t mais) {
  int64_t soma = (int64_t)atual + mais;
  if (soma < 0) soma = 0;
  if (soma > (int64_t)0xFFFFFFFFLL) soma = (int64_t)0xFFFFFFFFLL;
  return (uint32_t)soma;
}

//  E para os segundos de uma casa, que não passam de um quarto.
static uint16_t motorSomarSegundos(uint16_t atual, int64_t mais) {
  int64_t soma = (int64_t)atual + mais;
  if (soma < 0) soma = 0;
  if (soma > MOTOR_QUARTO_S) soma = MOTOR_QUARTO_S;
  return (uint16_t)soma;
}

void motorBalanco(int64_t importado, int64_t exportado, int64_t energia[NUMERO_DE_CONTAS_DA_ENERGIA]) {
  energia[CONTA_CONSUMO]   = (importado > exportado) ? importado - exportado : 0;
  energia[CONTA_EXCEDENTE] = (exportado > importado) ? exportado - importado : 0;
  int64_t cancelado        = (importado < exportado) ? importado : exportado;
  energia[CONTA_CANCELADO] = (cancelado < 0) ? 0 : cancelado;
}

static void motorCeder(const MotorDeEnergia& m) {
  if (m.ligacoes.ceder != nullptr) m.ligacoes.ceder(m.ligacoes.contexto);
}

//  O período de um UTC no ciclo do contador, ou -1 por classificar.
static int8_t motorPeriodoNoCiclo(const MotorDeEnergia& m, int64_t utc) {
  int8_t diario = -1, semanal = -1;
  if (m.ligacoes.classificar == nullptr ||
      !m.ligacoes.classificar(m.ligacoes.contexto, utc, diario, semanal)) {
    return -1;
  }
  return m.parametros.cicloSemanal ? semanal : diario;
}

static bool motorHoraLegal(const LigacoesDoMotor& l, int64_t utc, HoraLegalDoMotor& h) {
  h = HoraLegalDoMotor();
  return l.horaLegal != nullptr && utc > 0 && l.horaLegal(l.contexto, utc, h);
}

// ---------------------------------------------------------------------------
//  Datas legais
// ---------------------------------------------------------------------------

int32_t motorData(int32_t ano, int32_t mes, int32_t dia) { return ano * 10000 + mes * 100 + dia; }

int64_t motorDiasDesdeEpoca(int32_t data) {
  int64_t       ano = data / 10000;
  const int64_t mes = (data / 100) % 100;
  const int64_t dia = data % 100;
  if (mes <= 2) ano--;
  const int64_t era      = (ano >= 0 ? ano : ano - 399) / 400;
  const int64_t anoDaEra = ano - era * 400;
  const int64_t diaDoAno = (153 * (mes + (mes > 2 ? -3 : 9)) + 2) / 5 + dia - 1;
  const int64_t diaDaEra = anoDaEra * 365 + anoDaEra / 4 - anoDaEra / 100 + diaDoAno;
  return era * 146097 + diaDaEra - 719468;
}

int32_t motorDataDeDias(int64_t dias) {
  dias += 719468;
  const int64_t era      = (dias >= 0 ? dias : dias - 146096) / 146097;
  const int64_t diaDaEra = dias - era * 146097;
  const int64_t anoDaEra = (diaDaEra - diaDaEra / 1460 + diaDaEra / 36524 - diaDaEra / 146096) / 365;
  const int64_t diaDoAno = diaDaEra - (365 * anoDaEra + anoDaEra / 4 - anoDaEra / 100);
  const int64_t mp       = (5 * diaDoAno + 2) / 153;
  const int64_t dia      = diaDoAno - (153 * mp + 2) / 5 + 1;
  const int64_t mes      = mp + (mp < 10 ? 3 : -9);
  const int64_t ano      = anoDaEra + era * 400 + (mes <= 2 ? 1 : 0);
  return motorData((int32_t)ano, (int32_t)mes, (int32_t)dia);
}

int32_t motorDataMenosDias(int32_t data, int32_t dias) {
  return motorDataDeDias(motorDiasDesdeEpoca(data) - (int64_t)dias);
}

int32_t motorMesSeguinte(int32_t data) {
  int32_t ano = data / 10000;
  int32_t mes = (data / 100) % 100 + 1;
  if (mes == 13) {
    mes = 1;
    ano++;
  }
  return motorData(ano, mes, data % 100);
}

int32_t motorInicioDaFatura(int32_t data, uint8_t diaDeFaturacao) {
  int32_t       ano = data / 10000;
  int32_t       mes = (data / 100) % 100;
  const int32_t dia = data % 100;
  if (dia < (int32_t)diaDeFaturacao) {
    mes--;
    if (mes == 0) {
      mes = 12;
      ano--;
    }
  }
  return motorData(ano, mes, (int32_t)diaDeFaturacao);
}

int32_t motorDataLegal(const LigacoesDoMotor& ligacoes, int64_t utc) {
  HoraLegalDoMotor h;
  if (!motorHoraLegal(ligacoes, utc, h)) return 0;
  return motorData(h.ano, h.mes, h.dia);
}

int64_t motorMeiaNoite(const LigacoesDoMotor& ligacoes, int32_t data, int64_t referenciaUtc) {
  HoraLegalDoMotor h;
  if (data == 0 || !motorHoraLegal(ligacoes, referenciaUtc, h)) return 0;

  const int32_t daReferencia = motorData(h.ano, h.mes, h.dia);
  const int64_t conta =
      referenciaUtc - ((int64_t)h.hora * 3600LL + (int64_t)h.minuto * 60LL + (int64_t)h.segundo) -
      (motorDiasDesdeEpoca(daReferencia) - motorDiasDesdeEpoca(data)) * MOTOR_DIA_S;

  //  Num dia com mudança de hora pelo meio, a conta sozinha erra uma hora.
  static const int64_t AJUSTES[3] = {0LL, -3600LL, 3600LL};
  for (uint8_t i = 0; i < 3; i++) {
    const int64_t    candidato = conta + AJUSTES[i];
    HoraLegalDoMotor c;
    if (!motorHoraLegal(ligacoes, candidato, c)) continue;
    if (c.hora == 0 && c.minuto == 0 && c.segundo == 0 && motorData(c.ano, c.mes, c.dia) == data) {
      return candidato;
    }
  }
  return conta;
}

int64_t motorInicioDoMesUtcAnterior(int64_t utc) {
  const int32_t data = motorDataDeDias(utc / MOTOR_DIA_S);
  int32_t       ano  = data / 10000;
  int32_t       mes  = (data / 100) % 100 - 1;
  if (mes == 0) {
    mes = 12;
    ano--;
  }
  return motorDiasDesdeEpoca(motorData(ano, mes, 1)) * MOTOR_DIA_S;
}

// ---------------------------------------------------------------------------
//  O anel
// ---------------------------------------------------------------------------
//  Uma casa pertence ao anel se o quarto dela for o mais recente já limpo ou
//  um dos 771 anteriores; os outros quartos não têm casa.

void motorLimparAte(MotorDeEnergia& m, int64_t quarto) {
  if (m.anel == nullptr || quarto <= 0) return;
  if (m.quartoLimpo < 0) {
    memset(m.anel, 0, sizeof(CasaDoAnel) * NUMERO_DE_CASAS_DO_ANEL);
    m.quartoLimpo = quarto;
    return;
  }
  if (quarto <= m.quartoLimpo) return;

  int64_t desde = m.quartoLimpo + 1;
  if (quarto - desde >= (int64_t)NUMERO_DE_CASAS_DO_ANEL) desde = quarto - (int64_t)NUMERO_DE_CASAS_DO_ANEL + 1;
  for (int64_t q = desde; q <= quarto; q++) {
    memset(&m.anel[q % NUMERO_DE_CASAS_DO_ANEL], 0, sizeof(CasaDoAnel));
  }
  m.quartoLimpo = quarto;
}

const CasaDoAnel* motorCasa(const MotorDeEnergia& m, int64_t quarto) {
  if (m.anel == nullptr || m.quartoLimpo < 0 || quarto <= 0) return nullptr;
  if (quarto > m.quartoLimpo) return nullptr;
  if (quarto <= m.quartoLimpo - (int64_t)NUMERO_DE_CASAS_DO_ANEL) return nullptr;
  return &m.anel[quarto % NUMERO_DE_CASAS_DO_ANEL];
}

// ---------------------------------------------------------------------------
//  Uma peça de energia
// ---------------------------------------------------------------------------
//  UMA PEÇA NUM QUARTO: entra no anel e segue para o dono, que a soma aos
//  baldes. É por aqui que passa toda a energia que se conta, medida ou
//  repartida, em regime ou na reconstrução.

static void motorSomarPeca(MotorDeEnergia& m, PecaDeEnergia p) {
  if (p.quarto <= 0) return;
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
    if (p.energia[c] < 0) p.energia[c] = 0;
  }
  if (p.segundos < 0) p.segundos = 0;

  motorLimparAte(m, p.quarto);
  CasaDoAnel* casa = const_cast<CasaDoAnel*>(motorCasa(m, p.quarto));
  if (casa != nullptr) {
    int64_t total = 0;
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
      casa->energia[c] = motorSomar32(casa->energia[c], p.energia[c]);
      if (p.horaIncerta) casa->energiaHoraIncerta[c] = motorSomar32(casa->energiaHoraIncerta[c], p.energia[c]);
      total += p.energia[c];
    }
    if (p.horaIncerta) casa->segundosHoraIncerta = motorSomarSegundos(casa->segundosHoraIncerta, p.segundos);
    if (p.periodoIncerto) casa->energiaPeriodoIncerto = motorSomar32(casa->energiaPeriodoIncerto, total);
    casa->segundosConhecidos = motorSomarSegundos(casa->segundosConhecidos, p.segundos);
  }

  //  >>> AQUI os avisos quarto a quarto à dinheiro (as tarifas indexadas):
  //  é este o ponto em que um quarto recebe energia, medida ou repartida para
  //  trás, e é daqui que o aviso parte, com o quarto e as três contas.
  if (m.ligacoes.peca != nullptr) m.ligacoes.peca(m.ligacoes.contexto, m.serie, p);
}

// ---------------------------------------------------------------------------
//  A parte medida do quarto
// ---------------------------------------------------------------------------

static void motorFecharMedido(MotorDeEnergia& m) {
  if (m.medidoQuarto < 0) return;
  if (m.medidoSegundos > 0) {
    PecaDeEnergia p = {};
    p.quarto        = m.medidoQuarto;
    p.segundos      = m.medidoSegundos;
    motorBalanco(m.medidoImportado, m.medidoExportado, p.energia);
    motorSomarPeca(m, p);
    m.contadores.quartosMedidos++;
  }
  m.medidoQuarto    = -1;
  m.medidoImportado = 0;
  m.medidoExportado = 0;
  m.medidoSegundos  = 0;
}

static void motorSomarMedido(MotorDeEnergia& m, int64_t quarto, int64_t importado,
                             int64_t exportado, int64_t segundos) {
  if (m.medidoQuarto >= 0 && m.medidoQuarto != quarto) motorFecharMedido(m);
  m.medidoQuarto     = quarto;
  m.medidoImportado += importado;
  m.medidoExportado += exportado;
  m.medidoSegundos  += segundos;
}

// ---------------------------------------------------------------------------
//  O perfil
// ---------------------------------------------------------------------------
//  Calcula-se quando a lacuna abre e serve-a inteira. Só conta a energia com
//  a hora certa, e uma hora só vale com pelo menos 30 min conhecidos em pelo
//  menos 2 dos 7 dias.

static void motorCalcularPerfil(MotorDeEnergia& m, int64_t inicioDaLacunaUtc) {
  m.perfilCalculado   = true;
  m.perfilDaLacunaUtc = inicioDaLacunaUtc;
  memset(m.perfilTaxa, 0, sizeof(m.perfilTaxa));
  memset(m.perfilValido, 0, sizeof(m.perfilValido));

  const int32_t diaDaLacuna = motorDataLegal(m.ligacoes, inicioDaLacunaUtc);
  if (diaDaLacuna == 0 || m.anel == nullptr) return;

  int64_t soma[MOTOR_HORAS_DO_DIA][NUMERO_DE_CONTAS_DA_ENERGIA] = {};
  int64_t segundos[MOTOR_HORAS_DO_DIA]                          = {};
  uint8_t dias[MOTOR_HORAS_DO_DIA]                              = {};

  int64_t fimDoDia = motorMeiaNoite(m.ligacoes, diaDaLacuna, inicioDaLacunaUtc);
  for (uint8_t d = 1; d <= MOTOR_DIAS_DO_PERFIL; d++) {
    const int64_t inicioDoDia =
        motorMeiaNoite(m.ligacoes, motorDataMenosDias(diaDaLacuna, d), inicioDaLacunaUtc);
    if (inicioDoDia == 0 || fimDoDia == 0) break;

    int64_t doDia[MOTOR_HORAS_DO_DIA] = {};
    for (int64_t q = inicioDoDia / MOTOR_QUARTO_S; q < fimDoDia / MOTOR_QUARTO_S; q++) {
      const CasaDoAnel* casa = motorCasa(m, q);
      if (casa == nullptr) continue;
      const int64_t certos = (int64_t)casa->segundosConhecidos - (int64_t)casa->segundosHoraIncerta;
      if (certos <= 0) continue;

      HoraLegalDoMotor h;
      if (!motorHoraLegal(m.ligacoes, q * MOTOR_QUARTO_S, h) || h.hora >= MOTOR_HORAS_DO_DIA) continue;
      for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
        soma[h.hora][c] += (int64_t)casa->energia[c] - (int64_t)casa->energiaHoraIncerta[c];
      }
      segundos[h.hora] += certos;
      doDia[h.hora]    += certos;
    }
    for (uint8_t h = 0; h < MOTOR_HORAS_DO_DIA; h++) {
      if (doDia[h] >= MOTOR_SEGUNDOS_MINIMOS_NA_HORA) dias[h]++;
    }
    fimDoDia = inicioDoDia;
  }

  for (uint8_t h = 0; h < MOTOR_HORAS_DO_DIA; h++) {
    if (dias[h] < MOTOR_DIAS_MINIMOS_NO_PERFIL || segundos[h] <= 0) continue;
    m.perfilValido[h] = true;
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
      const int64_t taxa = (soma[h][c] * 1000000LL) / segundos[h];   // µWh por segundo
      m.perfilTaxa[h][c] = (taxa < 0) ? 0 : taxa;
    }
  }
}

uint32_t motorPerfilEmWatts(const MotorDeEnergia& m, uint8_t hora, uint8_t conta) {
  if (hora >= MOTOR_HORAS_DO_DIA || conta >= NUMERO_DE_CONTAS_DA_ENERGIA || !m.perfilValido[hora]) return 0;
  //  µWh/s × 3600 s/h ÷ 1 000 000 = W.
  return (uint32_t)motorDividirArredondado(m.perfilTaxa[hora][conta] * 36LL, 10000LL);
}

// ---------------------------------------------------------------------------
//  A repartição
// ---------------------------------------------------------------------------

//  Quantos registos de 5 min faltam entre dois postes. Um poste fora da
//  grelha fica com o lugar da grelha que tem há menos de 5 min atrás de si.
static int64_t motorRegistosEmFalta(int64_t desde, int64_t ate) {
  if (ate - MOTOR_INTERVALO_S <= desde) return 0;
  return (ate - MOTOR_INTERVALO_S) / MOTOR_INTERVALO_S - desde / MOTOR_INTERVALO_S;
}

//  Um intervalo medido, ou com um registo interpolado, reparte-se pelos
//  quartos que toca em proporção do tempo.
static void motorRepartirMedido(MotorDeEnergia& m, int64_t desde, int64_t ate, int64_t importado,
                                int64_t exportado) {
  const int64_t duracao = ate - desde;
  if (duracao <= 0) return;

  int64_t inicio        = desde;
  int64_t dadoImportado = 0;
  int64_t dadoExportado = 0;
  while (inicio < ate) {
    const int64_t quarto      = inicio / MOTOR_QUARTO_S;
    const int64_t fimDoQuarto = (quarto + 1) * MOTOR_QUARTO_S;
    const int64_t fim         = (fimDoQuarto < ate) ? fimDoQuarto : ate;

    const int64_t ateImportado =
        (fim == ate) ? importado : motorDividirArredondado(importado * (fim - desde), duracao);
    const int64_t ateExportado =
        (fim == ate) ? exportado : motorDividirArredondado(exportado * (fim - desde), duracao);

    motorSomarMedido(m, quarto, ateImportado - dadoImportado, ateExportado - dadoExportado, fim - inicio);
    dadoImportado = ateImportado;
    dadoExportado = ateExportado;

    if (fim == fimDoQuarto) motorFecharMedido(m);
    inicio = fim;
  }
}

//  Uma lacuna: dois ou mais registos em falta entre os postes. Dentro de um
//  quarto, vai toda para ele com o balanço direto; a atravessar quartos,
//  reparte-se pelo perfil (ou pelo tempo), com o arredondamento acumulado
//  para a soma bater ao Wh.
static void motorRepartirLacuna(MotorDeEnergia& m, int64_t desde, int64_t ate, int64_t importado,
                                int64_t exportado) {
  m.contadores.lacunas++;

  const int64_t primeiro = desde / MOTOR_QUARTO_S;
  const int64_t ultimo   = (ate - 1) / MOTOR_QUARTO_S;

  if (primeiro == ultimo) {
    PecaDeEnergia p = {};
    p.quarto        = primeiro;
    p.segundos      = ate - desde;
    motorBalanco(importado, exportado, p.energia);
    motorSomarPeca(m, p);
    if (m.ligacoes.lacunaRepartida != nullptr) {
      m.ligacoes.lacunaRepartida(m.ligacoes.contexto, m.serie, desde, ate, false);
    }
    return;
  }

  const bool    horaIncerta = (desde / MOTOR_HORA_S) != ((ate - 1) / MOTOR_HORA_S);
  const int64_t tempoTotal  = ate - desde;

  // --- primeira passagem: os pesos do perfil e as marcas ---
  bool    porPerfil      = m.parametros.lacunasPeloPerfil && m.perfilCalculado;
  int64_t pesoTotal[NUMERO_DE_CONTAS_DA_ENERGIA] = {0, 0, 0};
  bool    periodoIncerto  = false;
  int32_t primeiraData    = 0;
  int8_t  primeiroPeriodo = -2;

  uint16_t passos = 0;
  for (int64_t q = primeiro; q <= ultimo; q++) {
    const int64_t a      = (q * MOTOR_QUARTO_S > desde) ? q * MOTOR_QUARTO_S : desde;
    const int64_t b      = ((q + 1) * MOTOR_QUARTO_S < ate) ? (q + 1) * MOTOR_QUARTO_S : ate;
    const int64_t tempo  = b - a;
    const int64_t inicio = q * MOTOR_QUARTO_S;

    HoraLegalDoMotor h;
    const bool    temHora = motorHoraLegal(m.ligacoes, inicio, h);
    const int32_t data    = temHora ? motorData(h.ano, h.mes, h.dia) : 0;
    const int8_t  periodo = motorPeriodoNoCiclo(m, inicio);

    if (q == primeiro) {
      primeiraData    = data;
      primeiroPeriodo = periodo;
    } else if (data != primeiraData || periodo != primeiroPeriodo) {
      periodoIncerto = true;
    }

    if (porPerfil) {
      if (!temHora || h.hora >= MOTOR_HORAS_DO_DIA || !m.perfilValido[h.hora]) {
        porPerfil = false;
      } else {
        for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) pesoTotal[c] += m.perfilTaxa[h.hora][c] * tempo;
      }
    }
    if (++passos >= MOTOR_QUARTOS_ENTRE_PAUSAS) {
      passos = 0;
      motorCeder(m);
    }
  }

  if (porPerfil) m.contadores.lacunasPeloPerfil++;
  else           m.contadores.lacunasAPotenciaConstante++;

  // --- as três contas da lacuna ---
  //  O cancelado é a parte do A+ e do A− que o perfil diz que se anulou: a
  //  menor das duas proporções. Sem perfil, ou sem exportação, não se sabe, e
  //  a lacuna vai inteira para o consumo e para o excedente.
  int64_t valores[NUMERO_DE_CONTAS_DA_ENERGIA] = {importado, 0, 0};
  if (m.parametros.comExportacao) {
    int64_t cancelado = 0;
    if (porPerfil) {
      const int64_t cp = pesoTotal[CONTA_CONSUMO];
      const int64_t ep = pesoTotal[CONTA_EXCEDENTE];
      const int64_t xp = pesoTotal[CONTA_CANCELADO];
      if (cp + xp > 0 && ep + xp > 0) {
        const int64_t peloImportado = motorMultiplicarDividir(importado, xp, cp + xp);
        const int64_t peloExportado = motorMultiplicarDividir(exportado, xp, ep + xp);
        cancelado = (peloImportado < peloExportado) ? peloImportado : peloExportado;
      }
    }
    const int64_t menor = (importado < exportado) ? importado : exportado;
    if (cancelado > menor) cancelado = menor;
    if (cancelado < 0) cancelado = 0;
    valores[CONTA_CONSUMO]   = importado - cancelado;
    valores[CONTA_EXCEDENTE] = exportado - cancelado;
    valores[CONTA_CANCELADO] = cancelado;
  }
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
    if (valores[c] < 0) valores[c] = 0;
  }

  //  Cada conta pelo seu peso; sem peso, pelo tempo.
  bool peloTempo[NUMERO_DE_CONTAS_DA_ENERGIA];
  for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) peloTempo[c] = !porPerfil || pesoTotal[c] <= 0;

  // --- segunda passagem: a parte de cada quarto ---
  int64_t acumulado[NUMERO_DE_CONTAS_DA_ENERGIA] = {0, 0, 0};
  int64_t dado[NUMERO_DE_CONTAS_DA_ENERGIA]      = {0, 0, 0};

  passos = 0;
  for (int64_t q = primeiro; q <= ultimo; q++) {
    const int64_t a     = (q * MOTOR_QUARTO_S > desde) ? q * MOTOR_QUARTO_S : desde;
    const int64_t b     = ((q + 1) * MOTOR_QUARTO_S < ate) ? (q + 1) * MOTOR_QUARTO_S : ate;
    const int64_t tempo = b - a;

    HoraLegalDoMotor h       = {};
    const bool       temHora = porPerfil && motorHoraLegal(m.ligacoes, q * MOTOR_QUARTO_S, h);

    PecaDeEnergia p  = {};
    p.quarto         = q;
    p.segundos       = tempo;
    p.horaIncerta    = horaIncerta;
    p.periodoIncerto = periodoIncerto;
    for (uint8_t c = 0; c < NUMERO_DE_CONTAS_DA_ENERGIA; c++) {
      int64_t peso  = tempo;
      int64_t total = tempoTotal;
      if (!peloTempo[c]) {
        peso  = (temHora && h.hora < MOTOR_HORAS_DO_DIA) ? m.perfilTaxa[h.hora][c] * tempo : 0;
        total = pesoTotal[c];
      }
      acumulado[c] += peso;
      const int64_t ateAqui = (q == ultimo) ? valores[c] : motorMultiplicarDividir(valores[c], acumulado[c], total);
      p.energia[c] = ateAqui - dado[c];
      dado[c]      = ateAqui;
    }
    motorSomarPeca(m, p);

    if (++passos >= MOTOR_QUARTOS_ENTRE_PAUSAS) {
      passos = 0;
      motorCeder(m);
    }
  }

  if (m.ligacoes.lacunaRepartida != nullptr) {
    m.ligacoes.lacunaRepartida(m.ligacoes.contexto, m.serie, desde, ate, porPerfil);
  }
}

// ---------------------------------------------------------------------------
//  Os postes
// ---------------------------------------------------------------------------

//  Um salto que um totalizador não dá: descer, ou subir mais do que a
//  potência contratada vezes o fator consegue no tempo entre os dois postes.
static bool motorSaltou(MotorDeEnergia& m, int64_t anterior, int64_t atual, int64_t segundos,
                        uint8_t fatorEmDecimas, bool exportada) {
  const int64_t salto       = atual - anterior;
  bool          descontinuo = (salto < 0);
  if (!descontinuo && m.parametros.potenciaContratadaEmVa > 0 && segundos > 0) {
    //  Em Wh: fator × potência × segundos / 3600, com o fator em décimas.
    //  Multiplica-se do outro lado para não perder o que a divisão deita fora.
    descontinuo = salto * MOTOR_HORA_S * 10LL >
                  (int64_t)fatorEmDecimas * m.parametros.potenciaContratadaEmVa * segundos;
  }
  if (descontinuo) {
    m.contadores.descontinuidades++;
    if (m.ligacoes.descontinuidade != nullptr) {
      m.ligacoes.descontinuidade(m.ligacoes.contexto, m.serie, exportada, salto);
    }
  }
  return descontinuo;
}

void motorRegistoEmFalta(MotorDeEnergia& m, int64_t utc) {
  //  Antes do primeiro poste não há lacuna: conta-se à parte.
  if (!m.ultimoPoste.existe) {
    m.contadores.registosSemPoste++;
    return;
  }
  m.contadores.registosEmFalta++;
  if (m.lacunaAberta || utc <= m.ultimoPoste.utc) return;

  //  A lacuna abre aqui, e o perfil é o do dia em que ela começa.
  m.lacunaAberta   = true;
  m.lacunaDesdeUtc = m.ultimoPoste.utc;
  if (m.parametros.lacunasPeloPerfil) motorCalcularPerfil(m, m.ultimoPoste.utc);
}

void motorReceberPoste(MotorDeEnergia& m, int64_t utc, int64_t importada, int64_t exportada,
                       uint32_t epocaDaImportada, uint32_t epocaDaExportada, int64_t instanteEmMs) {
  PosteDoMotor& anterior = m.ultimoPoste;
  if (!m.parametros.comExportacao) {
    exportada        = 0;
    epocaDaExportada = 0;
  }

  PosteDoMotor novo     = {};
  novo.existe           = true;
  novo.utc              = utc;
  novo.importada        = importada;
  novo.exportada        = exportada;
  novo.epocaDaImportada = epocaDaImportada;
  novo.epocaDaExportada = epocaDaExportada;
  novo.instanteEmMs     = instanteEmMs;

  //  Antes do primeiro poste não há dados: a energia de antes é desconhecida.
  if (!anterior.existe) {
    anterior       = novo;
    m.lacunaAberta = false;
    return;
  }
  if (utc <= anterior.utc) return;

  const int64_t segundos = utc - anterior.utc;

  //  Com exportação, um corte de um dos dois é corte dos dois.
  bool corte = (epocaDaImportada != anterior.epocaDaImportada) ||
               (epocaDaExportada != anterior.epocaDaExportada);
  if (!corte) {
    const bool saltouA = motorSaltou(m, anterior.importada, importada, segundos,
                                     m.parametros.fatorDeImportacaoEmDecimas, false);
    const bool saltouB = m.parametros.comExportacao &&
                         motorSaltou(m, anterior.exportada, exportada, segundos,
                                     m.parametros.fatorDeExportacaoEmDecimas, true);
    corte = saltouA || saltouB;
  }

  if (corte) {
    motorFecharMedido(m);
    m.contadores.cortes++;
  } else {
    const int64_t importado = importada - anterior.importada;
    const int64_t exportado = exportada - anterior.exportada;
    const int64_t emFalta   = motorRegistosEmFalta(anterior.utc, utc);

    if (emFalta <= MOTOR_REGISTOS_A_INTERPOLAR) {
      if (emFalta > 0) m.contadores.interpolacoes++;
      motorRepartirMedido(m, anterior.utc, utc, importado, exportado);
    } else {
      if (!m.perfilCalculado && m.parametros.lacunasPeloPerfil) motorCalcularPerfil(m, anterior.utc);
      motorRepartirLacuna(m, anterior.utc, utc, importado, exportado);
    }

    //  A parte medida de um quarto que este intervalo já passou está fechada.
    if (m.medidoQuarto >= 0 && (m.medidoQuarto + 1) * MOTOR_QUARTO_S <= utc) motorFecharMedido(m);
  }

  anterior          = novo;
  m.lacunaAberta    = false;
  m.perfilCalculado = false;
}

// ---------------------------------------------------------------------------
//  O regime
// ---------------------------------------------------------------------------

//  O valor de um totalizador num limite, pela regra única: interpolado entre
//  a leitura antes e a depois, cada uma a menos da tolerância; só com uma,
//  essa; com épocas diferentes pelo meio, a mais próxima.
static bool motorValorNoLimite(const LimiteDoMotor& l, uint8_t t, int64_t& valor, uint32_t& epoca) {
  const LeituraDoMotor& a = l.antes[t];
  const LeituraDoMotor& d = l.depois[t];

  const bool antesServe  = a.existe && a.utc <= l.utc && (l.utc - a.utc) <= MOTOR_TOLERANCIA_DO_LIMITE_S;
  const bool depoisServe = d.existe && d.utc > l.utc && (d.utc - l.utc) <= MOTOR_TOLERANCIA_DO_LIMITE_S;

  if (antesServe && depoisServe) {
    if (a.epoca == d.epoca && d.utc > a.utc) {
      valor = a.valor + motorDividirArredondado((d.valor - a.valor) * (l.utc - a.utc), d.utc - a.utc);
      epoca = a.epoca;
      return true;
    }
    const bool antesMaisPerto = (l.utc - a.utc) <= (d.utc - l.utc);
    valor = antesMaisPerto ? a.valor : d.valor;
    epoca = antesMaisPerto ? a.epoca : d.epoca;
    return true;
  }
  if (antesServe) {
    valor = a.valor;
    epoca = a.epoca;
    return true;
  }
  if (depoisServe) {
    valor = d.valor;
    epoca = d.epoca;
    return true;
  }
  return false;
}

//  Prepara um lugar novo para o limite, com a última leitura de cada
//  totalizador posta onde lhe cabe.
static void motorPrepararLimite(MotorDeEnergia& m, uint8_t lugar, int64_t utc) {
  LimiteDoMotor& l = m.limites[lugar];
  l                = LimiteDoMotor();
  l.utc            = utc;
  for (uint8_t t = 0; t < 2; t++) {
    const LeituraDoMotor& u = m.ultimaLeitura[t];
    if (!u.existe) continue;
    if (u.utc <= utc) l.antes[t] = u;
    else              l.depois[t] = u;
  }
}

void motorIniciarLimites(MotorDeEnergia& m, int64_t depoisDe) {
  if (depoisDe <= 0) return;
  const int64_t primeiro = depoisDe - depoisDe % MOTOR_INTERVALO_S + MOTOR_INTERVALO_S;
  motorPrepararLimite(m, 0, primeiro);
  motorPrepararLimite(m, 1, primeiro + MOTOR_INTERVALO_S);
}

void motorUsarLeituraViva(MotorDeEnergia& m, uint8_t totalizador, int64_t utc, int64_t valor,
                          int64_t instanteEmMs) {
  if (totalizador > MOTOR_EXPORTADA) return;
  LeituraDoMotor l = {};
  l.existe         = true;
  l.utc            = utc;
  l.valor          = valor;
  l.instanteEmMs   = instanteEmMs;
  l.epoca          = m.epoca[totalizador];
  m.ultimaLeitura[totalizador] = l;
}

//  Um limite decidido: o registo do ficheiro, com o que houver; e é poste se
//  tiver os totalizadores todos, ou registo em falta.
static void motorLimiteDecidido(MotorDeEnergia& m, int64_t utc, bool temImportada, int64_t importada,
                                uint32_t epocaDaImportada, bool temExportada, int64_t exportada,
                                uint32_t epocaDaExportada) {
  m.contadores.registosDecididos++;
  if (m.ligacoes.registoDecidido != nullptr) {
    m.ligacoes.registoDecidido(m.ligacoes.contexto, m.serie, utc, temImportada, importada,
                               temExportada, exportada);
  }

  if (temImportada && (!m.parametros.comExportacao || temExportada)) {
    motorReceberPoste(m, utc, importada, exportada, epocaDaImportada, epocaDaExportada,
                      m.ultimaLeitura[MOTOR_IMPORTADA].instanteEmMs);
  } else {
    motorRegistoEmFalta(m, utc);
    m.ultimaFaltaUtc = utc;
  }
}

void motorDecidirLimites(MotorDeEnergia& m, int64_t agoraUtc) {
  while (m.limites[0].utc != 0) {
    const LimiteDoMotor& l = m.limites[0];

    bool todasPassaram = l.depois[MOTOR_IMPORTADA].existe;
    if (m.parametros.comExportacao && !l.depois[MOTOR_EXPORTADA].existe) todasPassaram = false;
    if (!todasPassaram && agoraUtc <= l.utc + MOTOR_TOLERANCIA_DO_LIMITE_S) break;

    int64_t    importada = 0, exportada = 0;
    uint32_t   epocaDaImportada = 0, epocaDaExportada = 0;
    const bool temImportada = motorValorNoLimite(l, MOTOR_IMPORTADA, importada, epocaDaImportada);
    const bool temExportada = m.parametros.comExportacao &&
                              motorValorNoLimite(l, MOTOR_EXPORTADA, exportada, epocaDaExportada);

    const int64_t utc = l.utc;
    m.limites[0]      = m.limites[1];
    motorPrepararLimite(m, 1, m.limites[0].utc + MOTOR_INTERVALO_S);

    motorLimiteDecidido(m, utc, temImportada, importada, epocaDaImportada, temExportada, exportada,
                        epocaDaExportada);
  }
}

void motorAmostrar(MotorDeEnergia& m, uint8_t t, int64_t utc, int64_t valor, int64_t instanteEmMs) {
  if (t > MOTOR_EXPORTADA) return;

  //  Uma descida, vista leitura a leitura, abre uma época nova: os postes de
  //  um lado e do outro dela são um corte.
  const LeituraDoMotor& anterior = m.ultimaLeitura[t];
  if (anterior.existe && valor < anterior.valor) {
    m.epoca[t]++;
    m.contadores.descontinuidades++;
    if (m.ligacoes.descontinuidade != nullptr) {
      m.ligacoes.descontinuidade(m.ligacoes.contexto, m.serie, t == MOTOR_EXPORTADA, valor - anterior.valor);
    }
  }

  LeituraDoMotor leitura = {};
  leitura.existe         = true;
  leitura.utc            = utc;
  leitura.valor          = valor;
  leitura.instanteEmMs   = instanteEmMs;
  leitura.epoca          = m.epoca[t];

  for (uint8_t i = 0; i < 2; i++) {
    LimiteDoMotor& l = m.limites[i];
    if (l.utc == 0) continue;
    if (utc <= l.utc)            l.antes[t]  = leitura;   // a mais recente até ao limite
    else if (!l.depois[t].existe) l.depois[t] = leitura;   // a primeira depois dele
  }
  m.ultimaLeitura[t] = leitura;
}

void motorFecharLacunaPelaLeitura(MotorDeEnergia& m) {
  if (!m.lacunaAberta) return;

  const LeituraDoMotor& mais  = m.ultimaLeitura[MOTOR_IMPORTADA];
  const LeituraDoMotor& menos = m.ultimaLeitura[MOTOR_EXPORTADA];
  if (!mais.existe || mais.utc <= m.ultimaFaltaUtc) return;
  if (m.parametros.comExportacao && (!menos.existe || menos.utc <= m.ultimaFaltaUtc)) return;

  const int64_t instante = (m.parametros.comExportacao && menos.instanteEmMs > mais.instanteEmMs)
                               ? menos.instanteEmMs
                               : mais.instanteEmMs;
  motorReceberPoste(m, mais.utc, mais.valor, m.parametros.comExportacao ? menos.valor : 0, mais.epoca,
                    m.parametros.comExportacao ? menos.epoca : 0, instante);
}

//  A parte medida do quarto mais a última leitura menos o último poste, da
//  mesma época. Com a lacuna aberta, só a parte medida: as leituras de depois
//  do poste ainda pertencem à lacuna.
bool motorProvisorio(const MotorDeEnergia& m, ProvisorioDoQuarto& destino) {
  destino                = ProvisorioDoQuarto();
  const PosteDoMotor&  u = m.ultimoPoste;
  if (!u.existe) return false;

  int64_t       importado = m.medidoImportado;
  int64_t       exportado = m.medidoExportado;
  int64_t       segundos  = m.medidoSegundos;
  int64_t       instante  = u.instanteEmMs;
  const int64_t quarto    = (m.medidoQuarto >= 0) ? m.medidoQuarto : u.utc / MOTOR_QUARTO_S;

  const LeituraDoMotor& mais  = m.ultimaLeitura[MOTOR_IMPORTADA];
  const LeituraDoMotor& menos = m.ultimaLeitura[MOTOR_EXPORTADA];
  const bool vivaServe = !m.lacunaAberta && mais.existe && mais.utc > u.utc &&
                         mais.epoca == u.epocaDaImportada &&
                         (!m.parametros.comExportacao || (menos.existe && menos.epoca == u.epocaDaExportada));

  if (vivaServe) {
    importado += mais.valor - u.importada;
    if (m.parametros.comExportacao) exportado += menos.valor - u.exportada;
    segundos += mais.utc - u.utc;
    instante  = mais.instanteEmMs;
    if (m.parametros.comExportacao && menos.instanteEmMs > instante) instante = menos.instanteEmMs;
  }
  if (segundos <= 0 || importado < 0 || exportado < 0) return false;

  destino.existe       = true;
  destino.quarto       = quarto;
  destino.importado    = importado;
  destino.exportado    = exportado;
  destino.segundos     = segundos;
  destino.instanteEmMs = instante;
  return true;
}

// ---------------------------------------------------------------------------
//  Iniciar
// ---------------------------------------------------------------------------

void motorIniciar(MotorDeEnergia& m, uint8_t serie, CasaDoAnel* anel,
                  const ParametrosDoMotor& parametros, const LigacoesDoMotor& ligacoes) {
  memset(&m, 0, sizeof(m));
  m.serie        = serie;
  m.parametros   = parametros;
  m.ligacoes     = ligacoes;
  m.anel         = anel;
  m.quartoLimpo  = -1;
  m.medidoQuarto = -1;
  if (anel != nullptr) memset(anel, 0, sizeof(CasaDoAnel) * NUMERO_DE_CASAS_DO_ANEL);
}
