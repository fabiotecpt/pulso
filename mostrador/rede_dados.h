// ============================================================================
//  rede_dados.h — Os dados da tarefa rede
//
//  O ÚNICO sítio onde um dado da rede é declarado. Daqui saem o campo no
//  EstadoRede, a linha na tabela descritiva, o valor inicial, a exposição por
//  cada canal, a validação e a gravação.
//
//  NÃO LEVA #pragma once: é incluído várias vezes, pelo gerar_estado.h, pelo
//  gerar_tabela.h e pelo dados.h, com a macro DADO definida de cada vez de
//  forma diferente.
//
//  A forma da linha e das opções está no comum.h. Os números derivam do
//  BLOCO_DA_REDE. Os grupos são o assunto de cada dado; os que se guardam em
//  ficheiro têm .ficheiro, e é isso que a consola marca, não o grupo.
//
//  OS PARÂMETROS — os dados com .ficheiro — são lidos uma vez, no arranque:
//  gravar um parâmetro reinicia o produto, e é esse reinício que os aplica.
//  Reconfigurar o AP a quente derrubava os clientes a meio, incluindo quem
//  acabou de gravar. Todos são repostos pela reposição da rede.
// ============================================================================

// ============================================================================
//  As opções
// ============================================================================

//  Por onde a Base fala com o Mostrador. Serve dois dados: o caminho
//  configurado, que só ordena a procura, e o caminho de facto, tirado do
//  endereço onde a Base foi achada. Quando batem, dizem o mesmo.
OPCOES_LISTA(CaminhoParaABase,
             OPCAO(BASE_PELA_STA, "pela_sta", "Pela rede de casa (STA)"),
             OPCAO(BASE_PELO_AP,  "pelo_ap",  "Pela rede do Mostrador (AP)"))

//  São quatro e não duas porque "não há credenciais" e "há credenciais e não
//  pega" pedem mensagens diferentes: uma manda configurar, a outra esperar.
OPCOES_LISTA(SituacaoDaSta,
             OPCAO(STA_SEM_CREDENCIAIS, "sem_credenciais", "Sem credenciais"),
             OPCAO(STA_A_LIGAR,         "a_ligar",         "A ligar"),
             OPCAO(STA_LIGADA,          "ligada",          "Ligada"),
             OPCAO(STA_A_AGUARDAR,      "a_aguardar",      "A aguardar nova tentativa"))

//  As razões do Wi-Fi que dizem alguma coisa a quem instala, nos números do
//  ESP-IDF. Um código que não está aqui mostra-se só pelo número, que se
//  procura na lista do ESP-IDF.
OPCOES_LISTA(RazaoDoWifi,
             OPCAO_COM_VALOR(RAZAO_NENHUMA,             0,                                  "nenhuma",             "Sem razão do Wi-Fi"),
             OPCAO_COM_VALOR(RAZAO_HANDSHAKE_A_QUATRO,  WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT, "handshake_a_quatro",  "Handshake falhou, password errada?"),
             OPCAO_COM_VALOR(RAZAO_SINAL_PERDIDO,       WIFI_REASON_BEACON_TIMEOUT,         "sinal_perdido",       "Sinal do router perdido"),
             OPCAO_COM_VALOR(RAZAO_REDE_NAO_ENCONTRADA, WIFI_REASON_NO_AP_FOUND,            "rede_nao_encontrada", "Rede não encontrada"),
             OPCAO_COM_VALOR(RAZAO_AUTENTICACAO,        WIFI_REASON_AUTH_FAIL,              "autenticacao",        "Autenticação falhou"),
             OPCAO_COM_VALOR(RAZAO_ASSOCIACAO,          WIFI_REASON_ASSOC_FAIL,             "associacao",          "Associação falhou"),
             OPCAO_COM_VALOR(RAZAO_HANDSHAKE,           WIFI_REASON_HANDSHAKE_TIMEOUT,      "handshake",           "Handshake falhou, password errada?"),
             OPCAO_COM_VALOR(RAZAO_LIGACAO,             WIFI_REASON_CONNECTION_FAIL,        "ligacao",             "Ligação falhou"))

//  A sondagem de pontos, que troca de extensor quando o sinal piorou. Como
//  funciona está no rede.cpp.
OPCOES_LISTA(SituacaoDaSondagem,
             OPCAO(SONDAGEM_DESARMADA,          "desarmada",          "Desarmada"),
             OPCAO(SONDAGEM_ARMADA_POR_TROCA,   "armada_por_troca",   "Armada por troca de ponto"),
             OPCAO(SONDAGEM_ARMADA_NO_ARRANQUE, "armada_no_arranque", "Armada no arranque"),
             OPCAO(SONDAGEM_EM_CURSO,           "em_curso",           "Em curso"))

