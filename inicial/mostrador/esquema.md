# Mostrador — esquema do projeto

Colar no início de cada conversa. Só tem o que uma conversa precisa e não encontra nos ficheiros anexados; o porquê de cada regra está no `.ino` ou no `.h` onde ela vive. Pendência resolvida sai; decisão substituída reescreve-se. **Teto: 500 linhas — crescer é alarme, não progresso.**

---

## 1. Produto e documentos

**1.1** **Base**: ponte RS-485↔WiFi sem semântica, devolve bytes crus do contador. **Mostrador** (ESP32-S3-WROOM-1-N16R8, Arduino IDE, FreeRTOS, 17 tarefas): pede à Base, interpreta, agrega, grava, serve por consola, página local e túnel.

**1.2** Documentos que mandam: `arquitetura_mostrador_v4.md`, `especificacao_dados_v14.md`, `contrato_base_mostrador_v7.md`, `catalogo_comandos_HAN_v14.md`, `reconstrucao_v1.md` (reconstrução no arranque e lacunas em regime). O rascunho de páginas saiu (4.4.8): onde os documentos ainda falam nele, vale este esquema (5.1).

**1.3** Ficheiros comuns: só o `tipos.h` (formas e mecanismo de mostrar) e o `vocabulario.h` (nomes, medidas, pilhas de todas as tarefas). **Não se criam outros.** O `rotas.ino` tem as rotas e a `TAREFAS_A_MOSTRAR`.

---

## 2. Tarefas — o que falta em cada uma

**2.1**

| Tarefa | Situação |
|---|---|
| `configuracao`, `rede`, `base`, `consola` | A funcionar |
| `logs` | A funcionar em RAM; a gravação nos ficheiros (4.4.11) por ensaiar (5.11) |
| `sondagem_mundo`, `codec_mundo` | A funcionar em mono com exportação V1; outros mundos escritos, por ensaiar (5.11) |
| `relogio`, `erse` | A funcionar; ensaios em 5.11 |
| `agregacao_energia` | Escrita: reconstrução no arranque, lacunas em regime, anel de quartos, estimativa e indicadores, mono e tri; por ensaiar (5.11) |
| `agregacao_eletrica` | Escrita: médias e extremos de V e S, mono e tri, e a potência mínima da noite; o mono já corria, o tri por ensaiar (5.11) |
| `reiniciar` | A funcionar; pergunta à `armazenamentoJaSalvou` e à `logsJaSalvou` |
| `armazenamento` | Monta a flash e grava o que as agregações entregam; lista, lê aos pedaços e lê registos pela família e pelo UTC; por ensaiar (5.11) |
| `ligacao_local` | Servidor no ar (`esp_http_server`, 4.1.4): só GET; servem `ficheiros`, `descarregar` e `erse`; o resto em 5.3; por ensaiar (5.11) |
| `ecra`, `ligacao_remota`, `ota` | Esqueleto: compila, nasce, dorme; trabalho marcado com `>>> AQUI ... <<<` |

**2.2** Tarefa nova entra em quatro sítios: o `.ino`, a tabela de criação do `mostrador.ino`, a `TAREFAS_A_MOSTRAR`, e pilha/prioridade/núcleo no `vocabulario.h`.

---

## 3. O que se chama de fora

**3.1** Leitura de estados: `configuracaoLer / mundoLer / relogioLer / redeLer / baseLerEstado / erseLer / codecMundoLer / agregacaoEnergiaLer / agregacaoEletricaLer / armazenamentoLer / reiniciarLer (Estado&)`, sempre com `= {}`.

**3.2**

