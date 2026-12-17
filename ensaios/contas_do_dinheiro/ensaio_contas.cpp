// ============================================================================
//  ensaio_contas.cpp — As contas do dinheiro, fora da placa
//
//  Compila-se com o contas_do_dinheiro.cpp para wasm32 e corre no Node. Refaz
//  as duas faturas do ensaio.js da página (pasta pagina),
//  com os mesmos tarifários e os mesmos consumos: a de abril aceita até 2
//  cêntimos (ela arredonda linha a linha), a de janeiro tem de bater ao
//  cêntimo. Confere também o excedente, o consumo e o excedente por hora, e a
//  leitura dos números do ficheiro.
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

  texto(falhas == 0 ? "Tudo certo." : "Há falhas.");
  fim();
  return falhas;
}
