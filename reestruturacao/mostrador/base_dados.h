// ============================================================================
//  base_dados.h — Os dados da tarefa base
//
//  O ÚNICO sítio onde um dado da base é declarado. Daqui saem o campo no
//  EstadoBase, a linha na tabela descritiva, o valor inicial e a exposição por
//  cada canal.
//
//  NÃO LEVA #pragma once: é incluído várias vezes, pelo gerar_estado.h, pelo
//  gerar_tabela.h e pelo dados.h, com a macro DADO definida de cada vez de
//  forma diferente.
//
//  A base não tem parâmetros: tudo aqui é o retrato dos pedidos. Só se sabe
//  se a Base falou; se o contador respondeu é do codec_mundo.
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  O código de um pedido, nos números com que chega. Positivo é a Base a
//  falar, mesmo um 404, e mostra-se pelo número. De -1 a -11 são os do
//  HTTPClient: a Base não falou. De -100 para baixo são os desta tarefa: uns
//  em que nem se tentou, outros em que a Base falou e o corpo não serve.
//
//  OS TRÊS DO CORPO são a Base a falar e o corpo a não servir: houve
//  transação, mas o corpo não chegou inteiro, ou veio numa forma que a base
//  não lê. Não se entregam meio corpo nem bytes que não são o corpo.
//    cortado     chegaram menos bytes do que o Content-Length anunciou: é o
//                sintoma de um sinal fraco.
//    parado      os bytes deixaram de chegar e esgotou-se o limite, com a
//                ligação ainda aberta.
//    em pedaços  Transfer-Encoding: chunked. O fluxo cru traz os tamanhos dos
//                pedaços no meio do corpo; o contrato pressupõe Content-Length.
//
//  O URL GRANDE não se envia cortado: um caminho de injeção truncado levava à
//  Base uma trama diferente da pedida, e ela executava-a.
OPCOES_LISTA(CodigoDoPedido,
             OPCAO_COM_VALOR(CLIENTE_LIGACAO_RECUSADA,  HTTPC_ERROR_CONNECTION_REFUSED,  "ligacao_recusada",      "Ligação recusada"),
             OPCAO_COM_VALOR(CLIENTE_CABECALHO,         HTTPC_ERROR_SEND_HEADER_FAILED,  "cabecalho_nao_enviado", "Cabeçalho não enviado"),
             OPCAO_COM_VALOR(CLIENTE_CORPO,             HTTPC_ERROR_SEND_PAYLOAD_FAILED, "corpo_nao_enviado",     "Corpo não enviado"),
             OPCAO_COM_VALOR(CLIENTE_SEM_LIGACAO,       HTTPC_ERROR_NOT_CONNECTED,       "sem_ligacao",           "Sem ligação"),
             OPCAO_COM_VALOR(CLIENTE_LIGACAO_PERDIDA,   HTTPC_ERROR_CONNECTION_LOST,     "ligacao_perdida",       "Ligação perdida"),
             OPCAO_COM_VALOR(CLIENTE_SEM_FLUXO,         HTTPC_ERROR_NO_STREAM,           "sem_fluxo",             "Sem fluxo"),
             OPCAO_COM_VALOR(CLIENTE_NAO_E_HTTP,        HTTPC_ERROR_NO_HTTP_SERVER,      "nao_e_servidor_http",   "Não é servidor HTTP"),
             OPCAO_COM_VALOR(CLIENTE_SEM_MEMORIA,       HTTPC_ERROR_TOO_LESS_RAM,        "sem_memoria",           "Sem memória"),
             OPCAO_COM_VALOR(CLIENTE_CODIFICACAO,       HTTPC_ERROR_ENCODING,            "codificacao",           "Codificação não suportada"),
             OPCAO_COM_VALOR(CLIENTE_ESCRITA_NO_FLUXO,  HTTPC_ERROR_STREAM_WRITE,        "escrita_no_fluxo",      "Escrita no fluxo falhou"),
             OPCAO_COM_VALOR(CLIENTE_TEMPO_DE_LEITURA,  HTTPC_ERROR_READ_TIMEOUT,        "tempo_de_leitura",      "Tempo de leitura esgotado"),
             OPCAO_COM_VALOR(BASE_NAO_TENTADO,          -100, "nao_tentado",      "Não tentado"),
             OPCAO_COM_VALOR(BASE_RESPOSTA_GRANDE,      -101, "resposta_grande",  "Resposta não coube"),
             OPCAO_COM_VALOR(BASE_SEM_BUFFER,           -102, "sem_buffer",       "Lugar sem PSRAM"),
             OPCAO_COM_VALOR(BASE_URL_GRANDE,           -103, "url_grande",       "URL não coube"),
             OPCAO_COM_VALOR(BASE_CORPO_CORTADO,        -104, "corpo_cortado",    "Corpo cortado a meio"),
             OPCAO_COM_VALOR(BASE_CORPO_PARADO,         -105, "corpo_parado",     "Corpo parado, tempo esgotado"),
             OPCAO_COM_VALOR(BASE_CORPO_EM_PEDACOS,     -106, "corpo_em_pedacos", "Corpo em pedaços (chunked)"))