| Quem | Assinatura | Usado por |
|---|---|---|
| `codec_mundo` | `bool codecMundoObter(uint16_t id, int64_t& valor, int64_t& instanteEmMs)` | `erse` (período do contador), `agregacao_energia` (A+, A−), `agregacao_eletrica` (V, S, P) |
| | `bool codecMundoObterRelogio(LeituraDoRelogio&)` — crua | **só o `relogio`** |
| `relogio` | `relogioAgora()`, `relogioUtcDe(ms)` — 0 sem hora; `relogioParaHoraLegal(utc, HoraLegal&)`; `relogioFormatarIsoUtc / IsoLegal(utc, char*, size_t)` | `logs`, `codec_mundo`, `erse`, as duas agregações, `armazenamento`, `reiniciar` |
| `erse` | `erseClassificarPeriodo(utc)`, `erseNomeDoPeriodo(Periodo)`, `erseNomeDaSituacao`, `erseEnviarDados` — anuncia `erse-<versão>.json` (`erse.json` sem versão) | `agregacao_energia`, `codec_mundo`, rotas |
| `base` | `basePedir(PedidoHttp)`, `baseColher(Bilhete, RespostaHttp&)`, `baseLibertar(Bilhete)`, `baseNomeDoCodigo(int)` | `sondagem_mundo`, `codec_mundo`, rotas (proxy) |
| `armazenamento` | `armazenamentoGravar(const RegistoParaGravar&)` — fila sem retorno, nunca bloqueia | as duas agregações |
| | `bool armazenamentoJaSalvou()` | `reiniciar` |
| | `int32_t armazenamentoTamanhoDoFicheiro(nome)` (−1 = não há); `bool armazenamentoLerFicheiro(nome, uint8_t*, capacidade, size_t& lidos)`; `bool armazenamentoGravarFicheiro(nome, const uint8_t*, tamanho)` — atómica; `bool armazenamentoApagarFicheiro(nome)`. Ficheiros pequenos, inteiros, na tarefa de quem chama | `configuracao`; quem mais precisar de um ficheiro |
| | `bool armazenamentoAcrescentarAoFicheiro(nome, const uint8_t*, tamanho)` — um fecho, cria se não existir, confere pelo tamanho; `bool armazenamentoProcurarNumerados(prefixo, uint32_t& menor, uint32_t& maior, uint16_t& quantos)` — nomes `/<prefixo>-NNNNNN.bin`, sem tranca | `logs`; o anel de 10 s (5.15) |
| | `bool armazenamentoEFicheiroDeDados(nome)` — de dados, quarentena de um, ou `logs-NNNNNN.bin`; `bool armazenamentoLerPedaco(nome, uint32_t deslocamento, uint8_t*, capacidade, size_t& lidos, uint32_t& tamanhoDoFicheiro)` — só desses, sem tranca, abre e fecha por pedaço | rotas (`descarregar`), `logs` |
| | `bool armazenamentoLerRegistos(FamiliaDeRegisto, int64_t desdeUtc, uint16_t quantos, uint8_t*, capacidade, uint16_t& lidos)` — registos seguidos sem cabeçalho; o UTC arredonda ao intervalo da família; atravessa os meses sozinha; o que não existe (sem ficheiro, depois do fim, cabeçalho que não bate) vem a 0xFF; para no instante atual e na capacidade; falso sem flash, sem hora ou com erro de leitura | `agregacao_energia` (reconstrução); a `/api/ler` vai usar |
| | `armazenamentoListarFicheiros(Escritor&)` — todos, com o espaço | rotas (`ficheiros`) |
| | `armazenamentoNomeDaSituacao(uint8_t)` | situação do produto |
| `reiniciar` | `pedirReinicio(motivo)`, `pedirReinicioComLog(motivo, codigo, valor)`, `vaiReiniciar()`. Quem tem algo a salvar lê o `vaiReiniciar()`, salva e expõe `bool xxxJaSalvou()`, que entra na `reiniciarTodosJaSalvaram()`; espera mínima 5 s, máxima 15 s | `configuracao`, `relogio`, `sondagem_mundo`, `ota`, rotas |
| `logs` | `registarLog(nivel, codigo, valor)`; `logsRegistarTradutor(codigo, tradutor)` no `xxxCriar()` | todas |
| | `bool logsJaSalvou()` | `reiniciar` |
| | `uint16_t logsPercorrer(desde, quantos, bool soSessaoAtual, VisitanteDeLog, void*)` — da mais recente para trás, anel e ficheiros, já fundidas; o visitante devolve falso para parar; na tarefa de quem pede; `logsFormatarMensagem` formata a linha — buffers de `TAMANHO_DOS_TEMPOS_DO_LOG` e `TAMANHO_DO_TEXTO_DO_LOG` (`vocabulario.h`) | rotas (`logs`) |
| `configuracao` | `configuracaoRepor(AmbitoDeReposicao)` | rotas, botão |
| | `configuracaoAmbitoDoArranque()` — o âmbito colhido no `configuracaoCriar()` | `armazenamento` |
| `ota` | `otaComecar / otaReceberPedaco / otaConcluir / otaEstaEmCurso` | a `ligacao_local` vai usar |
| `rotas.ino` | `diagnosticoDaTarefa(e, handle, PILHA_DA_X)`, `formatarDuracao`, `formatarValorEscalado` | todas |