OPCOES_LISTA(ResultadoDaSondagem,
             OPCAO(SONDAGEM_TROCOU,             "trocou",             "Trocou"),
             OPCAO(SONDAGEM_SEM_MELHORIA,       "sem_melhoria",       "Sem melhoria"),
             OPCAO(SONDAGEM_PONTO_BOM_AUSENTE,  "ponto_bom_ausente",  "Ponto bom ausente"),
             OPCAO(SONDAGEM_SO_UM_PONTO,        "so_um_ponto",        "Só um ponto"),
             OPCAO(SONDAGEM_FALHOU,             "falhou",             "Falhou"))

//  Os graus da escada de descoberta da Base, por esta ordem. O primeiro que
//  der resposta ganha.
OPCOES_LISTA(GrauDaDescoberta,
             OPCAO(DESCOBERTA_PARADA,     "parada",         "Parada"),
             OPCAO(DESCOBERTA_SONDA,      "sonda",          "Sonda em difusão"),
             OPCAO(DESCOBERTA_MDNS,       "mdns",           "mDNS"),
             OPCAO(DESCOBERTA_CLIENTES,   "clientes_do_ap", "Clientes do AP"),
             OPCAO(DESCOBERTA_VARRIMENTO, "varrimento",     "Varrimento da sub-rede"),
             OPCAO(DESCOBERTA_EM_PAUSA,   "em_pausa",       "Em pausa entre voltas"))

//  De onde veio o endereço da Base que a rede está a usar.
OPCOES_LISTA(OrigemDoEnderecoDaBase,
             OPCAO(ORIGEM_CONFIGURACAO, "configuracao", "Dado na configuração"),
             OPCAO(ORIGEM_SONDA,        "sonda",        "Sonda em difusão"),
             OPCAO(ORIGEM_MDNS,         "mdns",         "mDNS"),
             OPCAO(ORIGEM_CLIENTES,     "clientes",     "Clientes do AP"),
             OPCAO(ORIGEM_VARRIMENTO,   "varrimento",   "Varrimento da sub-rede"))


// ============================================================================
//  O AP
// ============================================================================
//  Sobe no arranque e fica SEMPRE no ar, com ou sem credenciais: é
//  funcionamento normal, para casas sem internet, e é a via de recuperação.
//  Sobe com os parâmetros de baixo, e só mudam com um reinício.
//
//  Os dados de estado arrancam sem valor: até à primeira atualização, não se
//  sabe nada.

//  O de fábrica é mostrXXXX, dos últimos dois bytes do MAC, calculado pela
//  rede no arranque.
DADO(Texto, nomeDoAp, BLOCO_DA_REDE + 1, 32, "",
     .rotulo = "Nome da rede do Mostrador", .restricao = comprimento(1, 32),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ap", .derivado = true, .ambito = REPOR_REDE,
     .ajuda = "Nome com que a rede própria do Mostrador aparece.")

//  Igual em todos os aparelhos e em texto claro no .bin publicado: tem de
//  passar a ser gerada no fabrico (pendente na rede, 04).
DADO(Texto, passwordDoAp, BLOCO_DA_REDE + 2, 64, "Mostrador2026.",
     .rotulo = "Palavra-passe da rede do Mostrador", .restricao = comprimento(8, 64),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ap", .ambito = REPOR_REDE,
     .ofuscar = CANAIS_DE_PARAMETRO)

//  NÃO pode ser 192.168.4.x: com a Base pelo AP, ela mantém o AP dela nessa
//  sub-rede, e duas sub-redes iguais nas duas pontas partem o encaminhamento.
DADO(Texto, enderecoDoAp, BLOCO_DA_REDE + 3, 15, "192.168.5.1",
     .rotulo = "Endereço do Mostrador na rede própria", .restricao = ip(),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ap", .ambito = REPOR_REDE,
     .ajuda = "Não pode estar em 192.168.4.x, que é a sub-rede da Base.")

