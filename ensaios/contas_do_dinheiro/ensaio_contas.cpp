// ============================================================================
//  ensaio_contas.cpp — As contas do dinheiro, fora da placa
//
//  Compila-se com o contas_do_dinheiro.cpp para wasm32 e corre no Node. Refaz
//  as duas faturas do ensaio.js da página (pasta pagina),
//  com os mesmos tarifários e os mesmos consumos: a de abril aceita até 2
//  cêntimos (ela arredonda linha a linha), a de janeiro tem de bater ao
//  cêntimo. Confere também o excedente, o consumo e o excedente por hora, a
//  leitura dos números do ficheiro, a tabela da lei, a montagem de um
//  tarifário (a TAR separada, a social, os valores mais recentes), a cópia
//  de uma oferta para o cliente e as combinações.
// ============================================================================

#include "contas_do_dinheiro.h"

extern "C" void imprimir(const char* texto, int tamanho) __attribute__((import_module("env"), import_name("imprimir")));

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
static void conferir(const char* nome, int64_t obtido, int64_t esperado, int64_t tolerancia) {
  const int64_t dif = obtido - esperado;
  const bool    ok  = (dif <= tolerancia && dif >= -tolerancia);
  if (!ok) falhas++;
  texto(ok ? "  certo  " : "  FALHA  ");
  texto(nome);
  texto(": ");
  numero(obtido);
  texto(" contra ");
  numero(esperado);
  texto(" (diferença ");
  numero(dif);
  texto(")");
  fim();
}

// --- os tarifários, como no protótipo (os preços em 1e-8 €) -----------------
static CustoDoTarifario c(int64_t valor, uint16_t iva) {
  CustoDoTarifario k = {};
  k.valor  = valor;
  k.ivaPct = iva * 100;
  return k;
}
static CustoDoTarifario ck(int64_t valor, uint16_t iva, uint16_t reduzido) {
  CustoDoTarifario k = c(valor, iva);
  k.temReduzido      = true;
  k.ivaReduzidoPct   = reduzido * 100;
  return k;
}
static CustoDoTarifario aoDia(CustoDoTarifario k) {
  k.cobranca = COBRANCA_AO_DIA;
  return k;
}

//  0,0936345 €/dia: a CAV de 2,85 €/mês, × 12 / 365,25, com 8 casas.
static const int64_t CAV_DIA = 9363450;

static ConsumoFixo janeiro() {
  ConsumoFixo j          = {};
  j.opcao                = TARIFARIO_SIMPLES;
  j.kvaMilesimos         = 6900;
  j.separarTarDaPotencia = true;
  j.potenciaTar          = c(12700000, 23);   // 0,1270
  j.potenciaFornecedor   = c(8830000, 23);    // 0,0883
  j.potenciaTotal        = c(0, 23);
  j.separarTarDaEnergia  = true;
  j.energia[0].tar        = ck(1390000, 23, 6);   // 0,0139
  j.energia[0].fornecedor = ck(9400000, 23, 6);   // 0,0940
  j.energia[0].total      = ck(0, 23, 6);
  j.ivaReduzidoKwh30Dias = 200;
  j.dgeg                 = c(7000000, 23);        // 0,07 ao mês
  j.cav                  = aoDia(c(CAV_DIA, 6));
  j.iec                  = c(0, 23);
  j.tarifaSocialKwh      = ck(206660, 23, 6);     // 0,0020666
  j.tarifaSocialDia      = c(0, 23);
  return j;
}

//  Dezembro: a TAR de antes de 1 de janeiro.
static ConsumoFixo dezembro() {
  ConsumoFixo d    = janeiro();
  d.potenciaTar    = c(12390000, 23);       // 0,1239
  d.energia[0].tar = ck(1160000, 23, 6);    // 0,0116
  return d;
}

static ConsumoFixo abril() {
  ConsumoFixo a          = {};
  a.opcao                = TARIFARIO_SIMPLES;
  a.kvaMilesimos         = 20700;
  a.separarTarDaPotencia = true;
  a.potenciaTar          = c(103090000, 23);   // 1,0309
  a.potenciaFornecedor   = c(147400000, 23);   // 1,4740
  a.potenciaTotal        = c(0, 23);
  a.separarTarDaEnergia  = false;
  a.energia[0].tar        = ck(0, 23, 23);
  a.energia[0].fornecedor = ck(0, 23, 23);
  a.energia[0].total      = ck(15050000, 23, 23);   // 0,1505
  a.ivaReduzidoKwh30Dias = 0;                        // acima de 6,9 kVA
  a.dgeg                 = c(35000000, 23);          // 0,35 ao mês
  a.cav                  = c(285000000, 6);          // 2,85 ao mês
  a.iec                  = c(100000, 23);            // 0,001
  a.tarifaSocialKwh      = ck(206660, 23, 23);
  a.tarifaSocialDia      = c(0, 23);
  return a;
}