// ============================================================================
//  A Base
// ============================================================================

//  Se a Base respondeu ao último pedido tentado. Diz por si o que se lê das
//  falhas seguidas, e é o que o ecrã mostra na situação do produto. Sem valor
//  até ao primeiro pedido tentado; um pedido que nem se tentou não o muda.
DADO(bool, responde, BLOCO_DA_BASE + 1, 1, SEM_VALOR,
     .rotulo = "Base responde", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "base")

//  Sem valor enquanto a Base nunca respondeu.
DADO(int64_t, ultimaRespostaEmMs, BLOCO_DA_BASE + 2, 1, SEM_VALOR,
     .rotulo = "Última resposta", .leitura = CANAIS_DE_CONSULTA, .grupo = "base",
     .instante = CAMPO(ultimaRespostaEmMs), .mostrarIdade = true)

//  Seguidas SEM resposta, com a Base alcançável. Um pedido que nem se tentou
//  não conta: é o que a rede vai ler para redescobrir a Base ao fim de cinco
//  (arquitetura.md, pendência 18.1.1), e contá-lo mandava-a procurar o que
//  ela já anda a procurar.
DADO(uint32_t, falhasSeguidas, BLOCO_DA_BASE + 3, 1, 0,
     .rotulo = "Falhas seguidas", .leitura = CANAIS_DE_CONSULTA, .grupo = "base")

// ============================================================================
//  Os pedidos
// ============================================================================

//  Houve transação, boa ou má.
DADO(uint32_t, pedidosFeitos, BLOCO_DA_BASE + 4, 1, 0,
     .rotulo = "Pedidos feitos", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

//  Nem chegou a haver tentativa: a Base não estava alcançável, ou o pedido não
//  servia (sem caminho, URL grande, lugar sem PSRAM).
DADO(uint32_t, naoTentados, BLOCO_DA_BASE + 5, 1, 0,
     .rotulo = "Pedidos não tentados", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos")

//  Quando acabou de se atender o último pedido, tentado ou não. É o instante
//  do código e da duração de baixo, que deixam de ter a idade do estado
//  porque a base publica em cada acordar.
DADO(int64_t, ultimoPedidoEmMs, BLOCO_DA_BASE + 6, 1, SEM_VALOR,
     .rotulo = "Último pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos",
     .instante = CAMPO(ultimoPedidoEmMs), .mostrarIdade = true)

DADO(CodigoDoPedido, ultimoCodigo, BLOCO_DA_BASE + 7, 1, SEM_VALOR,
     .rotulo = "Código do último pedido", .leitura = CANAIS_DE_CONSULTA, .grupo = "pedidos",
     .instante = CAMPO(ultimoPedidoEmMs))

//  Sem valor quando o último pedido nem se tentou. Tem teto no limite do
//  próprio pedido, e fica em ms para se comparar com ele.
DADO(int64_t, duracaoDoUltimoPedido, BLOCO_DA_BASE + 8, 1, SEM_VALOR,
     .rotulo = "Duração do último pedido", .unidade = "ms", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "pedidos", .instante = CAMPO(ultimoPedidoEmMs))

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (arquitetura.md).

DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_BASE + 9, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilha, BLOCO_DA_BASE + 10, 1, PILHA_DA_BASE,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

//  A espera máxima na caixa: a tarefa acorda com um pedido, ou ao fim disto
//  para caducar os lugares e publicar.
DADO(int64_t, cadenciaEmMs, BLOCO_DA_BASE + 11, 1, SEM_VALOR,
     .rotulo = "Cadência", .unidade = "ms", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

DADO(int64_t, atualizadoEmMs, BLOCO_DA_BASE + 12, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .instante = CAMPO(atualizadoEmMs), .mostrarIdade = true)