---

## 4. Decisões que não estão escritas num ficheiro só

### 4.1 Arduino

**4.1.1** Todos os `.ino` são **uma unidade de compilação**: nomes internos levam o prefixo da tarefa.

**4.1.2** **`enum` ou `struct` de um `.ino` não entra em assinatura nenhuma, nem de `template`**: o IDE gera os protótipos no topo, onde o tipo ainda não existe. O mesmo para tipos de bibliotecas que o `tipos.h` não inclui — o `File` do LittleFS, por exemplo. Conferências em compilação sobre tabelas locais fazem-se com uma lambda dentro do `static_assert` (molde `codec_mundo`).

**4.1.3** ArduinoJson **7.4.3**. LittleFS: **o `format()` só acerta na partição depois de um `begin()`** — sem ele procura o subtipo littlefs, que a nossa (`spiffs`) não é. É o `joltwallet/littlefs` que a Espressif indica, com o littlefs original; core 3.3.11: `CACHE_SIZE` 512, `WRITE_SIZE` 128, `PAGE_SIZE` 256, `BLOCK_CYCLES` 512, `FLUSH_FILE_EVERY_WRITE` desligado.

**4.1.4** **Servidor web: `esp_http_server`**, na tarefa `httpd` que ele cria, com pilha, prioridade e núcleo da `ligacao_local`; a tarefa `ligacao_local` só o arranca, vigia e anuncia no mDNS. Pedidos um de cada vez; envio e receção com limite de 10 s; 4 ligações, a mais antiga cede. **O `http_parser` declara `HTTP_GET`/`HTTP_POST`, os nomes do `MetodoHttp`**: na `ligacao_local` incluem-se trocados para `HTTP_PARSER_GET/POST` e desfaz-se a seguir — mais ninguém inclui o `esp_http_server.h`. O `httpd_req_t` não entra em assinaturas: o atendedor é uma lambda dentro da função que o regista. **Rotas binárias anunciam o ficheiro** pela `anunciarFicheiro(e, nome, tamanho)` (tamanho −1 = não se sabe) antes do primeiro `bytes()`; a porta HTTP põe o nome no `Content-Disposition` e tira o `Content-Type` da extensão (tabela `LIGACAO_LOCAL_TIPOS_POR_EXTENSAO`: `.json` → `application/json`; o resto `application/octet-stream`). Extensão nova é uma linha na tabela; rotas e `tipos.h` não mudam.

### 4.2 Regras transversais

**4.2.1** Comentários em português acentuado, sem números de pontos nem versões de documentos; o que sai pela série vai sem acentos.

**4.2.2** Ausência é vazio, nunca zero nem booleano paralelo: em branco na consola, `null` no JSON.

**4.2.3** **Todo o tempo é `int64_t`, todo o instante vem do `agoraEmMs()`**. UTC em segundos, instantes em ms. UTC a zero = não havia hora. Instantes de leituras do contador podem ser negativos.

**4.2.4** **Um dono por ficheiro ou partição**: a flash de dados (LittleFS) é do `armazenamento` — monta, formata, grava, apaga. Quem precisa de um ficheiro seu (a `configuracao`, o seu JSON) é dono do conteúdo e passa pelas funções de ficheiro dele (3.2). As aplicações são da `ota`.

**4.2.5** **Conversões de horas só no `relogio`.** Uma medição classifica-se pelo seu instante: `erseClassificarPeriodo(relogioUtcDe(instanteEmMs))`; acumula-se pelos ciclos diário e semanal, nunca pelo período aplicável nem pelo do contador.

**4.2.6** **O `estado_mundo` não muda em execução**; `estaApurado` a falso é sempre parar.

**4.2.7** A configuração publica-se uma vez por arranque; gravar ou repor pede reinício. Antes de ler um parâmetro, `estaPublicada`; antes de abrir um ficheiro, `flashMontada` — que a `configuracao` copia da montagem do `armazenamento`, por quem espera antes de ler o seu ficheiro.

