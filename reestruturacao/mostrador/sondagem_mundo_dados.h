// ============================================================================
//  sondagem_mundo_dados.h — Os dados da tarefa sondagem_mundo
//
//  O ÚNICO sítio onde um dado da sondagem_mundo é declarado.
//
//  NÃO LEVA #pragma once: é incluído várias vezes, pelo gerar_estado.h, pelo
//  gerar_tabela.h e pelo dados.h, com a macro DADO definida de cada vez de
//  forma diferente.
//
//  O RETRATO É TUDO OU NADA: enquanto o apurado é falso, os dados do retrato
//  estão todos sem valor; com ele verdadeiro, têm todos valor. O retrato não muda
//  em execução: um mundo diferente reinicia o produto.
//
//  NADA DO RETRATO VAI PARA A CONFIGURAÇÃO: o contador é a fonte da verdade, e
//  o cliente não configura o que o contador já diz. Os únicos parâmetros são a
//  hora da revisão diária.
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

OPCOES_LISTA(NumeroDeFases,
             OPCAO(FASES_MONOFASICO, "monofasico", "Monofásico"),
             OPCAO(FASES_TRIFASICO,  "trifasico",  "Trifásico"))

//  Tirado do calendário ativo: CD é diário, CS é semanal. Desconhecido é um
//  calendário lido sem erro que não começa por nenhum dos dois: o produto só
//  trabalha com o diário e o semanal, e quem lê o ciclo trata o desconhecido
//  como inválido.
OPCOES_LISTA(CicloHorario,
             OPCAO(CICLO_SEMANAL,      "semanal",      "Semanal"),
             OPCAO(CICLO_DIARIO,       "diario",       "Diário"),
             OPCAO(CICLO_DESCONHECIDO, "desconhecido", "Desconhecido"))

//  Tirado do algarismo do calendário ativo: "CD3T" são três períodos. O valor
//  é o número de períodos. Desconhecido é um calendário lido sem erro que ali
//  não traz 1, 2 nem 3: quem lê trata-o como inválido.
OPCOES_LISTA(PeriodosDoContador,
             OPCAO_COM_VALOR(PERIODOS_DESCONHECIDO, 0, "desconhecido", "Desconhecido"),
             OPCAO_COM_VALOR(PERIODOS_SIMPLES,      1, "simples",      "Simples"),
             OPCAO_COM_VALOR(PERIODOS_BI_HORARIO,   2, "bi_horario",   "Bi-horário"),
             OPCAO_COM_VALOR(PERIODOS_TRI_HORARIO,  3, "tri_horario",  "Tri-horário"))

//  O que a tarefa está a fazer.
//    à espera da Base   a rede diz que a Base não está alcançável; não se
//                       pergunta nada nem se conta falha
//    a sondar           a primeira passagem, ainda sem retrato
//    apurado            o retrato está publicado; espera-se pela revisão
//    a rever            a revisão diária; o retrato anterior continua a valer
//    mundo mudou        a revisão deu pelo contador diferente: o retrato foi
//                       retirado e o reinício pedido
OPCOES_LISTA(SituacaoDaSondagemMundo,
             OPCAO(MUNDO_A_ESPERA_DA_BASE, "a_espera_da_base", "À espera da Base"),
             OPCAO(MUNDO_A_SONDAR,         "a_sondar",         "A sondar"),
             OPCAO(MUNDO_APURADO,          "apurado",          "Apurado"),
             OPCAO(MUNDO_A_REVER,          "a_rever",          "A rever"),
             OPCAO(MUNDO_MUDOU,            "mundo_mudou",      "Mundo mudou, a reiniciar"))

// ============================================================================
//  O retrato do contador
// ============================================================================

//  Diz que a sondagem correu bem no total: só com ele verdadeiro o retrato
//  vale. Quem lê o retrato confere-o primeiro, e falso é sempre PARAR.
DADO(bool, apurado, BLOCO_DA_SONDAGEM_MUNDO + 1, 1, false,
     .rotulo = "Mundo apurado", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "retrato")

//  Pela recusa: o registo da energia importada da fase 1 só existe num
//  trifásico.
DADO(NumeroDeFases, numeroDeFases, BLOCO_DA_SONDAGEM_MUNDO + 2, 1, SEM_VALOR,
     .rotulo = "Número de fases", .leitura = CANAIS_DE_CONSULTA, .grupo = "retrato",
     .instante = CAMPO(apuradoEmMs))

//  Pela recusa: o registo da energia exportada só existe com exportação.
DADO(bool, temExportacao, BLOCO_DA_SONDAGEM_MUNDO + 3, 1, SEM_VALOR,
     .rotulo = "Exportação", .leitura = CANAIS_DE_CONSULTA, .grupo = "retrato",
     .instante = CAMPO(apuradoEmMs))

//  Em VA, como o contador a dá; mostra-se em kVA.
DADO(uint32_t, potenciaContratada, BLOCO_DA_SONDAGEM_MUNDO + 4, 1, SEM_VALOR,
     .rotulo = "Potência contratada", .unidade = "kVA", .decimais = 3,
     .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "retrato", .instante = CAMPO(apuradoEmMs))

//  O nome do calendário TAL COMO O CONTADOR O DEVOLVE, com os espaços: "CD3T  ".
//  Guarda-se cru e interpreta-se por cima, no ciclo e no número de períodos.
DADO(Texto, calendarioAtivo, BLOCO_DA_SONDAGEM_MUNDO + 5, 6, SEM_VALOR,
     .rotulo = "Calendário ativo", .leitura = CANAIS_DE_CONSULTA, .grupo = "retrato",
     .instante = CAMPO(apuradoEmMs))

