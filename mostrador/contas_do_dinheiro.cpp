// ============================================================================
//  contas_do_dinheiro.cpp — As contas de um tarifário, puras
//
//  A função da fatura do protótipo (contasDoConsumo, no index.html), linha a
//  linha, sem guardar as linhas: só as bases de cada taxa de IVA. O ensaio
//  das duas faturas (ensaios\contas_do_dinheiro) confere-a.
// ============================================================================

#include "contas_do_dinheiro.h"

// ---------------------------------------------------------------------------
//  Utilitários
// ---------------------------------------------------------------------------

//  a / b, arredondado ao inteiro mais próximo, metade para longe do zero.
static int64_t dividirArredondado(int64_t a, int64_t b) {
  if (b < 0) {
    a = -a;
    b = -b;
  }
  return (a >= 0) ? (a + b / 2) / b : -((-a + b / 2) / b);
}

static const int64_t CEM_POR_CENTO = 10000;   // em centésimos de %

uint8_t contasPeriodosDaOpcao(OpcaoDoTarifario opcao) {
  switch (opcao) {
    case TARIFARIO_BI_HORARIO:  return 2;
    case TARIFARIO_TRI_HORARIO: return 3;
    default:                    return 1;
  }
}

int64_t contasSemIva(const CustoDoTarifario& custo) {
  if (!custo.ivaIncluido) return custo.valor;
  return dividirArredondado(custo.valor * CEM_POR_CENTO, CEM_POR_CENTO + custo.ivaPct);
}

int64_t contasEmCentimos(int64_t valor) { return dividirArredondado(valor, 1000000000LL); }

int64_t contasLimiteDoIvaReduzidoWh(const ConsumoFixo& consumo, uint16_t dias) {
  return ((int64_t)consumo.ivaReduzidoKwh30Dias * dias / 30) * 1000;
}

// ---------------------------------------------------------------------------
//  A fatura
// ---------------------------------------------------------------------------

void contasComecar(AcumuladorDaFatura& fatura) {
  fatura.quantas     = 0;
  fatura.transbordou = false;
  for (uint8_t i = 0; i < CONTAS_TAXAS_MAXIMAS; i++) {
    fatura.taxas[i] = 0;
    fatura.bases[i] = 0;
  }
}

//  Uma linha: soma a base à da sua taxa. Uma linha a zero não entra.
static void somarLinha(AcumuladorDaFatura& fatura, int64_t base, uint16_t taxa) {
  if (base == 0) return;
  for (uint8_t i = 0; i < fatura.quantas; i++) {
    if (fatura.taxas[i] == taxa) {
      fatura.bases[i] += base;
      return;
    }
  }
  if (fatura.quantas >= CONTAS_TAXAS_MAXIMAS) {
    fatura.transbordou = true;
    return;
  }
  fatura.taxas[fatura.quantas] = taxa;
  fatura.bases[fatura.quantas] = base;
  fatura.quantas++;
}

//  Um custo por dia: o preço × 1000 × os dias (1e-8 €/dia × 1000 = 1e-11 €).
static void somarPorDia(AcumuladorDaFatura& fatura, const CustoDoTarifario& custo, uint16_t dias) {
  somarLinha(fatura, contasSemIva(custo) * 1000 * dias, custo.ivaPct);
}

//  A DGEG e a contribuição audiovisual: ao dia, pelos dias; ao mês, um mês
//  inteiro por fatura.
static void somarPeriodico(AcumuladorDaFatura& fatura, const CustoDoTarifario& custo, const EnergiaDaConta& e) {
  if (custo.cobranca == COBRANCA_AO_DIA) somarPorDia(fatura, custo, e.dias);
  else if (e.meses > 0) somarLinha(fatura, contasSemIva(custo) * 1000 * e.meses, custo.ivaPct);
}

//  Um custo por kWh. Com o IVA reduzido, a parte dos kWh que lhe cabe vai à
//  taxa reduzida, em proporção do consumo do período no consumo total.
static void somarPorKwh(AcumuladorDaFatura& fatura, const CustoDoTarifario& custo, int64_t wh, int64_t consumoWh,
                        int64_t reduzidoWh) {
  const int64_t preco = contasSemIva(custo);
  const int64_t r     = (consumoWh > 0) ? dividirArredondado(wh * reduzidoWh, consumoWh) : 0;
  if (r > 0 && custo.temReduzido && custo.ivaReduzidoPct != custo.ivaPct) {
    somarLinha(fatura, r * preco, custo.ivaReduzidoPct);
    if (wh - r > 0) somarLinha(fatura, (wh - r) * preco, custo.ivaPct);
  } else {
    somarLinha(fatura, wh * preco, custo.ivaPct);
  }
}