**4.2.8** **Uma medida usada em mais de um ficheiro é constante do `vocabulario.h`**, e as que dela dependem calculam-se a partir dela — nunca o mesmo número escrito à mão em dois sítios, nem num texto. Exemplos: `LARGURA_DA_HORA_LEGAL`, `LARGURA_ESCRITA_DA_DURACAO`, `LARGURA_DOS_TEMPOS_DO_LOG` → os buffers da linha de log e a coluna dos ":" da consola (a maior entre os nomes e os tempos dos logs, hoje 50). Um número que entra num texto vem de uma macro colada ao literal (molde `ROTAS_LOGS_MAXIMO_POR_PEDIDO` no `rotas.ino`).

### 4.3 Mostrar

**4.3.1** **Cada tarefa tem uma função de mostrar** (`xxxMostrar`, na `TAREFAS_A_MOSTRAR`): primeiro as grandezas, pela `mostrarCampo`, depois o diagnóstico, pelos `escrever*`. A rota `estados` serve tudo: `tarefa=nome`, `ver=tudo|api` (na série o omisso é `tudo`).

**4.3.2** **Grandeza** = o valor do mundo que alguém quer ver sozinho; o processo (janelas, contadores, o anel) é diagnóstico. Cada grandeza tem um `DescritorDeCampo` na tabela do dono: **chave** (sem acentos, ≤ 36, **única no produto** — é a identidade na API e no ecrã), **rótulo** (acentuado), marcas (API, ecrã), escala. Um rótulo pode depender do mundo; a chave nunca.

**4.3.3** **Só as grandezas do contador têm número** (endereço do registo; derivadas em `0xF000`). As outras conhecem-se só pela chave.

**4.3.4** **Lista do ecrã** = até 32 resumos FNV-1a de 32 bits das chaves (`resumoDaChave`, `_` lido como espaço), pela ordem do ecrã. Ninguém volta do resumo à chave: o ecrã e a página calculam o resumo das chaves que conhecem. **A página tem de calcular o mesmo FNV-1a.**

**4.3.5** **Ecrã em duas camadas:** as grandezas escolhidas (sem valor, vazias) e a **situação do produto**, lida dos estados por ordem de causa (rede → Base → contador → hora → ERSE → armazenamento), mostrando o primeiro problema. A gravação não é grandeza: entra só aqui e no diagnóstico.

### 4.4 Agregação e armazenamento

**4.4.1** As agregações só em RAM; `armazenamento` é o único que toca nos ficheiros. **Gravar é uma ordem, não um estado**: fila sem retorno de 128 lugares em PSRAM (uma hora), quem envia nunca bloqueia. Cheia, sai o **mais antigo** — é a `armazenamentoGravar` que o faz —, e diz-se nos logs só nas transições (224, 225).

**4.4.2** **Grava-se só o que a especificação define** (intervalos e totalizadores). Consumos V/C/P, custos e estimativas nunca se gravam: obtêm-se do gravado.

**4.4.3** **Duas agregações, divididas pelos ficheiros:** `agregacao_energia` (A+ e A− agregados → `energia`, baldes, anel, estimativa, reconstrução; igual em mono e tri) e `agregacao_eletrica` (V, S por fase, S agregado e P → `mono/tri-eletrico`, `mono/tri-extremos` e a potência mínima da noite, que não vai para a flash). Partilham `FaseDaAgregacao` e `EsperaDaAgregacao` (`tipos.h`); a fase e a espera publicadas são o que o ecrã diz enquanto não há valores.

**4.4.4** **Arranque da `agregacao_energia`:** espera por configuração, mundo, montagem da flash, hora, ERSE e leituras frescas do A+ (e do A− com exportação); reconstrói (`AGREGACAO_A_RECONSTRUIR`, logs 182 a 185) e só então entra em regime. Método em `reconstrucao_v1.md`; no código, tudo passa por **postes** (registo válido, leitura viva, ou a primeira leitura fresca depois de uma falta). **Em regime, quando falta a Base:** os quartos da falta ficam vazios; quando volta, a primeira leitura fresca é o poste final e a diferença exata reparte-se para trás. Com exportação, lacuna ou corte de um totalizador é dos dois. Um registo interpolado conta como medido e não se grava. Sem flash, entra em regime sem histórico.