//  Desconhecido quando o calendário não começa por CD nem por CS.
DADO(CicloHorario, ciclo, BLOCO_DA_SONDAGEM_MUNDO + 6, 1, SEM_VALOR,
     .rotulo = "Ciclo horário do contador", .leitura = CANAIS_DE_CONSULTA, .grupo = "retrato",
     .instante = CAMPO(apuradoEmMs))

//  Desconhecido quando o calendário não traz 1, 2 nem 3. Serve o dinheiro e os
//  tarifários.
DADO(PeriodosDoContador, numeroDePeriodos, BLOCO_DA_SONDAGEM_MUNDO + 7, 1, SEM_VALOR,
     .rotulo = "Número de períodos", .leitura = CANAIS_DE_CONSULTA, .grupo = "retrato",
     .instante = CAMPO(apuradoEmMs))

//  Os bits 5:4 do primeiro octeto do status control: 0 é V0, 1 é V1. Muda as
//  tramas que o codec_mundo usa.
DADO(uint8_t, versaoHan, BLOCO_DA_SONDAGEM_MUNDO + 8, 1, SEM_VALOR,
     .rotulo = "Versão HAN", .leitura = CANAIS_DE_CONSULTA, .grupo = "retrato",
     .instante = CAMPO(apuradoEmMs))

//  O registo cru do status control, os dois octetos num só número, o primeiro
//  como o mais significativo: sai como 0x1323. Ninguém o lê: guarda-se para se
//  perceber em campo uma leitura estranha, sem lá ir com um portátil.
DADO(uint16_t, statusControl, BLOCO_DA_SONDAGEM_MUNDO + 9, 1, SEM_VALOR,
     .rotulo = "Status control (cru)", .leitura = CANAIS_DE_CONSULTA, .grupo = "retrato",
     .instante = CAMPO(apuradoEmMs), .hexadecimal = HEXADECIMAL_JUNTO)

//  Quando se tirou o retrato publicado. É o instante de todos os dados do
//  retrato, e a hora ISO dele é a hora do retrato.
DADO(int64_t, apuradoEmMs, BLOCO_DA_SONDAGEM_MUNDO + 10, 1, SEM_VALOR,
     .rotulo = "Apurado", .leitura = CANAIS_DE_CONSULTA, .grupo = "retrato",
     .instante = CAMPO(apuradoEmMs), .mostrarIdade = true, .mostrarHoraIso = true)

// ============================================================================
//  A sondagem
// ============================================================================

DADO(SituacaoDaSondagemMundo, situacao, BLOCO_DA_SONDAGEM_MUNDO + 11, 1, MUNDO_A_ESPERA_DA_BASE,
     .rotulo = "Situação", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem")

//  Quantas das cinco sondas faltam na passagem em curso. Sem valor fora de
//  uma passagem.
DADO(uint8_t, sondasEmFalta, BLOCO_DA_SONDAGEM_MUNDO + 12, 1, SEM_VALOR,
     .rotulo = "Sondas em falta", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem")

//  Quando se tenta outra vez, com recuo de 5 s até 5 min. Sem valor fora de
//  uma passagem.
DADO(int64_t, proximaTentativaEmMs, BLOCO_DA_SONDAGEM_MUNDO + 13, 1, SEM_VALOR,
     .rotulo = "Próxima tentativa", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem",
     .mostrarFalta = true)

//  Quando abre a revisão diária, e a que horas. Sem valor sem retrato
//  publicado.
DADO(int64_t, proximaRevisaoEmMs, BLOCO_DA_SONDAGEM_MUNDO + 14, 1, SEM_VALOR,
     .rotulo = "Próxima revisão", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem",
     .mostrarHoraIso = true, .mostrarFalta = true)

//  Os nomes dos dados do retrato que a revisão achou diferentes, separados
//  por vírgulas. Sem valor enquanto o mundo não mudou.
DADO(Texto, mudancas, BLOCO_DA_SONDAGEM_MUNDO + 15, 96, SEM_VALOR,
     .rotulo = "O que mudou", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem")

// ============================================================================
//  A revisão diária
// ============================================================================
//  Em hora legal. Ao fim do dia e não de madrugada, para uma revisão que falhe
//  ser notada por alguém. Só a hora se escolhe: o minuto é sempre o
//  SONDAGEM_MINUTO_DA_REVISAO (sondagem_mundo.cpp), fora das fronteiras dos
//  quartos de hora e das tarifas. Sem hora fidedigna, a revisão faz-se de 24
//  em 24 horas.

DADO(uint8_t, horaDaRevisao, BLOCO_DA_SONDAGEM_MUNDO + 16, 1, 20,
     .rotulo = "Hora da revisão do mundo", .restricao = intervalo(0, 23),
     .leitura = CANAIS_DE_CONFIGURACAO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "revisao",
     .ajuda = "Hora legal da revisão diária do retrato do contador; o minuto é sempre o 7.")

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (arquitetura.md).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_SONDAGEM_MUNDO + 17, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilha, BLOCO_DA_SONDAGEM_MUNDO + 18, 1, PILHA_DA_SONDAGEM_MUNDO,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

//  200 ms durante uma passagem, 1 s fora dela.
DADO(int64_t, cadenciaEmMs, BLOCO_DA_SONDAGEM_MUNDO + 19, 1, SEM_VALOR,
     .rotulo = "Cadência", .unidade = "ms", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, atualizadoEmMs, BLOCO_DA_SONDAGEM_MUNDO + 20, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .instante = CAMPO(atualizadoEmMs), .mostrarIdade = true)
