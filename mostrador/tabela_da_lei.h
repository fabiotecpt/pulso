// ============================================================================
//  tabela_da_lei.h — Os valores da lei que as contas do dinheiro usam
//
//  A TAR da ERSE (a normal e a social, da potência e da energia, em BTN), a
//  DGEG de casa e de empresa, a contribuição audiovisual e o IEC, cada tabela
//  com a data em que começa a valer (pode ser a meio do ano). As contas usam uma só: a da data
//  das contas, ou a mais recente que houver (contasTabelaDaLei).
//
//  PARA ATUALIZAR
//    Acrescentar uma tabela ao fim de TABELAS_DA_LEI, com a data do primeiro
//    dia, tirada do ficheiro da ERSE (s_tarifas_net.xlsx: a "Tarifas Acesso",
//    BTN ≤ 20,7 kVA e > 20,7 kVA, e a "Tarifa Social Acesso"; ou do PDF das
//    tarifas de acesso às redes, como a de 2026). Os preços vão
//    sem IVA, em 1e-8 € (0,3236 €/dia = 32360000). As potências são as da
//    tabela da ERSE; onde a ERSE escreveu 5,7 kVA, fica 5,75. A TAR social só
//    existe nas potências que a ERSE lhe dá, e uma tabela com mais ou menos
//    serve sem mudar código.
//
//  As TAR são as mesmas em todas as regiões.
//
//  É incluído SÓ pelo contas_do_dinheiro.cpp. O porquê: documentação do
//  dinheiro, 21.
// ============================================================================

#pragma once

#include "contas_do_dinheiro.h"

//  Sem TAR social nesta potência ou nesta energia.
#define SEM_SOCIAL CONTAS_SEM_VALOR

//  A energia de uma faixa de potências: por opção, os períodos pela ordem das
//  contas (o simples: a energia toda; o bi: o vazio e o fora de vazio; o tri:
//  o vazio, a ponta e a cheia). Uma opção que a faixa não tem fica sem valor.
#define SEM_OPCAO {CONTAS_SEM_VALOR, CONTAS_SEM_VALOR, CONTAS_SEM_VALOR}

static const TabelaDaLei TABELAS_DA_LEI[] = {
    {
        20260101,
        //  A potência, €/dia: a normal e a social.
        13,
        {
            {1150, 5730000, 2120000},
            {2300, 11450000, 4230000},
            {3450, 17180000, 6350000},
            {4600, 22910000, 8470000},
            {5750, 28640000, 10580000},
            {6900, 34360000, 12700000},
            {10350, 51540000, SEM_SOCIAL},
            {13800, 68720000, SEM_SOCIAL},
            {17250, 85910000, SEM_SOCIAL},
            {20700, 103090000, SEM_SOCIAL},
            {27600, 132480000, SEM_SOCIAL},
            {34500, 165600000, SEM_SOCIAL},
            {41400, 198720000, SEM_SOCIAL},
        },
        //  A energia, €/kWh, por faixa de potências.
        2,
        {
            //  Até 20,7 kVA; a social só até 6,9 kVA.
            {20700,
             6900,
             {
                 {6070000, CONTAS_SEM_VALOR, CONTAS_SEM_VALOR},   // simples
                 {1580000, 8350000, CONTAS_SEM_VALOR},            // bi: vazio, fora de vazio
                 {1580000, 24520000, 4120000},                    // tri: vazio, ponta, cheia
             },
             {
                 {1390000, CONTAS_SEM_VALOR, CONTAS_SEM_VALOR},
                 {-3100000, 3670000, CONTAS_SEM_VALOR},
                 {-3100000, 19840000, -560000},
             }},
            //  Acima de 20,7 kVA, até 41,4 kVA: só o tri-horário, e sem social.
            {41400,
             0,
             {
                 SEM_OPCAO,
                 SEM_OPCAO,
                 {1500000, 24570000, 5240000},
             },
             {
                 SEM_OPCAO,
                 SEM_OPCAO,
                 SEM_OPCAO,
             }},
        },
        //  A DGEG, a contribuição audiovisual e o IEC: os das faturas de 2026.
        7000000,
        35000000,
        285000000,
        100000,
    },
    {
        20270101,
        //  A potência, €/dia: a normal e a social.
        13,
        {
            {1150, 5390000, 1730000},
            {2300, 10790000, 3450000},
            {3450, 16180000, 5180000},
            {4600, 21570000, 6900000},
            {5750, 26970000, 8630000},
            {6900, 32360000, 10350000},
            {10350, 48540000, SEM_SOCIAL},
            {13800, 64720000, SEM_SOCIAL},
            {17250, 80900000, SEM_SOCIAL},
            {20700, 97080000, SEM_SOCIAL},
            {27600, 129440000, SEM_SOCIAL},
            {34500, 161810000, SEM_SOCIAL},
            {41400, 194170000, SEM_SOCIAL},
        },
        //  A energia, €/kWh, por faixa de potências.
        2,
        {
            //  Até 20,7 kVA; a social só até 6,9 kVA.
            {20700,
             6900,
             {
                 {4570000, CONTAS_SEM_VALOR, CONTAS_SEM_VALOR},   // simples
                 {1500000, 6090000, CONTAS_SEM_VALOR},            // bi: vazio, fora de vazio
                 {1500000, 16580000, 3330000},                    // tri: vazio, ponta, cheia
             },
             {
                 {-420000, CONTAS_SEM_VALOR, CONTAS_SEM_VALOR},
                 {-3490000, 1100000, CONTAS_SEM_VALOR},
                 {-3490000, 11590000, -1660000},
             }},
            //  Acima de 20,7 kVA, até 41,4 kVA: só o tri-horário, e sem social.
            {41400,
             0,
             {
                 SEM_OPCAO,
                 SEM_OPCAO,
                 {1500000, 17580000, 4330000},
             },
             {
                 SEM_OPCAO,
                 SEM_OPCAO,
                 SEM_OPCAO,
             }},
        },
        //  A DGEG ao mês (casa e empresa: Portaria 311/2002, artigo 6.º), a
        //  contribuição audiovisual ao mês e o IEC por kWh.
        7000000,
        35000000,
        285000000,
        100000,
    },
};

static const uint8_t NUMERO_DE_TABELAS_DA_LEI = sizeof(TABELAS_DA_LEI) / sizeof(TABELAS_DA_LEI[0]);

#undef SEM_SOCIAL
#undef SEM_OPCAO