**4.4.5** **Grandezas da `agregacao_energia`:** âmbito (`hoje`, `mes fatura`, `mes fatura estimativa`) + conta (`consumo`, `excedente`, `cancelado`) + parte (total, `V`, `FV`, `C`, `P`; **FV = C + P**), os indicadores (`hoje energia conhecida`, `hoje periodo certo`, `mes fatura energia conhecida`, `mes fatura periodo certo`, em décimas de %, mostrados com uma casa; o atraso normal da última leitura, até 60 s, conta como conhecido), `hoje saldo do quarto` e `hoje quarto em curso`. Estimativa e média pelo `reconstrucao_v1.md`. **O anel de quartos (772 casas de 32 B, `CasaDoAnel`, PSRAM) é interior da tarefa**: não é grandeza nem estado; quem quiser euros (`dinheiro`) lê as grandezas.

**4.4.6** **Registos da `agregacao_eletrica`** (uint16 big-endian, 0xFFFF = ausência; V em décimas, S em VA): `mono-eletrico` V, S; `mono-extremos` Vmin, Vmax, Smax; `tri-eletrico` V1 V2 V3 S1 S2 S3; `tri-extremos` Vmin1 Vmax1 Vmin2 Vmax2 Vmin3 Vmax3 Smax1 Smax2 Smax3 Smax agregado (o máximo das leituras da S agregada). Grandeza: `noite potencia minima`.

**4.4.7** Partições (16 MB): `app0`/`app1` 3 MB, dados ~9,9 MB com o rótulo `spiffs` (o rascunho saiu; a primeira vez com a tabela nova formata). Mono ~4,3 MB/ano; tri ~9,5 MB/ano. Os documentos ainda têm números antigos: vale este.

**4.4.8** **Gravação direta: um registo, um fecho.** Cada registo abre o ficheiro do mês, escreve e fecha; o fecho é o `sync`. Um corte deixa o ficheiro como no último fecho, inteiro: perde-se o registo em curso e a fila. **Não há cache nem rascunho**: o littlefs nunca reprograma — cada sessão de escrita apaga um bloco novo e copia para lá o último bloco incompleto (`lfs_ctz_extend`) —, e por isso juntar registos ou alinhar a 256 B não protege nada. Custa ~2000 apagamentos/dia no mono, mais ~140 do diretório.

**4.4.9** **Ficheiros de dados** (especificação, secção 8). Nome `/prefixo-AAAA-MM.bin`, **mês do UTC**. Cabeçalho de 20 B, big-endian: assinatura `0x4D58` ("MX") 2 B · versão do formato `1` 1 B · tipo = número da `FamiliaDeRegisto` 1 B (não se renumera) · t0 = início do mês em UTC 4 B · intervalo em s 2 B · tamanho do registo 1 B · reserva 9 B a zero. Conferem-se os 11 B antes da reserva; um que não bata vai para `….bin.quarentena` e começa-se outro. `offset = 20 + posição × tamanho`.
- **0xFF escreve-se à mão**: escrever para lá do fim enche com **zeros**. Os buracos (incluindo um mês criado a meio) enchem-se até à posição antes do registo.
- Escrita numa posição já escrita (recuo do relógio): aceita, por cima.
- Rotativos: ao nascer o mês de uma família, sai o de há 12 meses. `energia`: só abaixo da reserva, o mais antigo; sem energia para apagar, o rotativo mais antigo. O mês mais recente de cada família nunca sai.
- Gravação de ficheiro pequeno: `nome.tmp` e troca no fim, **sem apagar o antigo antes** (o `rename` do littlefs substitui o destino de forma atómica).

**4.4.10** **A reserva de espaço livre é ESSENCIAL** — a rotação nunca a deixa perder, e segura duas coisas que, perdidas, partem o produto:
- **Vida útil:** o littlefs reparte o desgaste pelos blocos livres; com 512 (2 MB) dá ≥ 35 anos no pior caso aos 100 000 ciclos da ficha do módulo.
- **Superbloco:** o diretório raiz começa nos blocos 0 e 1, que não mudam de sítio. Ao fim de `BLOCK_CYCLES` (512) compactações o littlefs expande-o para um par novo, **só com mais de 1/8 livre** (`lfs_dir_splittingcompact`). Sem expansão, os blocos 0 e 1 gastam-se e o sistema de ficheiros deixa de montar. Os outros pares de metadados mudam de sítio a cada 513 compactações (~4 dias) e espalham-se pela flash.
- **Regra, no `armazenamento.ino`:** reserva = **1/6 da partição** (`ARMAZENAMENTO_DIVISOR_DA_RESERVA = 6`), com **chão de 2 MB** (`ARMAZENAMENTO_RESERVA_MINIMA_EM_BYTES`), calculada do tamanho medido. Um `static_assert` impede o divisor de chegar a 8. Flash de 16 MB (dados ~9,9 MB): vale o chão, 2 MB (20 %). Flash de 32 MB (dados ~26 MB): vale a fração, ~4,3 MB.

