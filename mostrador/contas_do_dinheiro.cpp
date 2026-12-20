// ============================================================================
//  contas_do_dinheiro.cpp — As contas de um tarifário, puras
//
//  A função da fatura do protótipo (contasDoConsumo, no index.html), linha a
//  linha, sem guardar as linhas: só as bases de cada taxa de IVA. O ensaio
//  das duas faturas (ensaios\contas_do_dinheiro) confere-a.
// ============================================================================

#include "contas_do_dinheiro.h"
#include "tabela_da_lei.h"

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

//  A parte inteira e o resto são exatos abaixo de 2^52, e o resto decide.
int64_t contasArredondar(double v) {
  int64_t      i = (int64_t)v;
  const double r = v - (double)i;
  if (r >= 0.5) i++;
  else if (r <= -0.5) i--;
  return i;
}

int64_t contasParaOitoCasas(double euros) { return contasArredondar(euros * 100000000.0); }

uint16_t contasParaCentesimos(double percentagem) { return (uint16_t)contasArredondar(percentagem * 100.0); }

int64_t contasLimiteDoIvaReduzidoWh(const ConsumoFixo& consumo, uint16_t dias) {
  return ((int64_t)consumo.ivaReduzidoKwh30Dias * dias / 30) * 1000;
}

// ---------------------------------------------------------------------------
//  A fatura
// ---------------------------------------------------------------------------

void contasComecar(AcumuladorDaFatura& fatura) {
  fatura.quantas     = 0;
  fatura.transbordou = false;
  fatura.registo     = nullptr;
  for (uint8_t i = 0; i < CONTAS_TAXAS_MAXIMAS; i++) {
    fatura.taxas[i] = 0;
    fatura.bases[i] = 0;
  }
}

//  O que uma linha é, para o registo: o tipo, o período e a unidade.
struct QualLinha {
  TipoDaLinha    tipo;
  uint8_t        periodo;
  UnidadeDaLinha unidade;
};

static QualLinha qual(TipoDaLinha tipo, UnidadeDaLinha unidade, uint8_t periodo = 0) {
  QualLinha q = {tipo, periodo, unidade};
  return q;
}