//  O de fábrica é o do AP (mostrXXXX), calculado pela rede no arranque; vazio
//  volta a ele. O mDNS fica sempre no ar: é também por ele que se procura a
//  Base.
DADO(Texto, nomeMdnsDoMostrador, BLOCO_DA_REDE + 4, 32, "",
     .rotulo = "Nome na rede de casa", .restricao = comprimento(0, 32),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "ap", .derivado = true, .ambito = REPOR_REDE,
     .ajuda = "Nome pelo qual o Mostrador se encontra na rede de casa (nome.local). Vazio volta ao de fábrica.")

//  Falso só se o AP não subiu.
DADO(bool, apNoAr, BLOCO_DA_REDE + 5, 1, SEM_VALOR,
     .rotulo = "AP no ar", .leitura = CANAIS_DE_CONSULTA, .grupo = "ap")

//  Um só rádio, um só canal: o AP é forçado para o canal da STA.
DADO(uint8_t, canalDoAp, BLOCO_DA_REDE + 6, 1, SEM_VALOR,
     .rotulo = "Canal Wi-Fi", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "ap")

//  Quantos clientes estão associados ao AP: a Base, quando vai pelo AP, e quem
//  se ligar para configurar. O AP aceita quatro.
DADO(uint8_t, clientesNoAp, BLOCO_DA_REDE + 7, 1, SEM_VALOR,
     .rotulo = "Clientes no AP", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "ap")

//  A ligacao_local espera por isto para anunciar o serviço, que é quem sabe o
//  porto.
DADO(bool, mdnsNoAr, BLOCO_DA_REDE + 8, 1, SEM_VALOR,
     .rotulo = "mDNS no ar", .leitura = CANAIS_DE_CONSULTA, .grupo = "ap")

// ============================================================================
//  A STA
// ============================================================================

//  Vazio = sem credenciais: o AP fica no ar e a STA não tenta.
DADO(Texto, nomeDaRede, BLOCO_DA_REDE + 9, 32, "",
     .rotulo = "Rede Wi-Fi de casa", .restricao = comprimento(0, 32),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "sta", .ambito = REPOR_REDE)

DADO(Texto, passwordDaRede, BLOCO_DA_REDE + 10, 64, "",
     .rotulo = "Palavra-passe da rede Wi-Fi de casa", .restricao = comprimento(0, 64),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "sta", .ambito = REPOR_REDE,
     .ofuscar = CANAIS_DE_PARAMETRO)

//  É por aqui que se sabe se a STA está ligada.
DADO(SituacaoDaSta, situacaoDaSta, BLOCO_DA_REDE + 11, 1, SEM_VALOR,
     .rotulo = "Situação da STA", .leitura = CANAIS_DE_CONSULTA, .grupo = "sta")

//  Os três seguintes só têm valor com a STA ligada.
DADO(Texto, ipDaSta, BLOCO_DA_REDE + 12, 15, SEM_VALOR,
     .rotulo = "IP da STA", .leitura = CANAIS_DE_CONSULTA, .grupo = "sta")

//  O sinal do Mostrador ao router.
DADO(int32_t, sinalDaSta, BLOCO_DA_REDE + 13, 1, SEM_VALOR,
     .rotulo = "Sinal da STA", .unidade = "dBm", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "sta")

//  O ponto de acesso a que a STA está ligada: com extensores, várias redes têm
//  o mesmo nome, e é o BSSID que diz qual delas é.
DADO(uint8_t, bssidDaSta, BLOCO_DA_REDE + 14, 6, SEM_VALOR,
     .rotulo = "BSSID da STA", .leitura = CANAIS_DE_CONSULTA, .grupo = "sta",
     .hexadecimal = HEXADECIMAL_SEPARADO)

DADO(uint32_t, tentativasFalhadasSeguidas, BLOCO_DA_REDE + 15, 1, SEM_VALOR,
     .rotulo = "Falhas seguidas", .leitura = CANAIS_DE_CONSULTA, .grupo = "sta")

//  A razão que o Wi-Fi deu na última falha da STA — uma tentativa que esgotou
//  o prazo, ou a rede que caiu. Fica depois de a STA voltar a ligar, para se
//  ver o que se passou. Sem valor enquanto não houve falha nenhuma.
DADO(RazaoDoWifi, razaoDaUltimaFalha, BLOCO_DA_REDE + 16, 1, SEM_VALOR,
     .rotulo = "Razão da última falha", .leitura = CANAIS_DE_CONSULTA, .grupo = "sta")

//  Quando é a próxima tentativa de ligar. Sem valor quando não há nenhuma
//  marcada.
DADO(int64_t, proximaTentativaEmMs, BLOCO_DA_REDE + 17, 1, SEM_VALOR,
     .rotulo = "Próxima tentativa", .leitura = CANAIS_DE_CONSULTA, .grupo = "sta",
     .tempo = TEMPO_IDADE)