**4.4.11** **Logs persistentes** (formato e regras no `logs.ino`). O anel em RAM continua a ser onde se junta; dele passa aos ficheiros `/logs-NNNNNN.bin`, pelas funções do `armazenamento` (3.2).
- **16 ficheiros de 16 KB (256 KB)**, rotação **só por tamanho**: ao nascer o 17.º sai o mais antigo. Orçamento fixo, fora da reserva; a `armazenamentoRodarPorEspaco` nunca os toca. Nem por dia (sem hora não há dia) nem por sessão (num ciclo de reinícios perdia-se a sessão onde tudo começou).
- **Sessão** = número do arranque, a do último registo gravado + 1, lida na montagem; vai em cada registo (`MensagemDeLog.sessao`) e **não se mostra**: a mudança vê-se pelos milissegundos e pela linha `arranque`.
- **Gravação em lote**, um acrescento por vez. `FALHA` e `EVENTO` (`LOG_EVENTO` = 4, factos da instalação) gravam logo, ao fim da rajada ou de 1 s, nunca a menos de 1 s do imediato anterior; uma repetição colapsada não pede imediato. O resto, de 5 em 5 min, e logo que a `reiniciar` anuncia. Gravação falhada espera pela cadência normal e abre ficheiro novo.
- **Repetições:** a entrada gravada que ganhe repetições volta a acrescentar-se com a marca de atualização; quem lê de trás para a frente salta a anterior a uma marcada.
- **Antes da montagem** fica no anel; o que sair dele antes de chegar à flash conta-se (283). Sem flash, só anel.
- **Rota `logs`:** sem parâmetros, a sessão atual, até 300; `desde` e `quantos` (1 a 300, 0 = a mais recente, contados depois da fusão) vão para trás pelas sessões; `nivel` só esconde — o `quantos` conta as percorridas. Da mais recente para trás. Série: pares alinhados; HTTP: ficheiro `logs.txt`, o mesmo texto. Os `.bin` crus descarregam-se pela `descarregar`.
- **Datas em hora legal com o desvio** (`2026-10-25T01:30:00+01:00`), pela `relogioFormatarIsoLegal`; sem região ainda conhecida, UTC com `Z`. Guarda-se sempre o UTC.
- Logs da `logs`: 280 ficheiro criado, 281 apagado, 282 gravação falhou (`AVISO`, para não pedir imediato), 283 não gravados.

**4.4.12** **Códigos de log em blocos de vinte, um por assunto** (`vocabulario.h`): 1 arranque, 20 configuração, 40 rede, 60 Base, 80 mundo, 100 ERSE, 120 hora, 140 tramas, 160 lista e `/api/data`, 180 `agregacao_energia`, 200 `agregacao_eletrica`, 220 ficheiros de dados, 240 reinícios, 260 OTA, 280 logs; `LIMITE_DOS_CODIGOS_DE_LOG` = 320 deixa um bloco livre. Código novo entra no bloco do assunto. Os números ficam gravados nos ficheiros dos logs: **com produtos em campo não se renumeram**.

---

## 5. Pendências

### Código

**5.1** **Documentos com o rascunho**: a especificação (secções 3, 4, 5, 7.3, 14) e provavelmente a arquitetura assentam no rascunho, que saiu (4.4.8). Corrigir numa conversa própria; até lá vale o esquema. A revisão da premissa discute-se à parte.

**5.2** **Depois de os logs persistentes (4.4.11) correrem em bancada:** tirar a linha de log que a `reiniciar` guarda na RTC (`PedidoDeReinicio.codigoDoLog/valorDoLog`, `pedirReinicioComLog`) e o `LOG_REINICIO_ANTERIOR_PEDIDO`.