//  Uma linha: soma a base à da sua taxa, e regista-a, se houver registo. Uma
//  linha a zero não entra.
static void somarLinha(AcumuladorDaFatura& fatura, int64_t base, uint16_t taxa, const QualLinha& q,
                       int64_t quantidade, int64_t preco, bool reduzido) {
  if (base == 0) return;
  RegistoDasLinhas* r = fatura.registo;
  if (r != nullptr) {
    if (r->quantas < r->maximo) {
      LinhaDaFatura& l = r->linhas[r->quantas++];
      l.tipo           = q.tipo;
      l.periodo        = q.periodo;
      l.unidade        = q.unidade;
      l.reduzido       = reduzido;
      l.taxa           = taxa;
      l.quantidade     = quantidade;
      l.preco          = preco;
      l.base           = base;
    } else {
      r->transbordou = true;
    }
  }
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
static void somarPorDia(AcumuladorDaFatura& fatura, const CustoDoTarifario& custo, uint16_t dias, TipoDaLinha tipo) {
  const int64_t preco = contasSemIva(custo);
  somarLinha(fatura, preco * 1000 * dias, custo.ivaPct, qual(tipo, UNIDADE_DIAS), dias, preco, false);
}

//  A DGEG e a contribuição audiovisual: ao dia, pelos dias; ao mês, um mês
//  inteiro por fatura.
static void somarPeriodico(AcumuladorDaFatura& fatura, const CustoDoTarifario& custo, const EnergiaDaConta& e,
                           TipoDaLinha tipo) {
  if (custo.cobranca == COBRANCA_AO_DIA) {
    somarPorDia(fatura, custo, e.dias, tipo);
  } else if (e.meses > 0) {
    const int64_t preco = contasSemIva(custo);
    somarLinha(fatura, preco * 1000 * e.meses, custo.ivaPct, qual(tipo, UNIDADE_MESES), e.meses, preco, false);
  }
}

//  Um custo por kWh. Com o IVA reduzido, a parte dos kWh que lhe cabe vai à
//  taxa reduzida, em proporção do consumo do período no consumo total.
static void somarPorKwh(AcumuladorDaFatura& fatura, const CustoDoTarifario& custo, int64_t wh, int64_t consumoWh,
                        int64_t reduzidoWh, const QualLinha& q) {
  const int64_t preco = contasSemIva(custo);
  const int64_t r     = (consumoWh > 0) ? dividirArredondado(wh * reduzidoWh, consumoWh) : 0;
  if (r > 0 && custo.temReduzido && custo.ivaReduzidoPct != custo.ivaPct) {
    somarLinha(fatura, r * preco, custo.ivaReduzidoPct, q, r, preco, true);
    if (wh - r > 0) somarLinha(fatura, (wh - r) * preco, custo.ivaPct, q, wh - r, preco, false);
  } else {
    somarLinha(fatura, wh * preco, custo.ivaPct, q, wh, preco, false);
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
    somarPorDia(fatura, c.potenciaTar, e.dias, LINHA_POTENCIA_TAR);
    somarPorDia(fatura, c.potenciaFornecedor, e.dias, LINHA_POTENCIA_FORNECEDOR);
  } else {
    somarPorDia(fatura, c.potenciaTotal, e.dias, LINHA_POTENCIA_TOTAL);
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
      somarPorKwh(fatura, c.energia[p].tar, wh[p], consumo, reduzido, qual(LINHA_ENERGIA_TAR, UNIDADE_WH, p));
      somarPorKwh(fatura, c.energia[p].fornecedor, wh[p], consumo, reduzido,
                  qual(LINHA_ENERGIA_FORNECEDOR, UNIDADE_WH, p));
    } else {
      somarPorKwh(fatura, c.energia[p].total, wh[p], consumo, reduzido, qual(LINHA_ENERGIA_TOTAL, UNIDADE_WH, p));
    }
  }

  //  As taxas.
  somarPeriodico(fatura, c.dgeg, e, LINHA_DGEG);
  somarPorKwh(fatura, c.iec, consumo, consumo, reduzido, qual(LINHA_IEC, UNIDADE_WH));
  somarPorKwh(fatura, c.tarifaSocialKwh, consumo, consumo, reduzido, qual(LINHA_TARIFA_SOCIAL_KWH, UNIDADE_WH));
  somarPorDia(fatura, c.tarifaSocialDia, e.dias, LINHA_TARIFA_SOCIAL_DIA);
  somarPeriodico(fatura, c.cav, e, LINHA_CAV);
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
//  A tabela da lei
// ---------------------------------------------------------------------------

//  Os dias desde 1970-01-01 para a data civil (o algoritmo de H. Hinnant).
int32_t contasDataDeUtc(int64_t utc) {
  int64_t       z   = ((utc >= 0) ? utc : utc - 86399) / 86400 + 719468;
  const int64_t era = ((z >= 0) ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp  = (5 * doy + 2) / 153;
  const int64_t d   = doy - (153 * mp + 2) / 5 + 1;
  const int64_t m   = (mp < 10) ? mp + 3 : mp - 9;
  const int64_t y   = yoe + era * 400 + ((m <= 2) ? 1 : 0);
  return (int32_t)(y * 10000 + m * 100 + d);
}

const TabelaDaLei* contasTabelaDaLei(int32_t data) {
  const TabelaDaLei* vale       = nullptr;
  const TabelaDaLei* maisRecente = nullptr;
  for (uint8_t i = 0; i < NUMERO_DE_TABELAS_DA_LEI; i++) {
    const TabelaDaLei& t = TABELAS_DA_LEI[i];
    if (maisRecente == nullptr || t.inicio > maisRecente->inicio) maisRecente = &t;
    if (t.inicio <= data && (vale == nullptr || t.inicio > vale->inicio)) vale = &t;
  }
  return (vale != nullptr) ? vale : maisRecente;
}

const TarDaPotencia* contasTarDaPotencia(const TabelaDaLei* tabela, uint32_t kvaMilesimos) {
  if (tabela == nullptr) return nullptr;
  for (uint8_t i = 0; i < tabela->potencias; i++) {
    if (tabela->potencia[i].kvaMilesimos == kvaMilesimos) return &tabela->potencia[i];
  }
  return nullptr;
}

bool contasPotenciaDaLei(uint32_t kvaMilesimos) {
  return contasTarDaPotencia(contasTabelaDaLei(99991231), kvaMilesimos) != nullptr;
}

int64_t contasTarDaEnergia(const TabelaDaLei* tabela, uint32_t kvaMilesimos, OpcaoDoTarifario opcao, uint8_t periodo,
                           bool social) {
  if (tabela == nullptr || periodo >= CONTAS_PERIODOS_MAXIMOS || (uint8_t)opcao > 2) return CONTAS_SEM_VALOR;
  for (uint8_t i = 0; i < tabela->faixas; i++) {
    const TarDaEnergia& f = tabela->energia[i];
    if (kvaMilesimos > f.ateKvaMilesimos) continue;
    if (social && kvaMilesimos > f.socialAteKvaMilesimos) return CONTAS_SEM_VALOR;
    return social ? f.social[opcao][periodo] : f.normal[opcao][periodo];
  }
  return CONTAS_SEM_VALOR;
}

// ---------------------------------------------------------------------------
//  Montar o tarifário
// ---------------------------------------------------------------------------

uint16_t contasIvaDaTarDaPotencia(uint32_t kvaMilesimos, uint16_t reduzido, uint16_t normal) {
  return (kvaMilesimos <= CONTAS_TAR_SEPARADA_ATE_KVA) ? reduzido : normal;
}

CustoDoTarifario contasCustoDaOferta(int64_t valor, bool ivaIncluido, uint16_t ivaPct, int32_t ivaReduzidoPct) {
  CustoDoTarifario k = {};
  k.valor            = valor;
  k.ivaIncluido      = ivaIncluido;
  k.ivaPct           = ivaPct;
  if (ivaReduzidoPct >= 0) {
    k.temReduzido    = true;
    k.ivaReduzidoPct = (uint16_t)ivaReduzidoPct;
  }
  return k;
}


//  Um custo com outro valor, já sem IVA, e a mesma taxa.
static CustoDoTarifario semIvaComValor(const CustoDoTarifario& modelo, int64_t valor) {
  CustoDoTarifario k = modelo;
  k.valor            = valor;
  k.ivaIncluido      = false;
  return k;
}

//  Troca a TAR de um custo: a TAR à parte passa à nova; no total, sai a velha
//  e entra a nova.
static void trocarTar(bool separada, CustoDoTarifario& tar, CustoDoTarifario& total, int64_t velha, int64_t nova) {
  if (separada) tar = semIvaComValor(tar, nova);
  else total = semIvaComValor(total, contasSemIva(total) - velha + nova);
}

//  Um valor da lei: o do cliente, ou o da tabela mais nova, convertido ao dia
//  se ele o paga ao dia (× 12 / 365,25). O que ele não paga fica a zero.
static CustoDoTarifario valorDaLei(bool paga, const CustoDoTarifario& doCliente, bool daTabela, int64_t tabela,
                                   bool mensal) {
  CustoDoTarifario k = {};
  if (!paga) return k;
  k = doCliente;
  if (!daTabela) return k;
  const int64_t v = (mensal && k.cobranca == COBRANCA_AO_DIA) ? dividirArredondado(tabela * 1200, 36525) : tabela;
  return semIvaComValor(k, v);
}

void contasMontarConsumo(OpcaoDoTarifario opcao, const PotenciaDoTarifario& p, const EnergiaDoTarifario& e,
                         const ReparticaoDoTarifario& reparticao, bool oferta, const ClienteDoDinheiro& cliente,
                         const TabelaDaLei* tabela, ConsumoFixo& c) {
  c              = ConsumoFixo{};
  c.opcao        = opcao;
  c.kvaMilesimos = p.kvaMilesimos;

  //  Os valores da lei do cliente passam aos da tabela quando ele os assume e
  //  a tabela é mais nova; a TAR que ele escreveu, também.
  const bool           leiDaTabela = cliente.assumirMaisRecentes && tabela != nullptr && tabela->inicio > cliente.tabela;
  const bool           tarDaTabela = !oferta && leiDaTabela;
  const bool           social      = oferta && cliente.tarifaSocial;
  const TarDaPotencia* tp          = contasTarDaPotencia(tabela, p.kvaMilesimos);

  //  A potência. Até 3,45 kVA, só com o total, a TAR sai da tabela, para cada
  //  parte ter o seu IVA: a normal numa oferta, e no tarifário do cliente a
  //  que a fatura dele traz (a social, com a tarifa social).
  c.separarTarDaPotencia = p.separarTar;
  c.potenciaTar          = p.tar;
  c.potenciaFornecedor   = p.fornecedor;
  c.potenciaTotal        = p.total;
  if (!p.separarTar && tp != nullptr && p.kvaMilesimos <= CONTAS_TAR_SEPARADA_ATE_KVA) {
    const bool    comSocial = !oferta && cliente.tarifaSocial && tp->social != CONTAS_SEM_VALOR;
    const int64_t incluida  = comSocial ? tp->social : tp->normal;
    c.separarTarDaPotencia  = true;
    c.potenciaTar           = semIvaComValor(p.tar, incluida);
    c.potenciaFornecedor    = semIvaComValor(p.total, contasSemIva(p.total) - incluida);
  }
  if (tp != nullptr) {
    const bool temSocial = (tp->social != CONTAS_SEM_VALOR);
    if (social && temSocial) {
      trocarTar(c.separarTarDaPotencia, c.potenciaTar, c.potenciaTotal, tp->normal, tp->social);
    } else if (tarDaTabela && c.separarTarDaPotencia) {
      c.potenciaTar = semIvaComValor(c.potenciaTar, (cliente.tarifaSocial && temSocial) ? tp->social : tp->normal);
    }
  }

  //  A energia, período a período, com a mesma troca da TAR.
  c.separarTarDaEnergia = e.separarTar;
  for (uint8_t q = 0; q < contasPeriodosDaOpcao(opcao); q++) {
    c.energia[q]          = e.periodo[q];
    const int64_t normal  = contasTarDaEnergia(tabela, p.kvaMilesimos, opcao, q, false);
    const int64_t daSocial = contasTarDaEnergia(tabela, p.kvaMilesimos, opcao, q, true);
    if (normal == CONTAS_SEM_VALOR) continue;
    if (social && daSocial != CONTAS_SEM_VALOR) {
      trocarTar(e.separarTar, c.energia[q].tar, c.energia[q].total, normal, daSocial);
    } else if (tarDaTabela && e.separarTar) {
      c.energia[q].tar =
          semIvaComValor(c.energia[q].tar, (cliente.tarifaSocial && daSocial != CONTAS_SEM_VALOR) ? daSocial : normal);
    }
  }

  //  O limite do IVA reduzido é do cliente, até 6,9 kVA.
  c.ivaReduzidoKwh30Dias = (p.kvaMilesimos <= CONTAS_IVA_REDUZIDO_ATE_KVA) ? cliente.ivaReduzidoKwh30Dias : 0;

  //  As taxas: os valores da lei do cliente, e a repartição dos custos da
  //  Tarifa Social, a do tarifário.
  const bool lei = leiDaTabela;
  c.dgeg = valorDaLei(cliente.pagaDgeg, cliente.dgeg, lei,
                      (tabela != nullptr) ? (cliente.empresa ? tabela->dgegEmpresa : tabela->dgegCasa) : 0, true);
  c.cav  = valorDaLei(cliente.pagaCav, cliente.cav, lei, (tabela != nullptr) ? tabela->cav : 0, true);
  c.iec  = valorDaLei(cliente.pagaIec, cliente.iec, lei, (tabela != nullptr) ? tabela->iec : 0, false);
  c.tarifaSocialKwh = reparticao.kwh;
  c.tarifaSocialDia = reparticao.dia;
}

void contasOfertaParaCliente(OpcaoDoTarifario opcao, PotenciaDoTarifario& p, EnergiaDoTarifario& e,
                             const ClienteDoDinheiro& cliente, const TabelaDaLei* tabela) {
  if (!cliente.tarifaSocial) return;
  const TarDaPotencia* tp = contasTarDaPotencia(tabela, p.kvaMilesimos);
  if (tp != nullptr && tp->social != CONTAS_SEM_VALOR) trocarTar(p.separarTar, p.tar, p.total, tp->normal, tp->social);
  for (uint8_t q = 0; q < contasPeriodosDaOpcao(opcao); q++) {
    const int64_t normal   = contasTarDaEnergia(tabela, p.kvaMilesimos, opcao, q, false);
    const int64_t daSocial = contasTarDaEnergia(tabela, p.kvaMilesimos, opcao, q, true);
    if (normal != CONTAS_SEM_VALOR && daSocial != CONTAS_SEM_VALOR) {
      trocarTar(e.separarTar, e.periodo[q].tar, e.periodo[q].total, normal, daSocial);
    }
  }
}

CustoDoTarifario contasPrecoDoExcedente(const CustoDoTarifario& preco, bool oferta, const CustoDoTarifario* atual) {
  CustoDoTarifario k = preco;
  if (oferta) k.ivaPct = (atual != nullptr) ? atual->ivaPct : 0;
  return k;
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