static EnergiaDaConta energia(uint16_t dias, uint8_t meses, int64_t simples, int64_t vazio, int64_t ponta,
                              int64_t cheia) {
  EnergiaDaConta e = {dias, meses, simples, vazio, ponta, cheia};
  return e;
}

extern "C" int correr() {
  texto("As faturas");
  fim();
  {
    AcumuladorDaFatura f;
    contasComecar(f);
    contasSomarConsumo(f, abril(), energia(31, 1, 378000, 109000, 64000, 205000));
    conferir("abril, em cêntimos", contasEmCentimos(contasFechar(f).total), 17035, 2);
  }
  {
    AcumuladorDaFatura f;
    contasComecar(f);
    contasSomarConsumo(f, dezembro(), energia(11, 1, 372000, 0, 0, 372000));
    contasSomarConsumo(f, janeiro(), energia(20, 0, 600000, 0, 0, 600000));
    conferir("janeiro, em cêntimos", contasEmCentimos(contasFechar(f).total), 13793, 0);
  }

  texto("O excedente");
  fim();
  {
    //  17,43 kWh a 0,06 €/kWh, sem IVA: 1,0458 €.
    const ContaDoExcedente x = contasDoExcedente(c(6000000, 0), 17430);
    conferir("excedente sem IVA, em cêntimos", contasEmCentimos(x.valor), 105, 0);
    //  1 € de base com 23 % de IVA: o excedente é 1 − 0,23 = 0,77 €.
    const ContaDoExcedente y = contasDoExcedente(c(10000000, 23), 10000);
    conferir("excedente com IVA, em cêntimos", contasEmCentimos(y.valor), 77, 0);
  }

  texto("Por hora");
  fim();
  {
    //  1284 W na cheia a 0,1240 €/kWh com 23 %: 0,1958 €/h.
    ConsumoFixo t        = abril();
    t.opcao              = TARIFARIO_TRI_HORARIO;
    t.energia[2].total   = ck(12400000, 23, 6);
    conferir("consumo por hora na cheia, em milésimos", contasConsumoPorHora(t, 2, false, 1284), 196, 0);
    //  Com o IVA reduzido de 6 %: 0,1688 €/h.
    conferir("consumo por hora com IVA reduzido", contasConsumoPorHora(t, 2, true, 1284), 169, 0);
    //  30 W a 0,1505 €/kWh com 23 %: 0,0056 €/h, abaixo de um cêntimo.
    conferir("consumo por hora pequeno", contasConsumoPorHora(abril(), 0, false, 30), 6, 0);
    //  500 W injetados a 0,06 €/kWh, sem IVA: 0,030 €/h.
    conferir("excedente por hora", contasExcedentePorHora(c(6000000, 0), 500), 30, 0);
  }

  texto("A leitura do ficheiro");
  fim();
  {
    //  Como o llround da placa: metade para longe do zero, também nos negativos
    //  (a TAR social da energia pode ser negativa).
    conferir("arredondar 2,5", contasArredondar(2.5), 3, 0);
    conferir("arredondar -2,5", contasArredondar(-2.5), -3, 0);
    conferir("arredondar -2,4", contasArredondar(-2.4), -2, 0);
    conferir("a repartição de 7 casas, em 1e-8", contasParaOitoCasas(0.0020666), 206660, 0);
    conferir("uma TAR negativa, em 1e-8", contasParaOitoCasas(-0.0042), -420000, 0);
    conferir("23 %, em centésimos", contasParaCentesimos(23), 2300, 0);
  }

  texto("A tabela da lei");
  fim();
  {
    conferir("a data de 2027-01-01 00:00 UTC", contasDataDeUtc(1798761600LL), 20270101, 0);
    conferir("a data de 2026-12-17 23:59 UTC", contasDataDeUtc(1797551940LL), 20261217, 0);
    //  Cada tabela vale a partir do seu dia, e a seguinte entra no dela.
    conferir("a tabela em 2026-12-31", contasTabelaDaLei(20261231)->inicio, 20260101, 0);
    conferir("a tabela em 2027-01-01", contasTabelaDaLei(20270101)->inicio, 20270101, 0);
    conferir("antes de todas, a mais recente", contasTabelaDaLei(20251231)->inicio, 20270101, 0);
    //  A tarifa social tira o mesmo em todas as opções e períodos: confere a cópia.
    const int32_t datas[] = {20260101, 20270101};
    for (int32_t data : datas) {
      const TabelaDaLei* x = contasTabelaDaLei(data);
      const int64_t      d = contasTarDaEnergia(x, 6900, TARIFARIO_SIMPLES, 0, false) - contasTarDaEnergia(x, 6900, TARIFARIO_SIMPLES, 0, true);
      for (uint8_t op = 1; op < 3; op++) {
        for (uint8_t q = 0; q < contasPeriodosDaOpcao((OpcaoDoTarifario)op); q++) {
          conferir("o desconto social da energia", contasTarDaEnergia(x, 6900, (OpcaoDoTarifario)op, q, false) -
                   contasTarDaEnergia(x, 6900, (OpcaoDoTarifario)op, q, true), d, 10000);
        }
      }
    }
    conferir("a potência social de 2026 a 6,9 kVA", contasTarDaPotencia(contasTabelaDaLei(20260415), 6900)->social, 12700000, 0);
    conferir("5,75 kVA é da lei", contasPotenciaDaLei(5750) ? 1 : 0, 1, 0);
    conferir("5,7 kVA não é da lei", contasPotenciaDaLei(5700) ? 1 : 0, 0, 0);
    const TabelaDaLei* t = contasTabelaDaLei(20270101);
    conferir("a TAR social da energia tri, cheia, 6,9 kVA",
             contasTarDaEnergia(t, 6900, TARIFARIO_TRI_HORARIO, 2, true), -1660000, 0);
    conferir("sem TAR social a 10,35 kVA",
             contasTarDaEnergia(t, 10350, TARIFARIO_SIMPLES, 0, true) == CONTAS_SEM_VALOR ? 1 : 0, 1, 0);
    conferir("sem simples acima de 20,7 kVA",
             contasTarDaEnergia(t, 27600, TARIFARIO_SIMPLES, 0, false) == CONTAS_SEM_VALOR ? 1 : 0, 1, 0);
  }

  texto("Montar o tarifário");
  fim();
  {
    const TabelaDaLei* t = contasTabelaDaLei(20270101);
    ClienteDoDinheiro  cli = {};
    cli.ivaReduzidoKwh30Dias = 200;
    cli.tabela               = 20270101;

    //  Uma oferta só com o total, sem IVA (EDP Digital simples).
    PotenciaDoTarifario p = {};
    p.kvaMilesimos        = 3450;
    p.tar                 = c(0, 6);           // a taxa da TAR até 3,45 kVA
    p.total               = c(28910000, 23);   // 0,2891 €/dia
    EnergiaDoTarifario e  = {};
    e.periodo[0].total    = ck(14200000, 23, 6);   // 0,1420 €/kWh
    ConsumoFixo k         = {};
    ReparticaoDoTarifario rep = {};

    //  Até 3,45 kVA a TAR sai da tabela e paga a reduzida: 30 dias sem
    //  consumo, 0,1618 × 30 × 1,06 + 0,1273 × 30 × 1,23 = 9,84 €.
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, true, cli, t, k);
    AcumuladorDaFatura f;
    contasComecar(f);
    contasSomarConsumo(f, k, energia(30, 0, 0, 0, 0, 0));
    conferir("3,45 kVA com a TAR separada, em cêntimos", contasEmCentimos(contasFechar(f).total), 984, 0);
    //  O mesmo, como tarifário do cliente só com o total: separa-se também,
    //  e dá o mesmo (com o total todo à normal seriam 10,67 €).
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, false, cli, t, k);
    contasComecar(f);
    contasSomarConsumo(f, k, energia(30, 0, 0, 0, 0, 0));
    conferir("3,45 kVA do cliente, em cêntimos", contasEmCentimos(contasFechar(f).total), 984, 0);
    //  Com tarifa social, o total do cliente já traz a TAR social: separa-se
    //  por ela. 0,1791 €/dia: 0,0518 × 30 × 1,06 + 0,1273 × 30 × 1,23 = 6,34 €.
    {
      ClienteDoDinheiro social = cli;
      social.tarifaSocial      = true;
      PotenciaDoTarifario q    = p;
      q.total                  = c(17910000, 23);
      contasMontarConsumo(TARIFARIO_SIMPLES, q, e, rep, false, social, t, k);
      conferir("3,45 kVA do cliente, a TAR social separada", k.potenciaTar.valor, 5180000, 0);
      contasComecar(f);
      contasSomarConsumo(f, k, energia(30, 0, 0, 0, 0, 0));
      conferir("3,45 kVA do cliente com tarifa social, em cêntimos", contasEmCentimos(contasFechar(f).total), 634, 0);
    }
    conferir("a TAR da potência a 3,45 kVA paga a reduzida", contasIvaDaTarDaPotencia(3450, 600, 2300), 600, 0);
    conferir("a 4,6 kVA, a normal", contasIvaDaTarDaPotencia(4600, 600, 2300), 2300, 0);
    conferir("um preço de oferta sem a reduzida", contasCustoDaOferta(28910000, false, 2300, -1).temReduzido ? 1 : 0, 0, 0);

    //  A tarifa social a 6,9 kVA: sai a TAR normal e entra a social, na
    //  potência (0,5780 − 0,3236 + 0,1035) e na energia (0,1420 − 0,0457 − 0,0042).
    p.kvaMilesimos   = 6900;
    p.tar            = c(0, 23);
    p.total          = c(57800000, 23);
    cli.tarifaSocial = true;
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, true, cli, t, k);
    conferir("a potência com a TAR social", k.potenciaTotal.valor, 35790000, 0);
    conferir("a energia com a TAR social", k.energia[0].total.valor, 9210000, 0);
    //  No tarifário do cliente não se troca: a fatura já traz o desconto.
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, false, cli, t, k);
    conferir("o do cliente sem troca", k.potenciaTotal.valor, 57800000, 0);
    //  A oferta que passa a tarifário do cliente leva já a TAR social, e as
    //  contas dão o mesmo que as da oferta.
    {
      PotenciaDoTarifario q = p;
      EnergiaDoTarifario  r = e;
      contasOfertaParaCliente(TARIFARIO_SIMPLES, q, r, cli, t);
      conferir("a cópia da potência com a TAR social", q.total.valor, 35790000, 0);
      conferir("a cópia da energia com a TAR social", r.periodo[0].total.valor, 9210000, 0);
      contasMontarConsumo(TARIFARIO_SIMPLES, q, r, rep, false, cli, t, k);
      conferir("a cópia, nas contas do cliente", k.potenciaTotal.valor, 35790000, 0);
    }

    //  Assumir os valores mais recentes, com uma tabela mais nova do que a
    //  dele: a TAR que escreveu e os valores da lei passam aos da tabela.
    cli.tarifaSocial        = false;
    cli.assumirMaisRecentes = true;
    cli.tabela              = 20260101;
    cli.empresa             = true;
    cli.pagaDgeg            = true;
    cli.dgeg                = c(7000000, 23);
    cli.pagaCav             = true;
    cli.cav                 = aoDia(c(1, 6));
    cli.pagaIec             = false;
    p.separarTar            = true;
    p.tar                   = c(12700000, 23);
    p.fornecedor            = c(8830000, 23);
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, false, cli, t, k);
    conferir("a TAR do cliente passa à da tabela", k.potenciaTar.valor, 32360000, 0);
    conferir("a DGEG de empresa", k.dgeg.valor, 35000000, 0);
    conferir("a contribuição audiovisual ao dia", k.cav.valor, CAV_DIA, 0);
    conferir("o IEC que não paga fica a zero", k.iec.valor, 0, 0);
    //  Sem assumir, fica tudo como ele escreveu.
    cli.assumirMaisRecentes = false;
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, false, cli, t, k);
    conferir("sem assumir, a TAR dele", k.potenciaTar.valor, 12700000, 0);
    conferir("sem assumir, a DGEG dele", k.dgeg.valor, 7000000, 0);

    //  Acima de 6,9 kVA não há IVA reduzido no consumo.
    p.kvaMilesimos = 10350;
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, false, cli, t, k);
    conferir("o limite a 10,35 kVA", k.ivaReduzidoKwh30Dias, 0, 0);

    //  A repartição é a de cada tarifário, numa oferta e no do cliente.
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, true, cli, t, k);
    conferir("uma oferta sem repartição", k.tarifaSocialKwh.valor, 0, 0);
    rep.kwh = ck(206660, 23, 6);
    rep.dia = c(1000000, 23);
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, true, cli, t, k);
    conferir("a repartição que a oferta traz", k.tarifaSocialKwh.valor, 206660, 0);
    contasMontarConsumo(TARIFARIO_SIMPLES, p, e, rep, false, cli, t, k);
    conferir("a repartição do tarifário do cliente, por dia", k.tarifaSocialDia.valor, 1000000, 0);
  }

  texto("O excedente de uma oferta");
  fim();
  {
    const CustoDoTarifario atual = c(6000000, 23);
    conferir("o IVA do excedente de uma oferta é o do atual",
             contasPrecoDoExcedente(c(5000000, 0), true, &atual).ivaPct, 2300, 0);
    conferir("sem atual, 0 %", contasPrecoDoExcedente(c(5000000, 0), true, nullptr).ivaPct, 0, 0);
    conferir("o do cliente fica com a dele", contasPrecoDoExcedente(c(5000000, 6), false, &atual).ivaPct, 600, 0);
  }

  texto(falhas == 0 ? "Tudo certo." : "Há falhas.");
  fim();
  return falhas;
}
