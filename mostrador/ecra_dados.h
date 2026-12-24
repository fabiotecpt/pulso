// ============================================================================
//  ecra_dados.h — Os dados da tarefa ecra
//
//  O ÚNICO sítio onde um dado do ecra é declarado. Sem #pragma once: é
//  incluído uma vez por geração (documentação geral, 65). O que o ecra faz
//  e porquê: documentação do ecra, 19.
//
//  OS NÚMEROS
//    19001 a 19049   os parâmetros; de 19007 para cima ficam para os que vêm
//                    (a lista dos ecrãs escolhidos…)
//    19050 a 19195   o estado; de 19063 para cima ficam para os que vêm (o
//                    ecrã em vigor, a situação em vigor…)
//    19196 a 19199   os quatro dados comuns
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  Um painel desconfigurado não é uma situação em que fique: o ecrã inicia-o
//  logo de novo, e conta-o no reiniciosDoPainel (19061).
OPCOES_LISTA(SituacaoDoPainel,
             OPCAO(PAINEL_A_INICIAR,    "a_iniciar",    "A iniciar"),
             OPCAO(PAINEL_A_FUNCIONAR,  "a_funcionar",  "A funcionar"),
             OPCAO(PAINEL_SEM_RESPOSTA, "sem_resposta", "Sem resposta"))

// ============================================================================
//  Os parâmetros
// ============================================================================

//  O mínimo de 5 % é para o ecrã não ficar apagado por engano: apagá-lo de
//  noite é o brilho reduzido a zero.
DADO(uint8_t, brilhoDoEcra, BLOCO_DO_ECRA + 1, 1, 80,
     .rotulo = "Brilho do ecrã", .unidade = "%", .restricao = intervalo(5, 100),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ecra",
     .ajuda = "O brilho normal do ecrã.",
     .semReinicio = true)

DADO(uint8_t, brilhoReduzido, BLOCO_DO_ECRA + 2, 1, 40,
     .rotulo = "Brilho reduzido", .unidade = "%", .restricao = intervalo(0, 100),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ecra",
     .ajuda = "O brilho entre as horas de início e de fim, com o brilho reduzido de noite "
              "ligado. Com 0, o ecrã apaga-se.",
     .semReinicio = true)

DADO(bool, brilhoReduzidoDeNoite, BLOCO_DO_ECRA + 3, 1, true,
     .rotulo = "Brilho reduzido de noite",
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ecra",
     .ajuda = "Liga o brilho reduzido entre as horas de início e de fim.",
     .semReinicio = true)

//  As horas são inclusive: de 21 a 7 é das 21:00:00 às 07:59:59, e de 21 a 21
//  é a hora das 21 completa. Um início maior do que o fim atravessa a
//  meia-noite.
DADO(uint8_t, horaDeInicioDoBrilhoReduzido, BLOCO_DO_ECRA + 4, 1, 21,
     .rotulo = "Início do brilho reduzido", .restricao = intervalo(0, 23),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ecra",
     .ajuda = "Hora legal em que o brilho reduzido começa, às :00.",
     .semReinicio = true)

DADO(uint8_t, horaDeFimDoBrilhoReduzido, BLOCO_DO_ECRA + 5, 1, 7,
     .rotulo = "Fim do brilho reduzido", .restricao = intervalo(0, 23),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ecra",
     .ajuda = "Hora legal em que o brilho reduzido acaba, inclusive: com 7, acaba às 07:59.",
     .semReinicio = true)

//  Em princípio temporário. Conta com a passagem para ele, que dura 0,7 s.
DADO(uint8_t, tempoPorEcra, BLOCO_DO_ECRA + 6, 1, 5,
     .rotulo = "Tempo por ecrã", .unidade = "s", .restricao = intervalo(2, 60),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ecra",
     .ajuda = "Quanto tempo fica cada ecrã antes de passar ao seguinte.",
     .semReinicio = true)

// ============================================================================
//  O painel
// ============================================================================