// ============================================================================
//  A sondagem de pontos
// ============================================================================
//  O PONTO BOM é o último ponto de acesso que a rede deu como bom: é com ele
//  que se compara cada ligação nova, para saber se se ligou a um pior. Vive em
//  RAM: depois de um arranque não há nenhum. Como se fixa está no rede.cpp.

//  Se há ponto bom. Junta numa linha o BSSID e o sinal de baixo, que ficam
//  sem valor quando não há.
DADO(bool, temPontoBom, BLOCO_DA_REDE + 18, 1, SEM_VALOR,
     .rotulo = "Tem ponto bom", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem")

DADO(uint8_t, bssidDoPontoBom, BLOCO_DA_REDE + 19, 6, SEM_VALOR,
     .rotulo = "BSSID do ponto bom", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem",
     .hexadecimal = HEXADECIMAL_SEPARADO)

DADO(int32_t, sinalDoPontoBom, BLOCO_DA_REDE + 20, 1, SEM_VALOR,
     .rotulo = "Sinal do ponto bom", .unidade = "dBm", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "sondagem")

DADO(SituacaoDaSondagem, situacaoDaSondagem, BLOCO_DA_REDE + 21, 1, SEM_VALOR,
     .rotulo = "Sondagem de pontos", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem")

//  Quando é a próxima sondagem. Sem valor quando não há nenhuma marcada.
DADO(int64_t, proximaSondagemEmMs, BLOCO_DA_REDE + 22, 1, SEM_VALOR,
     .rotulo = "Próxima sondagem", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem",
     .tempo = TEMPO_IDADE)

//  Sem valor enquanto não houve nenhuma.
DADO(ResultadoDaSondagem, resultadoDaUltimaSondagem, BLOCO_DA_REDE + 23, 1, SEM_VALOR,
     .rotulo = "Última sondagem", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem")

//  Os dois contadores ficam com o último valor depois de a sondagem desarmar.
DADO(uint8_t, sondagensSemMelhoria, BLOCO_DA_REDE + 24, 1, SEM_VALOR,
     .rotulo = "Sondagens sem melhoria", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem")

DADO(uint8_t, sondagensSemPontoBom, BLOCO_DA_REDE + 25, 1, SEM_VALOR,
     .rotulo = "Sondagens sem o ponto bom", .leitura = CANAIS_DE_CONSULTA, .grupo = "sondagem")

// ============================================================================
//  A Base
// ============================================================================

//  Só ordena a procura, e escolhe a escada do recuo da STA.
DADO(CaminhoParaABase, caminhoParaABaseConfigurado, BLOCO_DA_REDE + 26, 1, BASE_PELA_STA,
     .rotulo = "Ligação à Base",
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "base", .ambito = REPOR_REDE,
     .ajuda = "Pela rede do Mostrador serve as casas sem internet.")

//  Endereço escrito à mão é sobreposição: é este, não se procura. Vazio quer
//  dizer "descobre tu", que é o caso do cliente normal.
DADO(Texto, enderecoDaBase, BLOCO_DA_REDE + 27, 15, "",
     .rotulo = "Endereço da Base", .restricao = ipOuVazio(),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "base", .ambito = REPOR_REDE,
     .ajuda = "Vazio: o Mostrador descobre-a sozinho.")

//  Vazia = sem chave. Havendo chave, são doze algarismos, os mesmos na Base e
//  no Mostrador.
DADO(Texto, chaveBaseMostrador, BLOCO_DA_REDE + 28, 12, "",
     .rotulo = "Chave da Base",
     .restricao = comprimentoOuVazio(12, 12) + caracteres("0123456789"),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "base", .ambito = REPOR_REDE,
     .ajuda = "A mesma na Base e no Mostrador. Vazia: sem chave; senão, doze algarismos.",
     .ofuscar = CANAIS_DE_PARAMETRO)

//  Onde mora a Base, já resolvida — dada na configuração ou descoberta. Quem
//  fala com ela lê este, e nunca sabe de onde veio. Os três seguintes ficam
//  sem valor enquanto a Base não for conhecida.
DADO(Texto, enderecoDaBaseApurado, BLOCO_DA_REDE + 29, 15, SEM_VALOR,
     .rotulo = "Endereço IP da Base", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "base")

DADO(OrigemDoEnderecoDaBase, origemDoEnderecoDaBase, BLOCO_DA_REDE + 30, 1, SEM_VALOR,
     .rotulo = "Origem do endereço da Base", .leitura = CANAIS_DE_CONSULTA, .grupo = "base")

//  Por onde a Base está de facto, tirado do endereço: na sub-rede do AP está
//  pelo AP, noutra está pela STA.
DADO(CaminhoParaABase, caminhoParaABaseEmUso, BLOCO_DA_REDE + 31, 1, SEM_VALOR,
     .rotulo = "Caminho até à Base", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "base")

//  Se vale a pena falar com a Base agora: o endereço é conhecido e o rádio do
//  caminho até ela está no ar (o AP pelo AP, a STA ligada pela STA). É o único
//  dado da rede que a tarefa base lê, para não saber nada dos caminhos. Sem
//  endereço, ou com o rádio do caminho em baixo, é falso: uma tentativa
//  condenada contava como falha da Base, e cinco mandavam redescobri-la.
DADO(bool, baseAlcancavel, BLOCO_DA_REDE + 32, 1, SEM_VALOR,
     .rotulo = "Base alcançável", .leitura = CANAIS_DE_CONSULTA | ECRA, .grupo = "base")

//  O sinal com que o AP do Mostrador recebe a Base. Só pelo AP: pela STA o
//  Mostrador não vê o sinal da Base ao router. Com mais de um cliente no AP e
//  nenhum casamento pela tabela do DHCP, não se sabe qual é a Base, e fica
//  sem valor.
DADO(int32_t, sinalDaBaseNoAp, BLOCO_DA_REDE + 33, 1, SEM_VALOR,
     .rotulo = "Sinal da Base no AP", .unidade = "dBm", .leitura = CANAIS_DE_CONSULTA | ECRA,
     .grupo = "base")

//  Onde vai a procura agora.
DADO(GrauDaDescoberta, grauDaDescoberta, BLOCO_DA_REDE + 34, 1, SEM_VALOR,
     .rotulo = "Descoberta da Base", .leitura = CANAIS_DE_CONSULTA, .grupo = "base")

//  O último endereço que o varrimento da sub-rede experimentou. Enquanto a
//  descoberta está no varrimento, diz onde a procura vai; depois, onde parou.
//  Sem valor enquanto nunca se varreu.
DADO(Texto, ultimoEnderecoVarrido, BLOCO_DA_REDE + 35, 15, SEM_VALOR,
     .rotulo = "Último endereço varrido", .leitura = CANAIS_DE_CONSULTA, .grupo = "base")

//  Quando recomeça a procura, entre duas voltas que acabaram sem achar a
//  Base. Sem valor quando não há nenhuma marcada.
DADO(int64_t, proximaDescobertaEmMs, BLOCO_DA_REDE + 36, 1, SEM_VALOR,
     .rotulo = "Próxima descoberta", .leitura = CANAIS_DE_CONSULTA, .grupo = "base",
     .tempo = TEMPO_IDADE)

// ============================================================================
//  A tarefa
// ============================================================================
//  Os quatro dados que todas as tarefas têm (documentação geral, 65).

//  A marca de água: o mínimo que a pilha alguma vez teve livre desde que a
//  tarefa nasceu. É o número que diz se a tarefa foi mal dimensionada, antes
//  de rebentar.
DADO(uint32_t, pilhaMinimaLivre, BLOCO_DA_REDE + 37, 1, SEM_VALOR,
     .rotulo = "Pilha mínima livre", .unidade = "B", .leitura = CANAIS_DE_CONSULTA,
     .grupo = "tarefa")

DADO(uint32_t, pilhaTotal, BLOCO_DA_REDE + 38, 1, PILHA_DA_REDE,
     .rotulo = "Pilha", .unidade = "B", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa")

//  A espera da passagem atual: 1 s quando há trabalho, 5 s quando está
//  estável. É por ela que se lê a idade do estado.
DADO(int64_t, cadenciaMs, BLOCO_DA_REDE + 39, 1, SEM_VALOR,
     .rotulo = "Cadência", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa", .tempo = TEMPO_DURACAO)

//  O instante da última atualização do estado. Mostra-se pela idade: muito
//  mais do que a cadência, a tarefa encravou.
DADO(int64_t, estadoAtualizadoEmMs, BLOCO_DA_REDE + 40, 1, SEM_VALOR,
     .rotulo = "Estado atualizado", .leitura = CANAIS_DE_CONSULTA, .grupo = "tarefa",
     .tempo = TEMPO_IDADE)