**5.3** **Servidor web** na `ligacao_local` (no ar, 4.1.4). Falta:
- a **função `grandeza` do escritor de JSON** — sem ela a API não tem grandezas. Forma proposta: `chave → {valor, unidade, utc}`, valor na unidade real, `utc` em ISO, `null` quando vazio; o rótulo vai com o `esquema`;
- POST com o corpo aos pedaços (`configurar`, `ota`, `/ficheiro`);
- o tamanho anunciado guarda-se e não se envia: os pedaços não o admitem à cabeça. Para a página mostrar progresso, a `ligacao_local` passa a escrever os cabeçalhos à mão com `Content-Length` e a enviar sem pedaços; rotas e `tipos.h` não mudam;
- a página (rota `/`, comprimida) vai precisar de ser mostrada e não guardada — `inline` em vez de `attachment` — e do `Content-Encoding: gzip`. A tabela de extensões (4.1.4) já existe: decidir com a página se a porta os tira também dela (`.html.gz`) ou se a `anunciarFicheiro` ganha um parâmetro;
- se a página precisar, atender em paralelo; os buffers estáticos passam a ser por pedido;
- a tarefa `ligacao_local` só vigia e tem os 8 KB da `PILHA_DAS_PORTAS`: separar no `vocabulario.h` a pilha do servidor da da tarefa;
- `configurar`, `repor`, `base` e `reiniciar` respondem por GET a quem estiver na rede local até a autenticação estar decidida;
- `.txt` → `text/plain` na tabela de extensões: hoje o `logs.txt` sai como binário genérico, o que chega para o guardar; a linha só serve para o browser o mostrar.

**5.4** Tradutores por escrever: `ota` (260–262).

**5.5** `rotaProxyDaBase` é instrumento de bancada; o proxy a sério devolve bytes crus.

**5.6** `rede`: com caminho pela STA, a primeira volta da descoberta acaba antes de a STA ligar e sai `AVISO base nao encontrada` em todos os arranques. Só avisar se a STA já estava ligada no início da volta, ou baixar a DETALHE.

**5.14** **A `ligacao_local` vai enviar dados para gravar** (substituir ficheiro, rota `/ficheiro`). Desenhar com as duas tarefas juntas.

**5.15** **Anel de 10 s / 48 h** (especificação, secção 3): se tiver de sobreviver ao reinício, vai para ficheiros diários em append, os dois ou três mais recentes, `sync` ao minuto — nunca um ficheiro pré-alocado reescrito no sítio. Decidir com o 5.9; servem-lhe a `armazenamentoAcrescentarAoFicheiro` e a `armazenamentoProcurarNumerados`, como aos logs.

**5.16** **Sobrecarga na `agregacao_eletrica`**, registada no nível `EVENTO` (4.4.11): os extremos fecham aos 5 min e um corte do contador apagava a janela; o log grava logo e fica. Limites: S agregada acima da potência contratada; no trifásico, S de uma fase acima da contratada / 3. Só nas transições, com histerese: ao passar, valor = VA lido e a fase; ao voltar abaixo, o máximo do episódio — se o corte vier antes, a volta não aparece, e isso diz que acabou desligado. Códigos novos no `vocabulario.h`. Confirmar em ensaio se a cadência de leitura da S apanha o episódio antes do corte. Fazer com os máximos (5.8).

### Decisões de produto

**5.7** Emparelhamento Mostrador–Base com mais de uma Base na rede; rota de identidade na Base. Mexe nos dois firmwares.

**5.8** **Máximos de V e S na `agregacao_eletrica`:** a máxima dos últimos 5 min rolantes (anel em RAM das leituras) e a do mês (leituras mais os extremos lidos no arranque pela `armazenamentoLerRegistos`). Por decidir: que mês — o da fatura, o legal ou o UTC.

**5.9** Por definir: password do AP no fabrico; URLs da OTA e do relay; critério de "versão boa"; pino e polaridade do botão (está a `-1`); anel de 10 s e rota `grafico`; tolerância de 60 s do limite de 5 min como parâmetro.

**5.10** **Trifásico:** o `energia`, o `tri-eletrico` e o `tri-extremos` já se gravam (4.4.6). Falta o `tri-energia` (A+ e A− por fase, 24 B, 5 min, 12 meses; diagnóstico de equilíbrio), que é da `agregacao_energia`; o método de reconstrução vale fase a fase, mas para já aplica-se só aos totais. A distribuição de potência por fase vai para uma tarefa nova, a partir dos ficheiros.