//  A iniciar até à primeira leitura do painel, e durante uma nova iniciação.
//  A funcionar: respondeu com o identificador do modelo e no estado de
//  funcionamento. Sem resposta: o identificador não é o do modelo (um fio
//  solto, ou sem painel). Lê-se pelo SDA.
DADO(SituacaoDoPainel, situacaoDoPainel, BLOCO_DO_ECRA + 50, 1, PAINEL_A_INICIAR,
     .rotulo = "Situação do painel", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel")

//  Se a janela do brilho reduzido está a decorrer agora. Com a redução
//  desligada é Não; sem hora, fica sem valor, e o ecrã fica no brilho normal.
//  O brilho aplicado deduz-se daqui.
DADO(bool, brilhoReduzidoEmVigor, BLOCO_DO_ECRA + 51, 1, SEM_VALOR,
     .rotulo = "Brilho reduzido em vigor", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel")

//  O sinal de vida: sobe em cada quadro enviado ao painel.
DADO(uint32_t, quadrosDesenhados, BLOCO_DO_ECRA + 52, 1, 0,
     .rotulo = "Quadros desenhados", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel")

//  Os quadros do último segundo completo: o ritmo real.
DADO(uint16_t, quadrosNoUltimoSegundo, BLOCO_DO_ECRA + 53, 1, SEM_VALOR,
     .rotulo = "Quadros no último segundo", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel")

//  O desenho no sprite e o envio ao painel, juntos, contando só o tempo em
//  que a tarefa correu (o contador do FreeRTOS): o que as outras tarefas e a
//  flash lhe tiram a meio não entra. É o custo de um quadro.
DADO(int64_t, duracaoDoUltimoQuadroMs, BLOCO_DO_ECRA + 54, 1, SEM_VALOR,
     .rotulo = "Duração do último quadro", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel",
     .tempo = TEMPO_DURACAO)

DADO(int64_t, duracaoMaximaDoQuadroMs, BLOCO_DO_ECRA + 55, 1, SEM_VALOR,
     .rotulo = "Duração máxima do quadro", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel",
     .tempo = TEMPO_DURACAO)

//  O maior tempo de relógio entre o fim de dois quadros seguidos: o tempo em
//  que o ecrã esteve parado, venha a pausa de onde vier (a flash, que para os
//  dois núcleos, as tarefas de prioridade maior, uma nova iniciação do
//  painel). Devia andar pela cadência, 33 ms.
DADO(int64_t, intervaloMaximoEntreQuadrosMs, BLOCO_DO_ECRA + 56, 1, SEM_VALOR,
     .rotulo = "Intervalo máximo entre quadros", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel",
     .tempo = TEMPO_DURACAO)

//  O que o painel responde pelo SDA, lido de ECRA_LEITURA_DO_PAINEL_MS em
//  ECRA_LEITURA_DO_PAINEL_MS. Sem resposta, os bytes
//  vêm a 0x00 ou a 0xFF.
//
//  O identificador (comando 0x04): os três bytes pela ordem em que chegam. O
//  GC9A01 deve dar 0x009A01.
DADO(uint32_t, identificadorDoPainel, BLOCO_DO_ECRA + 57, 1, SEM_VALOR,
     .rotulo = "Identificador do painel", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel",
     .hexadecimal = HEXADECIMAL_JUNTO)

//  O estado do ecrã (comando 0x0A): 0x9C é o booster ligado, fora do sono,
//  no modo normal e com o ecrã ligado. Um painel reiniciado sozinho volta ao
//  sono, com o ecrã desligado (0x08).
DADO(uint8_t, estadoDoPainel, BLOCO_DO_ECRA + 58, 1, SEM_VALOR,
     .rotulo = "Estado do painel", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel",
     .hexadecimal = HEXADECIMAL_JUNTO)

//  A orientação (comando 0x0B) e o formato do pixel (comando 0x0C): têm de
//  ser os que o painel tinha logo a seguir à iniciação. Um painel que recebeu
//  lixo como comandos (o DC solto) pode estar ligado e no modo normal, e
//  mostrar preto com estes trocados.
DADO(uint8_t, orientacaoDoPainel, BLOCO_DO_ECRA + 59, 1, SEM_VALOR,
     .rotulo = "Orientação do painel", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel",
     .hexadecimal = HEXADECIMAL_JUNTO)

DADO(uint8_t, formatoDoPixelDoPainel, BLOCO_DO_ECRA + 60, 1, SEM_VALOR,
     .rotulo = "Formato do pixel do painel", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel",
     .hexadecimal = HEXADECIMAL_JUNTO)

//  As vezes em que o ecrã voltou a iniciar o painel desde o arranque: por o
//  encontrar desconfigurado, ou por voltar a responder depois de não o fazer.
DADO(uint32_t, reiniciosDoPainel, BLOCO_DO_ECRA + 61, 1, 0,
     .rotulo = "Reinícios do painel", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel")

//  Quando a situacaoDoPainel (19050) mudou pela última vez, ou o painel foi
//  iniciado de novo.
DADO(int64_t, situacaoDoPainelMudouEmMs, BLOCO_DO_ECRA + 62, 1, SEM_VALOR,
     .rotulo = "Situação do painel mudou", .leitura = CANAIS_DE_CONSULTA, .grupo = "painel",
     .tempo = TEMPO_IDADE)

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DO_ECRA + 196, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DO_ECRA + 197, 1, PILHA_DO_ECRA,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

//  O intervalo entre quadros.
DADO(int64_t, cadenciaMs, BLOCO_DO_ECRA + 198, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DO_ECRA + 199, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