//  A energia de cada período da opção: o simples tem a energia toda; o bi, o
//  vazio e o resto; o tri, os três.
static uint8_t energiaDosPeriodos(OpcaoDoTarifario opcao, const EnergiaDaConta& e,
                                  int64_t (&wh)[CONTAS_PERIODOS_MAXIMOS]) {
  switch (opcao) {
    case TARIFARIO_BI_HORARIO:
      wh[0] = e.vazioWh;
      wh[1] = e.pontaWh + e.cheiaWh;
      return 2;
    case TARIFARIO_TRI_HORARIO:
      wh[0] = e.vazioWh;
      wh[1] = e.pontaWh;
      wh[2] = e.cheiaWh;
      return 3;
    default:
      wh[0] = e.simplesWh;
      return 1;
  }
}

void contasSomarConsumo(AcumuladorDaFatura& fatura, const ConsumoFixo& c, const EnergiaDaConta& e) {
  //  A potência, por dia.
  if (c.separarTarDaPotencia) {
    somarPorDia(fatura, c.potenciaTar, e.dias);
    somarPorDia(fatura, c.potenciaFornecedor, e.dias);
  } else {
    somarPorDia(fatura, c.potenciaTotal, e.dias);
  }

  int64_t       wh[CONTAS_PERIODOS_MAXIMOS] = {0, 0, 0};
  const uint8_t periodos                    = energiaDosPeriodos(c.opcao, e, wh);
  int64_t       consumo                     = 0;
  for (uint8_t p = 0; p < periodos; p++) consumo += wh[p];
  const int64_t limite   = contasLimiteDoIvaReduzidoWh(c, e.dias);
  const int64_t reduzido = (consumo > 0) ? ((consumo < limite) ? consumo : limite) : 0;

  //  A energia, por período: a TAR e o comercializador, ou o total.
  for (uint8_t p = 0; p < periodos; p++) {
    if (c.separarTarDaEnergia) {
      somarPorKwh(fatura, c.energia[p].tar, wh[p], consumo, reduzido);
      somarPorKwh(fatura, c.energia[p].fornecedor, wh[p], consumo, reduzido);
    } else {
      somarPorKwh(fatura, c.energia[p].total, wh[p], consumo, reduzido);
    }
  }

  //  As taxas.
  somarPeriodico(fatura, c.dgeg, e);
  somarPorKwh(fatura, c.iec, consumo, consumo, reduzido);
  somarPorKwh(fatura, c.tarifaSocialKwh, consumo, consumo, reduzido);
  somarPorDia(fatura, c.tarifaSocialDia, e.dias);
  somarPeriodico(fatura, c.cav, e);
}

TotalDaFatura contasFechar(const AcumuladorDaFatura& fatura) {
  TotalDaFatura t = {0, 0, 0};
  for (uint8_t i = 0; i < fatura.quantas; i++) {
    t.base += fatura.bases[i];
    t.iva += dividirArredondado(fatura.bases[i] * fatura.taxas[i], CEM_POR_CENTO);
  }
  t.total = t.base + t.iva;
  return t;
}

// ---------------------------------------------------------------------------
//  O excedente
// ---------------------------------------------------------------------------

ContaDoExcedente contasDoExcedente(const CustoDoTarifario& preco, int64_t wh) {
  ContaDoExcedente x;
  x.base    = wh * contasSemIva(preco);
  x.iva     = dividirArredondado(x.base * preco.ivaPct, CEM_POR_CENTO);
  x.valor   = x.base - x.iva;
  return x;
}

// ---------------------------------------------------------------------------
//  Por hora
// ---------------------------------------------------------------------------
//  W × (1e-8 €/kWh) = 1e-11 €/h; em milésimos de €/h divide-se por 1e8, e com
//  o IVA também pelos 100 % dele.

static int64_t comIvaPorHora(const CustoDoTarifario& custo, bool reduzido, int64_t watts) {
  const uint16_t taxa = (reduzido && custo.temReduzido) ? custo.ivaReduzidoPct : custo.ivaPct;
  return watts * contasSemIva(custo) * (CEM_POR_CENTO + taxa);
}

int64_t contasConsumoPorHora(const ConsumoFixo& c, uint8_t periodo, bool ivaReduzido, int64_t watts) {
  if (periodo >= contasPeriodosDaOpcao(c.opcao)) return 0;
  const PrecoDaEnergia& e = c.energia[periodo];
  int64_t soma = c.separarTarDaEnergia ? comIvaPorHora(e.tar, ivaReduzido, watts) +
                                             comIvaPorHora(e.fornecedor, ivaReduzido, watts)
                                       : comIvaPorHora(e.total, ivaReduzido, watts);
  return dividirArredondado(soma, 100000000LL * CEM_POR_CENTO);
}

int64_t contasExcedentePorHora(const CustoDoTarifario& preco, int64_t watts) {
  const int64_t base = watts * contasSemIva(preco);   // 1e-11 €/h
  const int64_t iva  = dividirArredondado(base * preco.ivaPct, CEM_POR_CENTO);
  return dividirArredondado(base - iva, 100000000LL);
}