### Ensaios

**5.11**
- **Mudança de hora a 28/03/2027, 01:00 UTC (inverno → verão)**, a verificar: sem `verao diverge da regra` nem `hora saltou`; um `EVENTO hora legal mudou` com `passou a UTC+01:00`; a `hora legal` passa a `+01:00`; o dia tem 92 quartos (`segundos conhecidos` a caminho de 82800); uma lacuna da Base pelo meio da mudança reparte-se como as outras.
- `codec_mundo`: primárias contra o visor; Base desligada → vazias aos ~30 s, com `valor expirou` / `valor voltou`.
- `relogio`: Base desligada → confirmação cai aos ~180 s e a hora continua.
- `erse`: opção bi; dias seguidos sem `contador diverge da erse`.
- `agregacao_energia`: `bruto confere` e consumos contra o visor ao fim de um dia; reinício e comparação com o script do PC (`reconstrucao_v1.md`, 1.3); Base desligada 45 min (hoje fica no medido, a energia conhecida desce e, ao voltar, a lacuna reparte-se e volta a 100 %); `estados` durante a reconstrução (fase, progresso, logs 182 a 185); estimativa sem 7 dias completos (vazia).
- `agregacao_eletrica`: médias e extremos contra o visor; a noite; trifásico com hardware.
- `armazenamento`: ficheiros a nascer e a crescer pelo `estados`; corte de energia a meio da gravação; mês criado a meio (0xFF desde o dia 1); recuo do relógio; reserva com uma partição pequena.
- `ligacao_local`: o descarregamento já correu e o script leu o ficheiro. Falta: o nome no browser; cada família; o mês corrente enquanto grava; cliente que pára a meio (o servidor volta aos 10 s); `configuracao.json` recusado com 403; pilha da `httpd` pelo `estados`; `/api/erse` gravado como `erse-<versão>.json` e servido como `application/json`; pela consola, `erse` igual ao de antes.
- `logs`: reinício pela consola e depois `logs desde=0 quantos=50` com o fim da sessão anterior; corte de energia (fica até à última `FALHA` ou à última gravação de 5 min); a sessão a subir; 16 ficheiros e a rotação (o 281 no log); `logs.txt` pelo browser (`/api/logs`); datas em hora legal, e em UTC com `Z` antes de a região se saber; `logs-NNNNNN.bin` pela `descarregar`; pilha da `logs` pelo `estados`.
- `BASE_PELO_AP` nunca correu.
- Precisam de hardware: trifásico, HAN V0, `−A` sem exportação.
- Pilhas: reavaliar pelo `estados` depois dos casos pesados (OTA, servidor web, túnel, gravação).

---

## 6. Ordem de trabalho

**6.1** Fatias verticais, cada uma a acabar em algo que se veja:
1. Ensaios dos logs persistentes e da reconstrução e das lacunas em regime (5.11), com o script do PC a refazer as mesmas contas.
2. `dinheiro`: euros sobre as grandezas da `agregacao_energia`, estimativa incluída, e comparação de tarifários.
3. Máximos de V e S na `agregacao_eletrica` (5.8), com a sobrecarga (5.16).
4. `tri-energia` (5.10).

Depois: o resto do servidor web (5.3) e a página — com ela a rota `/api/ler`, desenhada pelo que os gráficos pedirem —, `ecra`, `ota`, `ligacao_remota`.

---

## 7. Regras das conversas

**7.1** Uma conversa, uma tarefa. **Anexar sempre:** este esquema, o `.ino` da tarefa, `tipos.h`, `vocabulario.h`. Mais: `rotas.ino` se mexer em rotas; os leitores (3.2) se mudar a forma de um estado; os documentos da tarefa (1.2) — `reconstrucao_v1.md` para a `agregacao_energia`; para o `ecra` e a página, `configuracao.ino` e `consola.ino` (molde de escritor com `grandeza`).

**7.2** Não se altera código sem autorização; não se adivinha, pergunta-se.

**7.3** Trabalho grande vai em lotes de 4 ficheiros: gera-se, apresenta-se, espera-se autorização.

**7.4** **Não se acrescentam funções ao `.ino` de uma tarefa em que ainda não se começou a trabalhar.** O que ela vier a precisar regista-se aqui, no `tipos.h` ou no `vocabulario.h`, para se saber mais tarde o que usar.
