# Mostrador — arquitetura de tarefas, dados e canais

Descreve o projeto tal como está e diz como se integra nele uma tarefa nova. É o documento a trazer para cada conversa em que se acrescente uma tarefa.

## 1. Objetivo

1.1. Organizar o firmware em tarefas tendencialmente independentes, cada uma com um objetivo próprio.

1.2. Declarar cada dado uma única vez. A partir dessa declaração gera-se tudo o resto: o campo no estado, a exposição pelos canais, a escrita, a validação e a persistência.

1.3. Poder acrescentar propriedades aos dados sem mexer nas declarações já existentes.

1.4. Minimizar o contexto necessário para trabalhar numa tarefa. Devem bastar a infraestrutura comum, a própria tarefa e os `.h` das tarefas de onde ela lê ou que ela chama.

## 2. Situação do projeto

2.1. É o Mostrador do Contador Inteligente: ESP32-S3, Arduino IDE, pacote ESP32 da Espressif 3.3.11, compilado em C++20 (`-std=gnu++2a`). Usa a biblioteca ArduinoJson 7.

2.2. É um projeto novo, começado de raiz. Tem treze tarefas completas, a rede, a base, a sondagem_mundo, o codec_mundo, a relogio, a erse, o sistema, a agregacao_energia, o armazenamento, a logs, a agregacao_eletrica, a ligacao_local e a ota, a ligacao_remota feita do lado do Mostrador, à espera do servidor (ponto 27), e o ecra na primeira fase: o painel, a hora e o brilho (ponto 28). As outras entram uma a uma, a partir dos `.ino` do projeto antigo, que servem só de fonte para portar.

2.3. O projeto está em desenvolvimento. Nada está em campo: os números dos dados, os ficheiros e os formatos podem mudar à vontade. Passam a ser contrato quando houver produto em casa de clientes.

2.4. Validado em bancada: os comandos `estados rede`, `estados base`, `estados sondagem_mundo`, `estados codec_mundo`, `estados relogio` (com `tempo=idade|instante|iso` nos nascimentos), `estados erse`, `estados sistema` (com o reinício pedido e o não anunciado), `estados agregacao_energia` (com `ocultar=1` e `grupo=`), `estados armazenamento` (o primeiro registo gravado, o ficheiro do mês criado e enchido a 0xFF até à posição, e a reconstrução da agregacao_energia a ler-o depois de um reinício, que saiu na espera mínima com a fila vazia), `estados logs` (a gravação no arranque, o histórico a atravessar sessões, e a gravação antes de um reinício pedido), `estados agregacao_eletrica` (num monofásico: os minutos e os extremos gravados nos ficheiros novos, os intervalos abertos, os indicadores de hoje e dos 30 dias com a origem medida e, depois de um reinício, reconstruída, os nascimentos dos extremos e da potência mínima na hora ISO, a potência mínima medida e reconstruída (adaptada), o último minuto antes do arranque, e o minuto a meio gravado antes de um reinício pedido, que saiu na espera mínima; a reconstrução dos 30 dias em 0,9 s, com dois dias de registos), os comandos `anel` e `ficheiros` e `logs` na consola, e a gravação da `regiao`, do `diaDeFaturacao` e das horas da potência mínima, com o reinício. A ligacao_local (`estados ligacao_local`, e as rotas por `curl` a partir do PC, pela rede de casa: a lista, os estados nas duas formas com a ofuscação, o ISO e os inexistentes, a configuração lida, gravada e reposta com o reinício, a reposição pelo `/api/repor` (a configuração de fábrica no arranque, e as credenciais e os parâmetros repostos a partir do ficheiro descarregado), os logs em JSON e em texto, a tabela da ERSE, os ficheiros, o descarregamento com o `Content-Length` e o da configuração ofuscado, a leitura dos registos, o acesso à Base, e os erros 400, 403, 404 e 405), e os comandos `base` e `ficheiros` na consola. E o `.existeSe` (6.2.19), num monofásico com exportação e V1: o `ocultar=1` do codec_mundo, da agregacao_eletrica e da agregacao_energia esconde as mesmas linhas que as marcações à mão que ele substituiu (26, 62 e 164 linhas à vista). E a ota (`estados ota`, 26.7): o manifesto por HTTPS, os carregamentos recusados pelo nome e pelo conteúdo, um carregamento instalado e confirmado com a Base, e o regresso à versão anterior por um reinício antes da confirmação, com a falha contada; e, pela internet, a descarga, a instalação forçada e a da hora marcada, o primeiro quarto válido e o reinício pedido durante a confirmação, nos dois ramos.

## 3. Termos

3.1. **Tarefa**: tarefa FreeRTOS com um objetivo próprio (por exemplo, a `rede`, que liga ao Wi-Fi). É a **dona** dos seus dados.

3.2. **Dado**: valor que pertence a uma tarefa e pode interessar fora dela: a outras tarefas, a um canal ou a um ficheiro. As variáveis locais e o trabalho interno da tarefa (buffers, contadores de uso próprio) não são dados.

3.3. **Número**: identidade de um dado. É único em todo o projeto. Tudo o que identifica um dado fora do firmware usa o número: a API, os ficheiros e a configuração dos ecrãs.

3.4. **Nome**: identificador técnico de um dado, sem acentos nem espaços. É também o nome do campo em C++. Pode repetir-se entre tarefas, mas não dentro da mesma tarefa. **Tem de ser o mais explícito possível**: percebe-se sem ler o código nem o rótulo (`sinalDaSta`, e não `rssi`; `codigoDoUltimoPedido`, e não `ultimoCodigo`).

3.5. **Rótulo**: o nome legível, com acentos e espaços, para a página e o ecrã. Por omissão é igual ao nome.

3.6. **Estado**: estrutura com todos os dados de uma tarefa (por exemplo, `EstadoRede`). Tudo o que a tarefa publica está lá.

3.7. **Lista de dados**: ficheiro `<tarefa>_dados.h`, com uma linha `DADO(...)` por dado e uma `OPCOES_LISTA(...)` por lista de opções. É o **único** sítio onde um dado é declarado.

3.8. **X-macro**: técnica em que o mesmo ficheiro de lista é incluído várias vezes, com a macro `DADO` definida de cada vez de forma diferente. Cada inclusão gera uma coisa: o campo na estrutura, a linha na tabela, a verificação de números.

3.9. **Ficheiros de geração**: `gerar_estado.h` e `gerar_tabela.h`. Contêm as definições das macros para cada inclusão. São escritos uma só vez, para todas as tarefas.

3.10. **Tabela descritiva**: array constante, gerado a partir da lista, com uma linha por dado: número, nome, tipo, posição no estado e propriedades. Fica em flash.

3.11. **Propriedades**: características de um dado, escritas **pelo nome** e só quando diferem do valor por omissão (por exemplo, `.unidade = "dBm"`).

3.12. **Canal**: via por onde um dado pode ser lido ou escrito.

| N.º | Canal | Por onde |
|---|---|---|
| 3.12.1 | `SERIE` | a consola |
| 3.12.2 | `API_LOCAL` | a ligacao_local (rede do cliente ou AP) |
| 3.12.3 | `API_EXTERNA` | a ligacao_remota (o túnel) |
| 3.12.4 | `CFG_LOCAL` | a página de configuração, localmente |
| 3.12.5 | `CFG_REMOTA` | a página de configuração, pelo túnel |
| 3.12.6 | `ECRA` | o ecrã; só leitura |
| 3.12.7 | `INTERNO` | nenhuma porta: a própria dona a gravar um parâmetro que ela gera (a `chaveDoTunel`, 18001); só faz sentido na `.escrita` |

3.13. **Parâmetro**: dado que se guarda em ficheiro, ou seja, com a propriedade `.ficheiro`. Não é um grupo nem um tipo à parte.

3.14. **Opção**: dado cujo tipo é um enum, declarado com a sua lista de valores, cada um com um texto técnico e um rótulo.

3.15. **Restrição**: a validação de um valor na escrita e na leitura dos ficheiros (por exemplo, um intervalo numérico ou um comprimento de texto).

3.16. **Fotografia**: cópia completa do estado de uma tarefa, tirada debaixo da tranca dela. Nunca apanha um estado a meio de uma atualização.

3.17. **Leitura parcial**: cópia, debaixo de uma só tranca, de um dado ou de um conjunto de dados de uma tarefa, sem copiar o estado inteiro.

3.18. **Sem valor**: um dado que neste momento não tem valor. Qualquer dado pode estar sem valor, e não se declara nada para isso (ponto 6.6). Zero, um texto vazio ou uma opção são valores, e nunca querem dizer ausência.
- 3.18.1. **Não existe no contador**: um dado que o contador em vigor não tem (por exemplo, a tensão da fase 2 num monofásico). Não é ausência de valor: é uma linha que não se aplica. A linha diz em que mundos existe (`.existeSe`, 6.2.19), e a dona marca-o (`naoExisteNoContador`) quando o mundo fica apurado. Mostra-se na mesma, e esconde-o quem pede (`ocultar=1` na consola).

3.19. **Instante**: um `agoraEmMs()`, guardado num `int64_t`. É sempre no relógio interno do Mostrador, e pode ser negativo (uma leitura de antes do arranque); a tarefa relogio converte-o em hora UTC/ISO.
- 3.19.1. **Dado de tempo**: um dado cujo valor é tempo — um instante (de uma coisa que já aconteceu, ou marcada para depois), um UTC, ou uma duração. A propriedade `.tempo` diz como se mostra (6.2.9).
- 3.19.2. **Nascimento**: o instante, no relógio interno, em que o valor de um dado foi obtido. Guarda-se dentro do próprio dado, e só nos dados que o declaram (`.nascimento = true`, 6.2.15). Só o declara um dado cujo nascimento nenhum outro dado da tarefa diga: na prática, as grandezas do contador, que a Base leu cada uma no seu instante (15.2).
- 3.19.3. A **idade** é `agora − instante`, calculada na hora em que se mostra: "há x" se já passou, "daqui a x" se ainda não chegou. Não se guarda.
- 3.19.4. **Os nomes dizem a escala**: um instante do relógio interno acaba em `EmMs`; um valor em UTC (segundos desde 1970) acaba em `EmUtc`; uma duração em milissegundos acaba em `Ms` (`cadenciaMs`, `duracaoDoUltimoPedidoMs`).

3.20. **Dado composto**: um conjunto de dados com a mesma forma, repetido (os baldes da agregacao_energia: âmbito × série × conta × casa). Não é um tipo novo: declara-se por macros na lista da dona, que se expandem em linhas `DADO` comuns, com nomes colados (`faturaCicloSemanalExcedentePontaL2`) e números por uma fórmula do `vocabulario.h` (`numeroDaEnergia`). Cada linha passa pelas verificações de todas.

3.21. **Contrato**: o `<tarefa>.h` de uma tarefa. Diz o que as outras podem usar dela: os tipos, as funções e, se a tarefa tiver dados, o estado.

3.22. **Implementação mínima**: um `<tarefa>.cpp` que cumpre o contrato de uma tarefa que ainda não entrou no projeto, só com o necessário para as outras funcionarem. Quando a tarefa entra, substitui-se o `.cpp` e o `.h` fica. Hoje não há nenhuma: a última foi a logs.

3.23. **Módulos genéricos**: código escrito uma só vez, que trabalha só sobre as tabelas descritivas e não conhece tarefa nenhuma: `registo`, `valores`, `escrita`, `modbus`, a consola e a persistência na configuracao.

## 4. Regras

4.1. Um dado declara-se uma única vez, na lista da tarefa dona.

4.2. Só a tarefa dona escreve nos seus dados. Qualquer outra tarefa pode ler qualquer dado, por fotografia ou por leitura parcial. A única fronteira é **quem escreve**.

4.3. **As propriedades mandam sempre.** Nenhum canal, modo ou comando mostra ou altera um dado fora do que as propriedades `.leitura`, `.escrita` e `.ofuscar` da sua linha permitem.

4.4. Fora do firmware, um dado é sempre identificado pelo número.

4.5. Mudar onde um dado aparece, por onde se altera, se sai ofuscado ou onde se guarda é editar a linha desse dado, e mais nada.

4.6. Uma constante usada em mais de um ficheiro vive nos ficheiros comuns (`vocabulario.h` ou `comum.h`), e tudo o que dela depende deriva dela, incluindo números dentro de textos. Nunca o mesmo valor escrito à mão em dois sítios.

4.7. **Tudo o que uma tarefa publica está no estado e tem linha.** Nada se calcula na hora de mostrar.
- 4.7.1. Formatar não é calcular. Escrever 2301 como "230.1 V", um enum pelo rótulo ou uma lista de bytes em hexadecimal faz-se ao mostrar, a partir das propriedades da linha.
- 4.7.2. Calcular um valor novo faz-se na tarefa, e o resultado é um dado do estado.
- 4.7.3. Cada coisa é o seu dado. Não há um dado que muda de significado conforme outro (por exemplo, o sinal da STA e o sinal da Base no AP são dois dados).

4.8. O que uma tarefa expõe às outras está no `.h` dela. Não se lê o `.cpp` de outra tarefa para saber como a usar.

4.9. Todo o tempo é `int64_t`, obtido do `agoraEmMs()`, com constantes de tempo com o sufixo `LL`. O tempo partilhado fora de um `Estado<T>` lê-se e escreve-se debaixo de um spinlock.

4.10. Os valores numéricos guardam-se como inteiros escalados, não como `float` (por exemplo, décimas de volt).

## 5. Ficheiros

```
mostrador/
├── mostrador.ino          ← só arranque: a tabela dos Iniciar()
├── comum.h                ← infraestrutura partilhada
├── vocabulario.h          ← nomes e números partilhados
├── gerar_estado.h         ← gera os enums das opções e a estrutura de estado
├── gerar_tabela.h         ← gera as listas de opções, a tabela, o estado e o registo
├── dados.h                ← agregador: inclui todas as listas de dados
├── verificacao.cpp        ← números repetidos não compilam
├── registo.h / .cpp       ← o registo das tabelas, a procura, a leitura parcial
├── valores.h / .cpp       ← validar, ler e escrever em texto e JSON, formatar
├── escrita.h / .cpp       ← o percurso de uma escrita, igual em todos os canais
├── consola.h / .cpp       ← a porta série
├── configuracao.h / .cpp  ← a persistência dos parâmetros e as reposições
├── rede.h / rede.cpp / rede_dados.h
├── base.h / base.cpp / base_dados.h
├── sondagem_mundo.h / sondagem_mundo.cpp / sondagem_mundo_dados.h
├── codec_mundo.h / codec_mundo.cpp / codec_mundo_dados.h
├── relogio.h / relogio.cpp / relogio_dados.h   ← a hora, e todas as conversões de horas
├── erse.h / erse.cpp / erse_dados.h            ← os períodos horários da ERSE
├── sistema.h / sistema.cpp / sistema_dados.h   ← o reinício, os arranques e a memória
├── agregacao_energia.h / .cpp / _dados.h        ← a energia por quarto, nos baldes e no anel
├── motor_de_energia.h / .cpp                    ← o método da energia, puro (sem Arduino)
├── agregacao_eletrica.h / .cpp / _dados.h       ← a tensão e a aparente, os indicadores e o ICP
├── motor_eletrico.h / .cpp                      ← o método elétrico e a curva do ICP, puro
├── armazenamento.h / .cpp / _dados.h            ← a flash: a montagem, os ficheiros e os registos
├── logs.h / logs.cpp / logs_dados.h            ← o registo de eventos: a fila, o anel e os ficheiros
├── ligacao_local.h / .cpp / _dados.h            ← o servidor HTTP local: a porta das rotas
├── ota.h / ota.cpp / ota_dados.h               ← as atualizações do firmware e as partições de aplicação
├── ligacao_remota.h / .cpp / _dados.h           ← o túnel para o servidor: a porta remota das rotas
├── ecra.h / ecra.cpp / ecra_dados.h            ← a apresentação local, no ecrã redondo
├── rotas.h / rotas.cpp    ← o registo das rotas, a resposta aos pedaços e o JSON em fluxo
├── publicador.h / .cpp    ← os dados em JSON pelas rotas: /api/estados e /api/configuracao
├── tabela_erse.h          ← a tabela da ERSE do código, em JSON
├── opcoes_partilhadas.h   ← as listas de opções que servem mais de uma tarefa
└── modbus.h               ← as tramas Modbus do contador, validadas
```

5.1. **`mostrador.ino`**: tem uma tabela com o `<tarefa>Iniciar()` de cada tarefa e o `setup()` que a percorre. O `loop()` apaga a própria tarefa, porque já não tem trabalho, e devolve a pilha (19.6.4). A ordem da tabela:
- 5.1.1. os logs primeiro, para as primeiras mensagens terem para onde ir;
- 5.1.2. a configuracao antes do armazenamento, porque é ela que colhe a marca da reposição, e a tarefa do armazenamento precisa dela para saber se formata;
- 5.1.3. o resto é indiferente.

5.2. **`comum.h`**: `agoraEmMs()`, `Estado<T>`, `CaixaDePedidos`, os âmbitos de reposição e a infraestrutura dos dados (o `Dado`, canais, tipos, opções, restrições, propriedades, a linha da tabela, a verificação da tabela e o registo). O que só uma tarefa usa vive no `.h` dessa tarefa.

5.3. **`vocabulario.h`**: folha, sem incluir nada. Só nomes e números: a versão do firmware, as pilhas, prioridades e núcleos, os blocos de números, os códigos de log com os seus nomes, os nomes dos ficheiros e as medidas de apresentação.

5.4. **`gerar_estado.h` e `gerar_tabela.h`**: não levam `#pragma once`, porque são incluídos uma vez por tarefa. Cada um verifica que as macros de que precisa estão definidas, e deixa-as por definir no fim.

5.5. **`dados.h`**: só um `#include` por lista de dados. Usado pelo `verificacao.cpp`.

5.6. **`<tarefa>.h`**: o contrato. Define `LISTA_DADOS` e `ESTADO`, inclui o `gerar_estado.h`, e declara as funções que a tarefa expõe: o `<tarefa>Iniciar()`, a fotografia (`<tarefa>Ler`), a leitura parcial (`<tarefa>Consultar`) e as funções assíncronas que tenha.

5.7. **`<tarefa>.cpp`**: define `LISTA_DADOS`, `ESTADO`, `NOME_DA_TAREFA` e `BLOCO_DA_TAREFA`, inclui o `gerar_tabela.h`, e tem o ciclo da tarefa. Tudo o que é interno leva `static`.

5.8. **`<tarefa>_dados.h`**: a lista. Não leva `#pragma once`.

5.9. Notas sobre o Arduino IDE:
- 5.9.1. Só o `mostrador.ino` é `.ino`. As tarefas são `.cpp`, compiladas separadamente: o `static` é mesmo privado, e a ordem dos ficheiros não importa.
- 5.9.2. Num `.cpp` não há protótipos automáticos: tudo o que outra tarefa chama tem de estar declarado no `.h` dela.
- 5.9.3. Os `.cpp` da pasta do sketch são compilados. A única subpasta que o IDE compila é `src/`.
- 5.9.4. Todos os ficheiros começam por incluir o `comum.h`, direta ou indiretamente: é ele que define o `ARDUINOJSON_USE_LONG_LONG` antes de a biblioteca entrar.

## 6. A linha `DADO`

6.1. **Colunas fixas**, sempre presentes e por esta ordem:

| N.º | Coluna | Significado |
|---|---|---|
| 6.1.1 | tipo | `bool`; um inteiro com ou sem sinal, de 8 a 64 bits (o tempo é sempre `int64_t`); `Texto`; ou um enum de `OPCOES_LISTA` |
| 6.1.2 | nome | nome técnico e nome do campo em C++ |
| 6.1.3 | número | `BLOCO_DA_<TAREFA> + n` (ponto 7); as primárias do codec_mundo usam o registo, `REGISTO_*` |
| 6.1.4 | elementos | `1` = um valor; `N` = lista de N valores; num `Texto`, o tamanho máximo em bytes |
| 6.1.5 | valor inicial | valor no arranque, que é também o valor de fábrica. Numa lista aplica-se a todos os elementos; numa opção escreve-se o nome do enum. `SEM_VALOR` faz o dado arrancar sem valor; um dado guardado em ficheiro tem sempre valor inicial |

6.2. **Propriedades por nome**, opcionais. Escrevem-se **pela ordem desta tabela** (é uma regra da linguagem) e só quando diferem do valor por omissão:

| N.º | Propriedade | Por omissão | Significado |
|---|---|---|---|
| 6.2.1 | `.rotulo` | o nome | nome legível, com acentos |
| 6.2.2 | `.unidade` | `""` | texto escrito depois do valor (`"dBm"`, `"kWh"`) |
| 6.2.3 | `.decimais` | `0` | casas decimais de um inteiro escalado |
| 6.2.4 | `.restricao` | sem restrição | validação na escrita (ponto 6.4) |
| 6.2.5 | `.leitura` | `0` | canais onde o dado aparece, combinados com `\|` |
| 6.2.6 | `.escrita` | `0` | canais por onde o dado pode ser alterado (`ECRA` não se aplica) |
| 6.2.7 | `.ficheiro` | `FICHEIRO_NENHUM` | ficheiro onde o dado se guarda; hoje há só `FICHEIRO_CONFIGURACAO` |
| 6.2.8 | `.grupo` | `""` | o assunto do dado: a secção na consola e na página |
| 6.2.9 | `.tempo` | `TEMPO_NENHUM` | só nos dados de tempo (3.19.1): como o valor se mostra. `TEMPO_IDADE`, um instante pela idade ("há x", ou "daqui a x" se ainda não chegou); `TEMPO_ISO`, um instante na hora legal ISO (`2026-10-30T19:03:35+00:00`), e sem hora legal como a idade; `TEMPO_ISO_DE_UTC`, um valor já em UTC na hora legal ISO, e sem região em UTC com `Z`; `TEMPO_DURACAO`, uma duração em ms (`+0000:00:00:05.000`), sem unidade |
| 6.2.10 | `.derivado` | `false` | valor inicial vazio quer dizer "a dona calcula-o no arranque" |
| 6.2.11 | `.ambito` | `REPOR_CONFIGURACAO` | o âmbito de reposição mais estreito que repõe este dado (ponto 12.6) |
| 6.2.12 | `.ajuda` | `""` | texto de ajuda na página |
| 6.2.13 | `.hexadecimal` | `HEXADECIMAL_NAO` | mostra um inteiro em hexadecimal, em maiúsculas: `HEXADECIMAL_SEPARADO`, os elementos de uma lista separados por `:` (um BSSID, `64:66:24:56:E2:C9`); `HEXADECIMAL_JUNTO`, `0x` e os elementos colados (`0x1332`, ou os doze bytes do relógio do contador) |
| 6.2.14 | `.ofuscar` | `0` | canais onde o dado aparece ofuscado; tem de estar contido na `.leitura` (ponto 10.3) |
| 6.2.15 | `.nascimento` | `false` | o dado guarda o seu nascimento (3.19.2), que se escreve com o valor: `d.tensaoL1.definir(2301, nascimento)`. Na consola sai à frente do valor, pela idade |
| 6.2.16 | `.nascimentoComo` | `TEMPO_IDADE` | como o nascimento se mostra, numa linha com `.nascimento`: pela idade, que diz se o valor está vivo, ou `TEMPO_ISO`, na hora legal, que diz quando aconteceu (um extremo, uma mínima do dia). Na consola, o `tempo=` manda sobre todas as linhas (10.1.6) |
| 6.2.17 | `.existeSe` | `INDEPENDENTE` | em que mundos o dado existe, pelos eixos do retrato da sondagem_mundo (6.2.19) |

6.2.18. **Que forma de `.tempo`**: um acontecimento passado vai em `TEMPO_ISO` (diz quando foi); o que se repete a cada passagem ou quase (a atualização do estado, a última resposta e o último pedido da base) vai em `TEMPO_IDADE`, porque o que diz é se aquilo está vivo; uma coisa marcada para depois vai em `TEMPO_IDADE` ("daqui a x") se o instante varia, e em `TEMPO_ISO` se é a uma hora fixa (a revisão diária); as durações vão em `TEMPO_DURACAO`.

6.2.19. **O `.existeSe`**: as opções são `MONO` e `TRI` (as fases), `SEXP` e `CEXP` (sem e com exportação) e `HAN0` e `HAN1` (a versão HAN). Dentro de um eixo juntam-se com "ou", entre eixos com "e": `.existeSe = TRI | CEXP | HAN0 | HAN1` é um trifásico com exportação, em qualquer versão HAN.
- 6.2.19.1. Um eixo sem nenhuma opção faria o dado nunca existir, e não compila (8.4, motivo 17).
- 6.2.19.2. `INDEPENDENTE`, o de omissão, é um dado que não depende do contador: existe sempre, numa versão HAN nova também. Um dado do contador que existe em todos os mundos de hoje escreve as seis opções, para ser revisto quando chegar uma opção nova; no codec_mundo, uma grandeza `INDEPENDENTE` não compila (8.5).
- 6.2.19.3. Um parâmetro (um dado com `.ficheiro`) é sempre `INDEPENDENTE`: vê-se e configura-se em qualquer mundo (8.4, motivo 18).
- 6.2.19.4. Nas linhas geradas por macros (os indicadores da agregacao_eletrica e as séries da agregacao_energia), a máscara entra pela macro, por série e por conta.
- 6.2.19.5. Ocupa um byte na `Propriedades`, na flash: com uma opção nova num eixo (uma `HAN2`), passa aos 8 bits; para lá disso, a `uint16_t`.

6.3. **Exemplo**, com várias propriedades:

```cpp
DADO(Texto, passwordDaRede, BLOCO_DA_REDE + 10, 64, "",
     .rotulo = "Palavra-passe da rede Wi-Fi de casa", .restricao = comprimento(0, 64),
     .leitura = CANAIS_DE_PARAMETRO, .escrita = CANAIS_DE_CONFIGURACAO,
     .ficheiro = FICHEIRO_CONFIGURACAO, .grupo = "sta", .ambito = REPOR_REDE,
     .ofuscar = CANAIS_DE_PARAMETRO)
```

6.4. **Restrições**: escrevem-se pelas funções do `comum.h` e somam-se com `+`:

| N.º | Função | Valida |
|---|---|---|
| 6.4.1 | `intervalo(min, max)` | um inteiro, ou cada elemento de uma lista |
| 6.4.2 | `comprimento(min, max)` | o comprimento de um texto, em bytes |
| 6.4.3 | `comprimentoOuVazio(min, max)` | o mesmo, aceitando também o texto vazio |
| 6.4.4 | `caracteres("...")` | os caracteres permitidos num texto |
| 6.4.5 | `ip()` e `ipOuVazio()` | um endereço IPv4 |
| 6.4.6 | `prefixo("...")` | o começo de um texto (`prefixo("https://")`) |

Exemplo de soma: `comprimentoOuVazio(12, 12) + caracteres("0123456789")`. As opções não precisam de restrição: o valor tem de estar na lista, sempre.

6.5. **Opções**: declaram-se na lista da tarefa, antes dos dados que as usam:

```cpp
OPCOES_LISTA(CaminhoParaABase,
             OPCAO(BASE_PELA_STA, "pela_sta", "Pela rede de casa (STA)"),
             OPCAO(BASE_PELO_AP,  "pelo_ap",  "Pela rede do Mostrador (AP)"))
```

- 6.5.1. A mesma lista gera o enum, no `gerar_estado.h`, e os textos, no `gerar_tabela.h`, por isso nunca se desencontram. O enum fica no `<tarefa>.h`, à vista de quem o incluir. É um `int16_t`, para caberem códigos negativos ou acima de 255 (os códigos HTTP da base).
- 6.5.2. Cada opção tem o nome do enum, o **texto** (identificador sem acentos, que vai para os ficheiros e o JSON) e o **rótulo** (o que se lê).
- 6.5.3. `OPCAO_COM_VALOR(nome, valor, texto, rótulo)` dá à opção um valor explícito, para códigos que não são seguidos (por exemplo, as razões do Wi-Fi). Um valor guardado que não está na lista mostra-se pelo número.
- 6.5.4. Em memória guarda-se o valor; nos ficheiros, o texto, para continuarem válidos se as opções forem reordenadas.
- 6.5.5. Uma lista pode servir vários dados.
- 6.5.6. Não há opções "por saber": enquanto não se sabe, o dado fica sem valor.
- 6.5.7. **Listas partilhadas**: uma `OPCOES_LISTA` é privada da tarefa (o `gerar_tabela.h` escreve-a `static`). Quando uma segunda tarefa precisa de um **dado** do mesmo tipo, a lista passa para o `opcoes_partilhadas.h`, incluído no fim do `comum.h`, com `OPCOES_PARTILHADAS(tipo, LISTA)` e os valores sempre explícitos. Gera-se aí uma vez o enum, a lista e a ligação `OpcoesDe`. Hoje só a `PeriodoHorario` (o 11 do codec_mundo e os períodos da erse). Para usar só os valores de um enum nas contas, basta incluir o `.h` da dona; os textos e rótulos de uma lista privada pedem-se ao registo pela linha de um dado que a use (`registoLinhaPorNumero(...)->opcoes`).

6.6. **As peças de um dado**: cada campo do estado é um `Dado`, com:
- 6.6.1. `valor`, o valor;
- 6.6.2. `valorJaExiste`, se o valor já chegou. Sem ele, a consola mostra `—` e a API mostrará `null`. A lista não declara nada para isso, e não há booleanos de ausência;
- 6.6.3. o `nascimento`, só nas linhas com `.nascimento` (numa linha sem a propriedade o campo não existe e não ocupa nada). Sem valor, o nascimento vai com ele;
- 6.6.4. `naoExisteNoContador`, a falso de origem: quando o mundo fica apurado, a dona chama `marcarExistenciaNoMundo(TABELA_DE_DADOS, NUMERO_DE_DADOS, &estado, mundo)` (`comum.h`), com o mundo do retrato (`sondagemMundoDoRetrato`), e cada linha fica marcada pelo seu `.existeSe` (6.2.19). O mundo não muda até ao reinício seguinte. Não é ausência de valor (3.18.1): o dado mostra-se, e só se esconde quando quem pede o diz (`ocultar=1`);
- 6.6.5. as funções levam `Funcao` no nome, porque o campo já tem o nome curto: `valorJaExisteFuncao()` e `existeNoContadorFuncao()`.
- 6.6.6. Na tarefa dona:
  ```cpp
  d.sinalDaSta.definir(WiFi.RSSI());     // com valor
  d.sinalDaSta.semValor();               // sem valor
  d.bssidDaSta.definir(WiFi.BSSID());    // uma lista, a partir de um ponteiro
  d.ipDaSta.definir("192.168.1.2");      // um texto, cortado ao tamanho
  d.tensaoL1.definir(2301, nascimento);  // o valor e o nascimento juntos
  ```
- 6.6.7. Em quem lê: `if (r.sinalDaSta.valorJaExisteFuncao()) ... r.sinalDaSta.valor ...`. O campo `valor` só tem significado com valor; sem valor, os bytes ficam a zero.
- 6.6.8. Um booleano que junte numa linha o estado de outros dados pode existir, se disser alguma coisa por si (por exemplo, `temPontoBom`, que diz se há ponto bom, e cujo BSSID e sinal ficam sem valor quando não há).

6.7. **Acrescentar uma propriedade**: acrescenta-se um campo **no fim** da estrutura `Propriedades`, no `comum.h`, sempre com valor por omissão. As linhas existentes ficam com esse valor.

6.8. **Acrescentar uma restrição**: acrescenta-se um campo com valor por omissão à estrutura `Restricao`, uma função de construção, o ramo na soma e a verificação em `recusaDoTexto` ou `recusaDoInteiro`, todos no `comum.h`, e a mensagem em `valores.cpp`.

6.9. **Acrescentar um canal**: mais um bit no `comum.h`. Começa sem nenhum dado.

## 7. Números

7.1. Cada tarefa tem um bloco de 1000 números (`TAMANHO_DO_BLOCO`). A constante do bloco está no `vocabulario.h` (por exemplo, `BLOCO_DA_REDE = 4000`), e os números da tarefa derivam dela. **O bloco é a identidade da tarefa**: cada tarefa tem o seu, mesmo que ainda não tenha dados, porque os códigos de log também derivam dele (ponto 7.5).

7.2. Blocos:
- 7.2.1. o codec_mundo tem os blocos 0 a 2 (0–2999): as grandezas primárias no 0, com o número igual ao endereço do registo Modbus; as derivadas no 1, a partir de 1001; os dados da tarefa no 2, a partir de 2001. Uma tarefa com mais de um bloco define `BLOCOS_DA_TAREFA` antes do `gerar_tabela.h`;
- 7.2.2. a rede tem o 4000;
- 7.2.3. as outras tarefas, pela ordem em que entrarem: as que já entraram têm o 3000 (a relogio), o 5000 a 9000, o 10000 (a erse), o 11000 a 13999 (a agregacao_energia, com três blocos), o 14000 (a logs), o 15000 (a agregacao_eletrica), o 16000 (a ligacao_local), o 17000 (a ota), o 18000 (a ligacao_remota) e o 19000 (o ecra); as seguintes ficam com o 20000 para cima. A lista é a das constantes no `vocabulario.h`, e não se repete em mais lado nenhum;
- 7.2.4. o arranque, que não é tarefa nem tem dados, tem o último bloco (`BLOCO_DO_ARRANQUE = 65000`), para os logs dele ficarem no fim e não parecerem do codec_mundo.

7.3. **Onde se escreve o número**: na própria linha, como `BLOCO_DA_REDE + 5`. Só quando outro código precisa de pedir um dado pelo número (por exemplo, o ecrã) é que o número passa a uma constante no `vocabulario.h`, e a linha passa a usar essa constante. Hoje: `NUMERO_DA_REGIAO` (3006) e `NUMERO_DO_CICLO_HORARIO` (9006), que a erse pede para os textos e os rótulos das opções, e `NUMERO_DA_RAZAO_DO_RESET` (8003), que o `mostrador.ino` pede para o rótulo do log do arranque. As grandezas da agregacao_energia numeram-se pela `numeroDaEnergia` (ponto 20.2), e os indicadores da agregacao_eletrica pela `numeroDoIndicadorEletrico` (ponto 24.5).

7.4. Em desenvolvimento podem renumerar-se à vontade. Quando houver produto em campo, os números ficam gravados nos ficheiros e na configuração dos ecrãs, e deixam de se renumerar ou reutilizar.

7.5. **Códigos de log**: cada tarefa tem um bloco de cem códigos, derivado do primeiro bloco dos dados (`LOGS_DA_REDE = BLOCO_DA_REDE / 10`, de 400 a 499; o codec_mundo tem de 1 a 99). Tirando os dois últimos algarismos, o código diz de que tarefa é: 409 é da rede (4000), 6501 é do arranque (65000).
- 7.5.1. Um código vive no bloco de **quem o regista**, e não no do assunto. A Base encontrada é da rede, que é quem a descobre.
- 7.5.2. Os códigos de uma tarefa escrevem-se `LOGS_DA_<TAREFA> + n`, a começar no 1, e o nome de cada um fica na `NOMES_DOS_CODIGOS_DE_LOG`, ao lado.
- 7.5.5. **Os tradutores** registam-se no `Iniciar()` da tarefa pela `LOGS_REGISTAR_TRADUTOR(código, função)`. Um código sem nome na `NOMES_DOS_CODIGOS_DE_LOG` não compila; cada nome tem o lugar do seu tradutor, e por isso nunca falta lugar. Um segundo tradutor para o mesmo código é recusado em execução e diz-se logo no arranque ("Tradutor recusado", com o código).
- 7.5.3. Com produto em campo, os códigos ficam gravados nos ficheiros dos logs e deixam de se renumerar.
- 7.5.4. **A forma da linha**: o nível em maiúsculas (`DETALHE`, `NOTA`, `AVISO`, `FALHA`, `EVENTO`); o nome do código a começar por maiúscula (`Mundo apurado`); e, a seguir ao travessão, a tradução, também a começar por maiúscula — a `logsFormatarMensagem` garante-o, seja qual for o tradutor. Um código que leva valor tem tradutor; um código sem valor regista-se com 0, não tem tradutor, e sai só o nome.

## 8. Verificações feitas pelo compilador

8.1. **Número repetido em qualquer tarefa**: o `verificacao.cpp` inclui o `dados.h` e gera um `switch` com um `case` por número. Um número repetido dá `duplicate case value`, e o erro aponta para a linha da lista.

8.2. **Nome repetido dentro da mesma tarefa**: campo repetido na estrutura.

8.3. **Propriedade fora de ordem ou com nome errado**.

8.4. **Linha incoerente**: o `gerar_tabela.h` verifica a tabela inteira. O erro é `DadosDaTarefa<N>`, com N = linha × 100 + motivo (a linha conta-se a partir do zero, pela ordem da lista). Por exemplo, `DadosDaTarefa<105>` é a linha 1, motivo 5. Os motivos:

| Motivo | Significado |
|---|---|
| 1 | o número está fora dos blocos da tarefa |
| 2 | (deixou de existir) |
| 3 | um enum sem `OPCOES_LISTA`, ou uma opção com mais de um elemento |
| 4 | o valor inicial é recusado pela restrição, ou não está nas opções |
| 5 | o valor inicial não é do tipo do dado |
| 6 | `ECRA` na escrita |
| 7 | dado que se escreve ou se guarda, maior do que `TAMANHO_MAXIMO_DO_VALOR` (128 B) |
| 8 | restrição que não serve ao tipo |
| 9 | rótulo vazio (sem rótulo escreve-se omitindo a propriedade) |
| 10 | `.hexadecimal` ou `.decimais` fora de um inteiro |
| 11 | `.ofuscar` num canal que não está na `.leitura` |
| 12 | `.tempo` que não serve ao tipo: `TEMPO_IDADE` e `TEMPO_ISO` só num `int64_t` simples; `TEMPO_ISO_DE_UTC` e `TEMPO_DURACAO` só num inteiro |
| 13 | um dado guardado em ficheiro com `SEM_VALOR` como valor inicial |
| 14 | (deixou de existir) |
| 15 | `HEXADECIMAL_SEPARADO` num dado de um só elemento |
| 16 | `.nascimentoComo` numa linha sem `.nascimento`, ou noutra forma que não `TEMPO_IDADE` ou `TEMPO_ISO` |
| 17 | `.existeSe` com um eixo sem nenhuma opção, ou `INDEPENDENTE` junto com opções |
| 18 | `.existeSe` num dado guardado em ficheiro |
| 19 | `.ofuscar` só em parte da `.leitura`: um dado que se ofusca, ofusca-se em todos os canais onde se lê (10.3.1) |

8.5. **O catálogo de tramas do codec_mundo** confere-se também em compilação: o nome `MX_nn`, o hexadecimal, o CRC, os limites do contrato e os campos de cada trama, e as listas dos mundos. O erro é `CatalogoDoCodec<N>` ou `ListaDoCodec<N>`, com os motivos escritos no `codec_mundo.cpp`. O `.existeSe` das grandezas confere-se contra as listas, nos oito mundos: uma primária existe no mundo de uma lista se e só se uma trama da lista a traz, e nenhuma grandeza é `INDEPENDENTE`. O erro é `ExistenciaDoCodec<N>`, com N = lista × 1000 + número da grandeza (a lista conta-se a partir de 1; com a lista 0, a grandeza é `INDEPENDENTE`). As listas continuam a dizer só o que se pede à Base e de que trama vem cada grandeza.

## 9. Leitura

9.1. **Por fotografia**: `<tarefa>Ler(estado)` copia o estado inteiro. É o que a consola usa, para todas as linhas virem da mesma publicação. Para estados grandes, a cópia vai para a PSRAM e não para a pilha.
- 9.1.1. **Os estados grandes vivem na PSRAM**: a tarefa define `ESTADO_NA_PSRAM true` antes do `gerar_tabela.h`, e a cópia publicada vai para a PSRAM; o estado de trabalho declara-se `static EstadoX& trabalho = reservarNaPsram<EstadoX>();` (`comum.h`). Hoje a agregacao_energia e a agregacao_eletrica: a RAM interna livre subiu 29 KB (de 61,7 KB para 90,8 KB), e o `duracaoCalculoDoDiaTipico` (11083) ficou igual (17,6 ms antes, 17,4 ms depois). Só os dados vão para a PSRAM, nunca as pilhas: uma pilha na PSRAM não pode ler nem escrever na flash, que desliga a cache, e as funções de ficheiro correm na tarefa de quem chama (o armazenamento, a logs, a configuracao, a consola, o `httpd`, as agregações e a erse).

9.2. **Por leitura parcial**: `<tarefa>Consultar(função, contexto)` chama a função com o estado debaixo da tranca. A função copia o que precisa, e mais nada.

9.3. **Por número**: `registoLerDado(número, leitura)` encontra a tarefa dona pelo bloco e devolve o valor, se já existe, se existe no contador, e o nascimento, todos da mesma publicação.

9.4. **Entre tarefas, para fazer contas**: uma tarefa inclui o `<dona>.h` e lê os campos pelo nome, por fotografia ou leitura parcial. Não precisa da tabela.

## 10. Canais

10.1. **Consola** (`SERIE`):
- 10.1.1. `estados` mostra todas as tarefas registadas; `estados rede` (ou `estados tarefa=rede`) mostra uma.
- 10.1.2. Cada tarefa sai agrupada pelo `.grupo`, pela ordem em que cada grupo aparece na lista. Só saem os dados com `SERIE` na `.leitura`. Com `ocultar=1` saem só os que existem no contador em vigor (por omissão, `0`, sai tudo); com `grupo=texto`, só os grupos cujo nome começa por esse texto (`grupo=hoje` dá o `hoje` e o `hoje_l1` a `hoje_l3`).
- 10.1.3. Cada linha tem o número, o nome e o valor; um valor de tempo sai pela forma da linha (`.tempo`). Nos dados com nascimento, a idade dele sai à frente do valor. Um `*` a seguir ao número marca os dados com `.ficheiro`:
  ```
      4009* nomeDaRede                  : Lote10
      4013  sinalDaSta                  : -81 dBm
      4022  proximaSondagemEmMs         : daqui a +0000:00:09:16.964
      9010  apuradoEmMs                 : 2026-10-30T23:33:49+00:00
      108   tensaoL1                    : 238.8 V                    há +0000:00:00:06.719
      4039  cadenciaMs                  : +0000:00:00:05.000
  ```
- 10.1.4. Sem valor, sai `—`.
- 10.1.5. As colunas alinham-se por caracteres e não por bytes, porque há acentos.
- 10.1.6. Por omissão, cada nascimento sai pela forma da sua linha (`.nascimentoComo`, 6.2.16): a idade, ou a hora ISO. `estados ... tempo=idade|instante|iso` muda a forma **dos nascimentos, e só deles**, em todas as linhas: a idade, o instante cru na forma da coluna dos logs (para os cruzar), ou a hora ISO. Os valores de tempo saem sempre pela forma da linha.

10.2. **Formatação** (`valorFormatar`): booleano em `Sim`/`Não`; inteiro com as casas e a unidade, ou, num dado de tempo, pelo `.tempo` (`formatarTempo`); lista separada por `, `, ou em hexadecimal; opção como `Rótulo (valor)`; texto tal como está.

10.3. **Ofuscação** (`valorFormatarNoCanal`): num canal que está no `.ofuscar`, um dado com valor sai como `********`, sempre com oito asteriscos, para não se saber o tamanho. Um texto vazio sai vazio, para se ver que não está definido. Um dado pode estar na `.leitura` de um canal sem estar no `.ofuscar` desse canal: aí sai explícito.
- 10.3.1. **Mas hoje não se faz**: um dado com `.ofuscar` ofusca-se em todos os canais da `.leitura` (8.4, motivo 19), para um canal acrescentado à leitura de uma palavra-passe não a deixar à vista por esquecimento. Se um dia um dado precisar de sair explícito num canal e ofuscado noutro, revê-se a verificação.
- 10.3.2. **Os parâmetros leem-se pelos `CANAIS_DE_PARAMETRO`** (`comum.h`): os de configuração (a consola e a página) e o `API_LOCAL`, para o `/api/estados` de uma tarefa trazer os parâmetros que a governam. A escrita fica nos `CANAIS_DE_CONFIGURACAO`; o túnel fica de fora (22.2.36). Os ofuscados ofuscam-se nos mesmos canais.

10.4. **API** (`API_LOCAL`, `API_EXTERNA`): o `/api/estados`, pela ligacao_local (ponto 25.4). Tem uma forma compacta, com o número e o valor, e uma descritiva, com o número, o rótulo, o valor, a unidade e as restantes propriedades de cada dado. Sai o que tiver o canal na `.leitura`, com a mesma ofuscação (`valorParaJsonNoCanal`). O valor em JSON é o do `valorParaJson` (a opção pelo texto).

10.5. **Página de configuração** (`CFG_LOCAL`, `CFG_REMOTA`): ainda não existe; lerá e gravará pelo `/api/configuracao` (ponto 25.5). Gerada a partir das tabelas, com os dados agrupados pelo `.grupo`. Um campo é editável se o mesmo canal estiver na `.escrita`. As restrições verificam-se na página, para dar logo o aviso, e outra vez no ESP32, que é a verificação que conta.

10.6. **Ecrã** (`ECRA`): os ecrãs de cada mundo são definidos no código. O ecrã lê os estados por leitura parcial ou por número, formata pelas propriedades da linha, e só mostra dados com `ECRA` na `.leitura`.

## 11. Percurso de uma escrita

11.1. Uma escrita chega sempre como um **lote** de pares dado → valor, no máximo 48 de cada vez, seja qual for o canal (`escrita.h`). O lote vive na PSRAM (`escritaNovoLote`), e uma gravação inteira tem de caber num só, porque cada lote aplicado reinicia o produto (25.5.3, 22.2.26). O valor chega em texto (a consola) ou em JSON (a API, `escritaAcrescentarJson`, 25.5.1).

11.2. Para cada par:
- 11.2.1. procura-se o dado, pelo número (`4009`) ou pela tarefa e pelo nome (`rede` e `nomeDaRede`). O nome só é único dentro da tarefa, por isso com o nome a tarefa é obrigatória;
- 11.2.2. confere-se que o canal de origem está na `.escrita`;
- 11.2.3. lê-se o valor e valida-se contra o tipo e a `.restricao`.

11.3. **Se qualquer par falhar, o lote inteiro é rejeitado**, e a resposta diz qual foi o dado e porquê. Nada é aplicado.

11.4. **Dados com `.ficheiro`**: gravam-se todos no ficheiro, ou nenhum, e o produto reinicia depois da espera mínima do sistema (5 s, ponto 19.2), para quem pediu ter tempo de responder. No arranque seguinte, cada dona recebe os valores gravados.

11.5. **Dados sem `.ficheiro`**: o valor seria entregue à tarefa dona, que o aplicaria debaixo da sua tranca. Ainda não existe (ponto 22).

11.6. Na consola: `configurar rede nomeDaRede="A Minha Casa" passwordDaRede=xyz`, ou `configurar 4009=Casa`. Um valor com espaços vai entre aspas. Um número aceita as casas decimais da linha (`23.5` num dado com 1 casa é 235).

## 12. Persistência e configuração

12.1. **A configuracao é a persistência dos parâmetros.** Não tem parâmetros seus: cada parâmetro é um dado da tarefa dona. É ela quem lê e grava o `configuracao.json` e quem executa as reposições.

12.2. **O armazenamento é o dono da flash**: monta o LittleFS, formata, e lê e grava os ficheiros (ponto 21). A configuracao usa as funções de ficheiro dele.

12.3. **No ficheiro, a chave é o número**: `{"4009": "Lote10", "4026": "pela_sta"}`. Mudar o nome ou o rótulo de um dado não estraga o que está gravado.

12.4. **O ficheiro guarda só o que foi gravado.** Os valores de fábrica são o valor inicial de cada linha, em código. Um dado que nunca se gravou não está no ficheiro. Uma chave que nenhuma tabela conhece fica como está.

12.5. **No arranque**:
- 12.5.1. a configuracao espera pela montagem da flash, sem prazo (21.3), executa a reposição marcada e lê o ficheiro para memória;
- 12.5.2. cada dona, **na sua própria tarefa**, chama `configuracaoCarregar(REGISTO_DA_TAREFA, &estadoDeTrabalho)`. A função espera que o ficheiro esteja lido e escreve no estado de trabalho os valores gravados dos dados da tarefa. Quem escreve é a dona; a configuracao só empresta o código;
- 12.5.3. um valor gravado que a restrição recuse fica com o valor inicial, e diz-se no log em todos os arranques;
- 12.5.4. depois disso a dona completa os derivados (por exemplo, o nome do AP a partir do MAC) e começa a trabalhar. Uma dona não usa parâmetros antes de os ter carregado.

12.6. **Reposição**: a marca vive em memória RTC, que sobrevive a um reinício por software. A reposição executa-se no arranque seguinte.

| Âmbito | O que repõe |
|---|---|
| `REPOR_REDE` | as chaves dos dados com `.ambito = REPOR_REDE` saem do ficheiro quando a dona os vem carregar |
| `REPOR_CONFIGURACAO` | o ficheiro apaga-se |
| `REPOR_TUDO` | a flash é formatada pelo armazenamento, antes de montar |

12.7. A reposição pede-se pela consola (`repor ambito=rede|configuracao|total`) ou pelo botão (3 s, 10 s e 20 s premido, com confirmação para o total). O pino do botão ainda não está definido (ponto 22).

## 13. Contratos com implementação mínima

13.1. Hoje não há nenhuma. A logs e o armazenamento tiveram-na até migrarem; hoje são tarefas completas (pontos 23 e 21).

13.2. A consola e a configuracao ainda não têm dados próprios (por exemplo, a flash montada, ou os comandos atendidos). Ganham-nos quando se trabalhar nelas como tarefas.

## 14. A consola

14.1. Comandos: `ajuda`, `estados` (com `tempo=`, 10.1.6, `ocultar=` e `grupo=`, 10.1.2), `configurar`, `repor`, `reiniciar autorizado=1` e `logs`. Uma tarefa pode registar um comando seu, para o que não é dado (`consolaRegistarComando`, no `consola.h`): hoje o `anel` da agregacao_energia, os `ficheiros` do armazenamento (com o espaço livre em %) o `base` da base, que faz um pedido à Base e mostra o que ela responde (25.8), o `ota` da ota (`ota verificar`, `ota instalar`, 26.3.5), o `remota` da ligacao_remota (27.4) e o `ecra` do ecra (`ecra adormecer autorizado=1`, só em desenvolvimento, 28.2.4). A versão do firmware vê-se em `estados sistema` (ponto 19.5).

14.2. `logs` mostra do mais recente para trás. Sem argumentos, só a sessão atual. `sessao=N` escolhe uma sessão, a contar para trás (0 é a atual, 1 a anterior); `nivel=aviso` mostra esse nível e os mais graves; `quantos=N` limita, até `MAXIMO_DE_LOGS_POR_PEDIDO` (300); `saltar=N` salta as N mais recentes, e com o `quantos` vê-se às páginas (`saltar=300 quantos=300`). Com filtros e sem `sessao=`, percorrem-se todas as sessões. Os filtros são os da logs (`FiltroDeLogs`, ponto 23.6), iguais em todos os canais. O `anel` usa o mesmo `saltar`.

14.4. **A ajuda** de cada comando, incluindo os das tarefas: a primeira linha diz o que é; cada `\n` abre uma linha recuada, uma por forma ou por argumento, com a explicação numa segunda coluna; entre comandos, uma linha em branco.

14.3. Os comandos `configurar` e `repor` só existem com `FIRMWARE_EM_DESENVOLVIMENTO`. A escrita de cada dado continua a depender de `SERIE` estar na `.escrita` dele.

## 15. Os dados comuns a todas as tarefas

15.1. Todas as tarefas têm, no fim da sua lista e no grupo `tarefa`, os mesmos quatro dados, com os mesmos nomes. Assim, `estados <tarefa>` diz sempre se a tarefa está viva e bem dimensionada.

| N.º | Nome | Tipo | Valor | Mostra-se |
|---|---|---|---|---|
| 15.1.1 | `pilhaMinimaLivre` | `uint32_t` | a marca de água da pilha, `pilhaMinimaLivreDestaTarefa()`, em cada publicação | em bytes |
| 15.1.2 | `pilhaTotal` | `uint32_t` | a pilha total, a constante `PILHA_DA_<TAREFA>` do vocabulário, como valor inicial | em bytes, para comparar com a livre |
| 15.1.3 | `cadenciaMs` | `int64_t` | a espera da passagem atual; numa tarefa que dorme à espera de um evento, a espera máxima | `TEMPO_DURACAO` |
| 15.1.4 | `estadoAtualizadoEmMs` | `int64_t` | o `agoraEmMs()` da última atualização do estado | `TEMPO_IDADE` |

15.2. Um dado só tem nascimento quando nenhum outro dado da tarefa diz quando o valor foi obtido. Os valores que a tarefa lê de novo em cada passagem têm a idade da atualização, e essa já se vê no `estadoAtualizadoEmMs`. Os de um retrato ou de um pedido têm o instante deste noutro dado (o `apuradoEmMs`, o `ultimoPedidoEmMs`, a `ultimaLeituraAceiteEmMs`). Os casos que ficam: o do codec_mundo, em que cada grandeza tem, no próprio dado, o instante em que a Base a leu, que pode ser bem mais antigo do que a atualização, e até anterior ao arranque; e o das grandezas da agregacao_energia, que se leem sozinhas pelo número (o ecrã, a API) e levam consigo o instante da leitura mais recente que entrou no balde delas.

15.3. A idade da atualização lê-se pela cadência: uma idade muito maior do que a cadência diz que a tarefa encravou.

15.4. Uma tarefa que publica quando alguma coisa muda, e não em todas as passagens, publica também quando a cadência muda.

## 16. Revisão dos dados de uma tarefa nova

16.1. Os dados de uma tarefa do projeto antigo **não passam tal como estão**. Antes de escrever a lista, cada campo do estado antigo e cada campo que a função de mostrar antiga escrevia passa por estas perguntas:

| N.º | Pergunta | Se a resposta for sim |
|---|---|---|
| 16.1.1 | Repete outro dado, ou deduz-se dele sem conta nenhuma? | sai, a não ser que diga alguma coisa por si (ponto 6.6.8) |
| 16.1.2 | Só existe para mostrar (um texto já formatado, uma duração já escrita)? | sai; formata-se pelas propriedades |
| 16.1.3 | Muda de significado conforme outro dado? | parte-se em dois, um por significado |
| 16.1.4 | Usa o zero, um texto vazio, um "por saber" ou outro valor especial para dizer "sem valor", ou um booleano à parte para o dizer? | passa a ficar sem valor (ponto 6.6), e o booleano sai |
| 16.1.5 | É um "segundos até" calculado ao publicar? | passa a instante, com `.tempo` (6.2.18) |
| 16.1.6 | É um instante mostrado como número cru? | mostra-se pelo `.tempo` (6.2.18) |
| 16.1.7 | É uma constante do código? | só fica se servir para comparar com um dado (como a `pilhaTotal`) |
| 16.1.8 | O nome não se percebe sem ler o código, ou não diz a escala do tempo (3.19.4)? | muda de nome (por exemplo, "referência" passou a "ponto bom", `rssi` a `sinalDaSta`) |
| 16.1.9 | Ninguém o usa, e não serve para perceber o que a tarefa está a fazer nem para nenhum propósito previsto? | sai |

16.2. A ausência tem uma regra só: sem valor é sem valor (ponto 6.6). Não se usa o zero, o texto vazio nem uma opção "por saber" para a dizer, nem um booleano à parte.

16.3. O que fica de cada campo decide-se na conversa, campo a campo, **antes** de gerar a lista. O que serve um propósito futuro fica, com o propósito escrito no comentário da linha.

16.4. Os dados que se guardam em ficheiro também se reveem: o assunto (o `.grupo`), a restrição, o âmbito da reposição e a ajuda.

## 17. Integrar uma tarefa nova

17.1. **Trazer para a conversa**: este documento; `comum.h` e `vocabulario.h`; os `.h` das tarefas que ela lê ou chama; o `mostrador.ino` e o `dados.h`; o `.ino` antigo da tarefa, só como fonte. Se ela substituir uma implementação mínima, trazer também esse `.h`.

17.2. **No `vocabulario.h`**: o bloco (`BLOCO_DA_<TAREFA>`), a pilha, a prioridade e o núcleo, o bloco de logs (`LOGS_DA_<TAREFA>`, ponto 7.5) e os códigos de log com os nomes deles.
- 17.2.1. **A memória de quem reserva** (19.6.3): um `malloc` acima de 512 B pode cair na PSRAM. O que tem mesmo de ficar na interna (DMA, um buffer usado com a cache desligada, ou uma interrupção) pede-a pelas capacidades, com o `heap_caps_malloc`. A pilha mede-se e ajusta-se à folga real, e não fica por costume (19.6.4).

17.3. **`<tarefa>_dados.h`**: primeiro a revisão dos dados (ponto 16), decidida na conversa. Depois as `OPCOES_LISTA` e uma linha `DADO` por dado, acabando nos quatro dados comuns (ponto 15). Por cada dado:
- 17.3.1. o que se faz com ele: o grupo (o assunto), a leitura, a escrita, o ofuscar e o ficheiro;
- 17.3.2. o valor inicial, ou `SEM_VALOR` se arranca sem valor; quando fica sem valor, di-lo a tarefa no código (ponto 6.6);
- 17.3.3. se o valor é tempo: a forma, `.tempo` (6.2.18); se o valor tem um nascimento que nenhum outro dado diz: `.nascimento` (15.2);
- 17.3.4. se é parâmetro: `.ficheiro`, `.restricao`, `.ambito` e `.ajuda`.

17.4. **`<tarefa>.h`**: o contrato (ponto 5.6). Os enums e estruturas que as outras tarefas usam vêm para aqui.

17.5. **`<tarefa>.cpp`**:
- 17.5.1. inclui o `gerar_tabela.h` (ponto 5.7), e com ele ficam o `estadoDaTarefa` e o `REGISTO_DA_TAREFA`;
- 17.5.2. no `<tarefa>Iniciar()`: `estadoDaTarefa.iniciar()`, `REGISTO_DA_TAREFA.aplicarIniciais(&trabalho)`, `registoRegistar(REGISTO_DA_TAREFA)`, os tradutores dos logs, e por fim a criação da tarefa;
- 17.5.3. na tarefa: `configuracaoCarregar(...)` se tiver parâmetros, os derivados, e o ciclo, que atualiza o estado de trabalho — incluindo os quatro dados comuns — e publica com `estadoDaTarefa.publicar`.

17.6. **`dados.h`**: mais um `#include` da lista nova.

17.7. **`mostrador.ino`**: mais uma linha na tabela, com o `<tarefa>Iniciar`, e o `#include` do `.h`.

17.8. **Se a tarefa substituir uma implementação mínima** (hoje nenhuma): o `.h` mantém o que já declara, e acrescenta o que for preciso. O `.cpp` mínimo é substituído.

17.9. **Validar**:
- 17.9.1. a compilação;
- 17.9.2. `estados <tarefa>` na consola;
- 17.9.3. gravar e reler um parâmetro, com o reinício;
- 17.9.4. a reposição que se aplique;
- 17.9.5. os dados ofuscados;
- 17.9.6. `logs`;
- 17.9.7. a RAM interna (22.2.13): o livre e a mínima exata (8021) sob carga, a `pilhaMinimaLivre` da tarefa, e a conta do 27.7.3.14.7 refeita. Para ver quem reserva, `ferramentas\diagnostico_ram`.

## 18. A hora

18.1. **A relogio é a dona da hora e de todas as conversões de horas** (`relogio.h`): `relogioUtcDe` e a inversa `relogioInstanteDe` (o instante de um UTC, para o nascimento de um valor lido de um ficheiro), `relogioAgora`, `relogioParaHoraLegal` e a inversa para uma hora certa, `relogioUtcDoProximoInicioDaHora` (o primeiro UTC em que a hora legal marca h:00:00, para a hora da instalação da ota), `relogioFormatarIsoUtc`, `relogioFormatarIsoLegal` e `relogioFormatarInstanteIso`. Devolvem falso sem hora. Mais ninguém converte horas.

18.2. **Uma fonte só**: o dado `relogio` do codec_mundo (número 1), os doze bytes crus. A relogio parte-os e julga-os; o motivo da última recusa fica no `motivoDaRecusa`.

18.3. **O acerto**: a hora é o par `acertoEmUtc` (segundos, mostrado em ISO) e `relogioInternoNoAcertoEmMs` (o instante desse segundo no relógio interno, mostrado como duração). Muda quando a hora se estabelece e quando se corrige (acima da banda morta de 5 s); acima de 60 s o produto reinicia. Entre acertos, a hora anda pelo cristal.

18.4. **A hora de agora** obtém-se pela `relogioAgora`, e a hora legal dela pela `relogioParaHoraLegal`. A relogio publica-a também, uma vez por segundo, no `horaDaPublicacaoEmUtc` (3021), para se ver no estado; as outras tarefas não a leem daqui.

18.5. **A região** (`regiao`, 3006) é um parâmetro da relogio, porque é ela que faz o fuso. A erse lê-a do `relogio.h`.

18.6. **A erse** (`erse.h`) diz em que período horário cai um instante: no ciclo diário (10002), no semanal (10003), no ciclo em vigor, que é o do contador (9006) (10004), e na opção tarifária do cliente, nesse ciclo (10005). A `erseClassificarPeriodo(utc, ...)` classifica qualquer instante, na tarefa de quem chama; o estado é a classificação do agora. Quem já tem a hora legal do mesmo UTC usa a `erseClassificarPeriodoDaHoraLegal`, que não a converte outra vez; a classificação é a mesma, quarto a quarto. A agregacao_energia guarda a hora legal que o motor pediu e gasta-a na classificação logo a seguir, do mesmo UTC.
- 18.6.1. A **opção tarifária** (10007) é um parâmetro da erse. O contador conta sempre em tri-horário; a opção só muda o período aplicável (o bi deriva-se do tri, conferido no arranque).
- 18.6.2. **A tabela** é JSON. A do código está no `tabela_erse.h`; na flash pode haver uma em `FICHEIRO_DA_TABELA_ERSE`, que se usa no arranque se for válida e mais recente (o `"v"`). O `origemDaTabela` (10008), o `versaoDaTabela` (10009) e o `validacaoDaTabela` (10010) dizem qual está em uso e como se validou; cada desfecho vai para o log. A `erseTabelaEmUso` e a `erseTabelaDoCodigo` dão o texto.
- 18.6.3. **A comparação com o contador**: o período da ERSE no ciclo em vigor, para o instante de cada leitura do 11, a pelo menos 60 s das fronteiras do quarto. Só as transições vão ao log.

18.7. **Os intervalos dizem-se do primeiro ao último segundo**, em todas as tarefas: o fim acaba em :59, para não ficar a dúvida. Nas contas, um intervalo vai até antes do início do seguinte, e nenhum segundo serve dois; o fim publicado é esse limite menos 1 s. Os nomes vão na forma `<coisa>InicioEmUtc` e `<coisa>FimEmUtc`.

## 19. O sistema

19.1. **O sistema é o ciclo de vida e a saúde do produto** (`sistema.h`): o aparelho reiniciar bem e saber como reiniciou da última vez, a memória, a temperatura do chip e o firmware que está a correr. Foi a reiniciar do projeto antigo; mudou de nome porque também mostra a saúde do sistema. Tudo o que é do reinício diz "reinício" no nome: `pedirReinicio(motivo)`, `pedirReinicioComLog(motivo, código, valor)`, `vaiReiniciar()` e `sistemaNomeDoMotivoDoReinicio`. Os motivos (`MotivoDoReinicio`) e as razões do reset (`RazaoDoReset`) são listas de opções da `sistema_dados.h`.

19.2. **O reinício**: quem pede entrega e continua. O sistema regista o pedido, anuncia-o (`vaiReiniciar()`, e no estado o `reinicioAnunciadoEmMs`, o motivo, o `reinicioNaoAntesDeEmMs` e o `reinicioNoMaximoEmMs`, pela idade) e espera:
- 19.2.1. a **mínima** (5 s, `esperaMinimaDoReinicioMs`) cumpre-se sempre: dá a cada tarefa tempo de ler o anúncio na sua cadência, e a quem pediu tempo de responder;
- 19.2.2. entre a mínima e a **máxima** (15 s, `esperaMaximaDoReinicioMs`) sai-se quando a `sistemaReinicioTodosJaSalvaram()` diz que sim; na máxima sai-se de qualquer maneira, e se alguém não tinha salvo fica um aviso, "Reinício forçado";
- 19.2.3. hoje salvam a agregacao_eletrica (o minuto e os 5 min que vão a meio, entregues ao armazenamento, 24.4.1), o armazenamento (a fila de gravação), a logs (o anel todo nos ficheiros) e a ota (com a imagem por confirmar, a decisão do 26.4.8.1); com os quatro salvos, o reinício acontece na mínima.

19.3. **A marca na memória RTC**: com o anúncio, o sistema escreve na RTC que o reinício foi pedido, o motivo e a linha de log de quem pediu; a cada segundo, a vida deste arranque; e conta os arranques. A RTC sobrevive a um reinício e perde-se quando falta a energia. No arranque seguinte:
- 19.3.1. sem assinatura, faltou a energia: os arranques voltam a 1, e o arranque anterior fica sem valor;
- 19.3.2. com a marca de pedido, regista "Reinício anterior pedido" (com o motivo) e a linha que quem pediu deixou;
- 19.3.3. sem a marca, regista o aviso "Reinício não anunciado" (com a razão do reset): watchdog, pânico, um `esp_restart()` de fora do sistema, ou a gravação de firmware (o reset pelo USB, que também acontece ao fechar a porta série);
- 19.3.4. em ambos os casos, "Vida do arranque anterior".

19.4. **Dois tempos**: o `tempoDesdeOArranqueMs` é o `agoraEmMs()`, e volta a zero em qualquer reinício; o `tempoDesdeAEnergiaMs` é a soma, guardada na RTC, das vidas dos arranques desde a última falta de energia, mais a deste. Com os `arranquesSemFaltarEnergia`, leem-se juntos: "desde o arranque, 22 min; com energia, 6 h; 4 arranques" são três reinícios sem faltar a luz.

19.5. **O firmware**: a `versaoDoFirmware` (`VERSAO_DO_FIRMWARE`) e o `compiladoEm`, o texto do `__DATE__` e do `__TIME__` tal como o compilador o dá, porque é a hora local do PC que compilou, sem fuso.

19.6. **A memória**: interna e PSRAM separadas, cada uma com o total (para ler o livre contra ele), o livre, o maior bloco livre, a mínima exata (a do sistema, que não sabe quando), o livre e a mínima exata também em percentagem do total, em décimas, e a mínima vista (a da amostra de cada segundo, com o instante em `TEMPO_ISO`).
- 19.6.1. **O mbedTLS reserva na PSRAM**: o core pré-compilado força-o à interna (`CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC`), e o `sistemaIniciar` troca-lhe o alocador (`mbedtls_platform_set_calloc_free`) por um que tenta a PSRAM primeiro, antes do Wi-Fi e de qualquer TLS. Medido com o HTTPS da ota: a mínima exata da interna caía para 11 KB (3,6 %); na PSRAM, fica nos 62 KB (19,7 %).
- 19.6.2. **O alarme da RAM interna**: a `ramInternaMinimaVistaEmMs` (8024) só data a mínima vista (8023), a da amostra de cada segundo, que não apanha um aperto curto; a mínima exata (8021) não sabe quando. Por isso, quando a exata desce abaixo de 20 KB, o sistema regista o `EVENTO` 806, "RAM interna em baixo", com o valor, e com a hora ao segundo. É `EVENTO` para se gravar logo, e sobreviver a um reset não anunciado (23.3.1). O limiar passa a metade do valor a cada aviso: são poucos, e mostram até onde desceu.
- 19.6.3. **O limiar da PSRAM**: o `setup` chama `heap_caps_malloc_extmem_enable(LIMIAR_DA_PSRAM)` (512 B, em vez dos 4096 B do core) antes de qualquer reserva. Um `malloc` até esse tamanho vai primeiro à interna; acima dele, à PSRAM. **Quem precisa mesmo da interna, como a memória para DMA, pede-a pelas capacidades, com o `heap_caps_malloc`** (a regra vale para o ecrã). O porquê e as medidas estão em 27.7.3.
- 19.6.4. **As pilhas ocupam a maior parte da RAM interna**: reduziram-se onde a folga medida era grande, por esta ordem de cautela: primeiro as outras, e não a `codec_mundo` nem as agregações, que podem precisar da RAM com o trifásico. `configuracao`, `rede` e `armazenamento` de 8 para 6 KB, `erse` de 6 para 5 KB, `sistema` de 4 para 3 KB, e a tarefa do `loop` apaga-se (8 KB). Ficaram com 2,1 a 3,9 KB livres depois de 30 min de carga. A `consola` (7,3 KB livres de 8 KB) espera por um ensaio com o cabo, e a `ligacao_remota` pelo `wss://` real (22.2.39).

19.7. **A temperatura do chip**, pelo sensor interno do ESP32-S3, em décimas de grau, na amostra de cada segundo. É a do chip e não a do ar: diz se o aparelho aquece dentro da caixa.

## 20. A agregação de energia

20.1. As peças saem dos quartos de hora com as três contas (consumo, excedente e cancelado), uma por série:

| N.º | Peça | O que é | Para que serve | Publica-se |
|---|---|---|---|---|
| 20.1.1 | anel | os quartos de hoje e dos 7 dias anteriores, em PSRAM | a fonte do dia típico; o ponto onde um quarto fecha (os avisos à dinheiro) | não: só a pedido, por função e comando da consola |
| 20.1.2 | dia típico | as 24 horas legais das últimas 168 h, cada uma com as três contas nos dois ciclos, por período, numa hora inteira (mWh), em PSRAM | o perfil, a média e a estimativa: um só cálculo e um só critério de validade | o fim da janela, as horas válidas e a duração da passagem |
| 20.1.3 | perfil | o dia típico em W, por conta, sem o período | repartir uma lacuna (a Base em falta) pela forma do dia, e não por igual | sim, em listas de 24, com as horas válidas |
| 20.1.4 | média | as 24 horas do dia típico somadas: um dia | o gasto médio por dia | sim, como âmbito |
| 20.1.5 | estimativa | a fatura até agora + o resto da hora em vigor e as horas que faltam hoje, do dia típico + os dias inteiros que faltam × a média | o fim da fatura | sim, como âmbito |

20.1.6. **Como se faz o dia típico** (`motorRefazerDiaTipico`): cada quarto do anel entra na hora legal dele, classificado pelo período verdadeiro desse dia. A mistura de períodos de uma hora fica a da semana (no ciclo semanal, 5 dias úteis para 2 de fim de semana), e por isso não se separam os tipos de dia. Só conta a energia com a hora certa (sem a das lacunas que mudaram de hora).
- 20.1.6.1. Uma hora é válida com pelo menos 30 min conhecidos em pelo menos 2 dias. As válidas passam a uma hora inteira; as inválidas interpolam-se, balde a balde, entre as válidas mais próximas, com a volta pela meia-noite. Sem nenhuma válida, ficam a zero.
- 20.1.6.2. Com menos de 12 horas válidas, o dia típico não é útil: a média e a estimativa ficam sem valor (a média mostra só o tempo conhecido, para se ver porquê), e as lacunas vão à potência constante.
- 20.1.6.3. **Quando se refaz**: do zero, sem somar e tirar, a cada quarto que fecha em regime (quando o último poste muda de quarto), e quando uma lacuna abre, com as 168 h antes dela. Com a lacuna aberta não se refaz: a lacuna usa o dia típico de antes dela. Na reconstrução refaz-se só nas lacunas.
- 20.1.6.4. **O custo**: é tempo de processador, pelo contador da tarefa no FreeRTOS, com a passagem entre duas pausas de um tick para o contador abrir e fechar certo: sem o tempo das outras tarefas nem o das pausas, que no tempo de relógio fazia o mesmo cálculo variar entre 40 e 70 ms. Medido em 2026-11-04, na série total, com 291 dos 672 quartos conhecidos: 11 a 12 ms por passagem, a cada 15 min. Antes eram cerca de 39 ms: 21 ms na normalização das horas, que passou a fazer a multiplicação e a divisão em 64 bits quando o produto cabe (20.3), e 16,5 ms em converter duas vezes cada quarto para hora legal, um para a hora e outro para a classificação, que passou a aproveitar a primeira (18.6). Com a janela cheia, o que fica cresce com os quartos: a hora legal (cerca de 25 µs por quarto) e a tranca da ERSE. A duração da última passagem e a máxima vão para o estado; contam só as de regime, para as da reconstrução não as esconderem. Volta a medir-se com o ecrã.
- 20.1.6.5. **O que fica de fora**, aceite: os dias que faltam recebem a mistura média da semana, e não a dos dias concretos; e os dias depois de uma mudança de hora ou de horário da ERSE a meio da fatura ficam com os períodos de antes. O total fica certo; só a divisão entre períodos falha um pouco.

20.2. **As grandezas**: `número = 11200 + âmbito × 400 + série × 100 + conta × 20 + casa` (`numeroDaEnergia`, no `vocabulario.h`). Âmbitos: hoje, fatura em curso, média diária, estimativa, e lugar para mais três. Séries: o total (os agregados, o que se fatura) e L1 a L3, que não lhe somam. Contas: consumo, excedente, cancelado, e lugar para uma quarta. Casas: 0 o simples; o período (1 vazio, 2 ponta, 3 cheia, 4 a 8 reservados, 9 fora de vazio) no ciclo diário, e 10 + o período no semanal. De 80 a 99 de cada série, os indicadores: o tempo conhecido em % do âmbito (`<âmbito>TempoConhecido`, 80), o período certo (81), e o mesmo tempo conhecido em ms (`<âmbito>TempoConhecidoMs`, 82). O tempo conhecido é o do âmbito cuja energia se conhece, medida ou repartida de uma lacuna; na média, contra as 168 h; na estimativa, o da fatura contra o mês de faturação inteiro, da meia-noite legal do dia de faturação à do mês seguinte, para dizer quanto dela é medido e quanto é previsto (`estimativaTempoConhecido`, 12480, e `estimativaTempoConhecidoMs`, 12482). O período certo da estimativa é o da energia dela toda: a incerta da fatura mais a do resto, que vem do dia típico (`estimativaPeriodoCerto`, 12481). Cada grandeza tem o seu nascimento (15.2). Os nomes vão por âmbito, ciclo, conta, período e fase, a fase no fim como no codec_mundo (`hojeCicloDiarioConsumoVazioL1`, `hojeSimplesConsumo`); os rótulos pela mesma ordem.

20.3. **O motor** (`motor_de_energia.h`) é puro: o que precisa de fora entra pelas ligações (a hora legal, os períodos, para onde vai a energia, ceder o processador), para correr também no browser (22.2.11). Há um por série, e o único ponto por onde passa a energia que se conta é a `motorSomarPeca`. Só usa inteiros, para dar o mesmo resultado nas duas plataformas sem depender do compilador: o dia típico em mWh de uma hora inteira, e os produtos grandes pela `motorMultiplicarDividir`, que faz a conta em 128 bits só quando o produto não cabe em 64 (com o primeiro fator abaixo de 2³¹ e o segundo abaixo de 2³² cabe sempre): dá o mesmo pelos dois caminhos, e o ensaio confere-o.

20.4. **Os limites de 5 min**: o valor dos totalizadores num limite vem só de leituras a no máximo 60 s dele (`MOTOR_TOLERANCIA_DO_LIMITE_S`), interpolado entre a de antes e a de depois quando há as duas. É a margem única: o limite decide-se com a primeira leitura depois dele, ou, sem ela, quando o relógio passa os 60 s. Decidido, é o registo do ficheiro de energia, com o UTC do limite; sem valor quando nenhuma leitura serviu.

20.5. **O quarto em vigor**: a parte medida do quarto que ainda não fechou, em cada série. Publica-se o intervalo, um só para todas as séries (`quartoEmVigorInicioEmUtc` e `quartoEmVigorFimEmUtc`, 11014 e 11015), e por série o saldo de até agora pelo `motorBalanco` e os brutos antes do balanço, com nascimento e no ecrã: `número = 11140 + série × 10 + campo`, com o consumo, o excedente e o cancelado nas contas (+0 a +2) e os brutos A+ e A− em +3 e +4 (`quartoEmVigorConsumo`, `…Excedente`, `…Cancelado`, `…BrutoImportado` e `…BrutoExportado`, com a fase no fim: o total de 11140 a 11144, a L1 de 11150 a 11154). Declaram-se pela macro `AE_QUARTO_EM_VIGOR`, como o perfil. O que se fatura é o total; as fases são o diagnóstico de cada uma. O saldo só fica decidido quando o quarto fecha: uma exportação no fim pode anular um consumo do princípio. Serve para saber se o quarto vai com excedente, e ligar alguma coisa que o aproveite.

20.6. **Os períodos** seguem o 18.7: `hojeInicioEmUtc` (11011), `faturaInicioEmUtc` e `faturaFimEmUtc` (11012 e 11013), o quarto em vigor (20.5), `anelFimEmUtc` (11051, o último segundo do quarto mais recente do anel) e `diaTipicoFimEmUtc` (11081, o último segundo da janela). Por dentro, o fim da fatura é o limite exclusivo (a meia-noite em que começa a seguinte): é com ele que se fazem as contas da estimativa.

## 21. O armazenamento

21.1. **O armazenamento é o dono da flash** (`armazenamento.h`): monta o LittleFS, formata, grava os registos que as agregações entregam e vigia o espaço. As funções de ficheiro (o tamanho, ler, gravar atómico por temporário e troca, apagar) correm na tarefa de quem chama, com uma tranca que serializa quem grava.

21.2. **A montagem corre na tarefa**, e não no `setup()`: uma formatação pode demorar segundos, e o ecrã tem de poder dizer "a formatar". O `montagemDaFlash` (7001) diz a fase: a montar, a formatar, montada, montada depois de formatar, ou falhou.
- 21.2.1. Monta-se até 3 vezes; se falhar, formata-se e monta-se, outra vez até 3 vezes. Cada falha vai ao log, com a tentativa. Sem flash no fim, fica assim até ao reinício ("Sem flash até reiniciar"), e a situação diz "Sem flash".
- 21.2.2. Antes de formatar, a tarefa publica "a formatar" e espera 1 s, para o ecrã ter tempo de o mostrar. O log da formatação diz quanto ela demorou.
- 21.2.3. A reposição total formata antes da montagem normal. O LittleFS só sabe qual é a partição depois de um `begin()`, e por isso há sempre um antes de formatar.
- 21.2.4. Na montagem apagam-se os temporários (`.tmp`) de gravações cortadas a meio.

21.3. **Quem espera pela flash**: a `armazenamentoEsperarMontagem()` espera, sem prazo, que a montagem tenha resultado (a configuracao e a erse); a `armazenamentoMontagemDecidida()` pergunta sem esperar (a agregacao_energia, que entretanto diz "À espera da flash"). Sem prazo, porque a tarefa chega sempre a um resultado, e um prazo cortava uma formatação lenta.

21.4. **Os ficheiros de registos**: um por família e por mês do UTC, `/<prefixo>-AAAA-MM.bin`, com um cabeçalho de 20 B (assinatura, versão, família, início do mês, intervalo, tamanho do registo). A posição é o instante, e o que não existe é 0xFF, escrito à mão. Cada registo é um fecho, que o põe a salvo de um corte de energia. Um ficheiro cujo cabeçalho não bate fica de lado com `.quarentena` no nome, e começa-se outro.
- 21.4.1. As famílias (`FamiliaDeRegisto`): o energia (0), o A+ e o A− agregados, e o tri-energia (1), o A+ e o A− das três fases, ambos de 5 min; e as da agregacao_eletrica (ponto 24.2): o mono-eletrico (2) e o tri-eletrico (3), as médias de 1 min, e o mono-extremos (4) e o tri-extremos (5), os extremos de 5 min. O número é o tipo no cabeçalho.
- 21.4.2. Os meses dos nomes calculam-se no armazenamento, em UTC: é o calendário dos ficheiros, e não uma hora que se mostre (a exceção à 18.1).

21.5. **A fila de gravação**: 128 lugares de 40 B na PSRAM (o maior registo é o tri-extremos, com 28 B). Quem entrega (`armazenamentoGravarRegisto`) não espera: com a fila cheia, sai o registo mais antigo, e o episódio vai ao log. Um registo com família ou tamanho errados, sem hora, ou sem flash é recusado à entrega, com o motivo no log. O `armazenamentoJaSalvou()` (a fila vazia e nenhum registo a meio) entra na `sistemaReinicioTodosJaSalvaram()`.

21.6. **O espaço**, de minuto a minuto: mede-se, e percorre-se a pasta.
- 21.6.1. **A reserva** é a maior de 1/6 da partição e de 2 MB: com 16 MB vale o chão, com 32 MB a fração. Não é só espaço: segura a vida útil (o LittleFS reparte o desgaste pelos blocos livres) e a mudança de sítio do superbloco, que o LittleFS só faz com mais de 1/8 livre.
- 21.6.2. **Por idade**: os meses dos rotativos (todos menos o energia) e as quarentenas de qualquer família saem ao 13.º mês, contado a partir do mês mais recente da família, e não do relógio.
- 21.6.3. **Por espaço**, abaixo da reserva: primeiro as quarentenas, depois o mês mais antigo dos rotativos, e só sem mais nada o mês mais antigo do energia, que é o que se fatura. O mês mais recente de cada família nunca sai. O `abaixoDaReserva` só fica verdadeiro quando já não há nada que apagar.
- 21.6.4. O resumo da pasta vai para o estado: os meses de cada família, o mais antigo, e as quarentenas. A lista completa vê-se pelo comando `ficheiros`.

21.7. **A leitura dos registos** (`armazenamentoLerRegistos`) corre na tarefa de quem pede, sem tranca: pela família e pelo UTC, a atravessar meses, com 0xFF no que não existe, e sem ler o futuro.

## 22. Pendências

22.1. Marcadas no código com `>>> AQUI`:

| N.º | Onde | O quê |
|---|---|---|
| 22.1.1 | `rede.cpp`, `redeConfirmarQueEBase` | confirmar a identidade da Base quando ela tiver a rota de identidade |
| 22.1.2 | `rede.cpp`, a sonda | o código de emparelhamento entre o Mostrador e a sua Base |
| 22.1.3 | `rede_dados.h`, `passwordDoAp` | a password do AP aleatória, gerada no fabrico, antes de haver produto em clientes |
| 22.1.4 | `escrita.cpp`, `escritaAplicar` | a escrita de um dado sem ficheiro, entregue à tarefa dona por uma fila no registo |
| 22.1.6 | `configuracao.cpp` | o pino do botão, e o ecrã a dizer o que acontece se se largar o botão agora |
| 22.1.7 | `armazenamento.cpp`, a espera antes de formatar | na fase da situação do ecra (28.6), a pausa fixa de 1 s antes de formatar pode passar a uma confirmação dele ("já mostrei"); 1 s pode ser pouco para se ler |
| 22.1.8 | `motor_de_energia.cpp`, `motorSomarPeca` | os avisos quarto a quarto à dinheiro, para as tarifas indexadas: o quarto e as três contas, também quando uma lacuna se reparte para trás |
| 22.1.9 | `configuracao.cpp`, `configuracaoRotaRepor`; `sistema.cpp`, `sistemaRotaReiniciar` | uma palavra-passe, ou outro controlo de acesso, para o `/api/repor` e o `/api/reiniciar`; até lá o `/api/repor` só existe em desenvolvimento, e qualquer aparelho da rede de casa pode reiniciar o Mostrador com `autorizado=1` |
| 22.1.10 | `erse.cpp`, `erseRota` | aceitar uma tabela da ERSE nova por POST, que se grava em `FICHEIRO_DA_TABELA_ERSE` e entra no arranque seguinte se for mais recente (o que fica da tabela da ERSE como documento: servi-la já está feito, 25.3.4) |
| 22.1.11 | `base.cpp`, o acesso à Base | a Base recusar um acesso que não esteja configurado para o fazer: é pendência do projeto da Base |

22.2. Por decidir ou por fazer, sem marcador no código:
- 22.2.3. a configuração dos ecrãs ativos e da sua ordem: um parâmetro em lista, com os números dos ecrãs pela ordem escolhida (28.5), na fase dos dados do ecra;
- 22.2.7. os mundos trifásicos do codec_mundo estão por validar em hardware: as tramas e o CRC estão conferidos, mas nenhuma resposta foi vista. Com eles, as séries por fase da agregacao_energia, e a comparação do ΔA+ total com a soma dos ΔA+ das fases, para saber como o contador agrega;
- 22.2.9. por validar em bancada: a linha do `pedirReinicioComLog` só repetida quando não chegou ao ficheiro dos logs (23.7); os dois que a usam, a hora que saltou e o mundo que mudou, não se provocam na bancada (o `REINICIO_POR_OTA` já se usa, 26.5);
- 22.2.11. o motor de energia (e o elétrico, `motor_eletrico.cpp`, com a `VERSAO_DO_MOTOR_ELETRICO`) em WebAssembly, para a página reconstruir um intervalo qualquer no browser, num Web Worker: compila-se o mesmo `motor_de_energia.cpp` (clang, alvo `wasm32`), embute-se num `.h` servido da flash, e confere-se a `VERSAO_DO_MOTOR_DE_ENERGIA` dos dois lados em compilação. A conversão para hora legal (a da relogio) tem de passar a pura também, para ir no mesmo módulo. Entra com a página, que é trabalho à parte, sobre as rotas da ligacao_local (25.3);
- 22.2.12. por validar em bancada na agregacao_energia: uma lacuna repartida (a Base desligada mais de 10 min), o dia típico com horas válidas (a interpolação, a média e a estimativa), e a reconstrução com dias de registos. Pedem dias de registos nos ficheiros, que só existem desde 2026-11-01 20:40 (o anel refaz-se deles a cada arranque): as primeiras horas válidas chegam a 2026-11-03, e as 168 h completas a 2026-11-08. Já visto: a reconstrução a encontrar o primeiro poste nos ficheiros (2026-11-03: 2303 registos em 1,4 s, `duracaoDaReconstrucaoMs`, 11063), a média e a estimativa com valor a partir das primeiras horas válidas (o dia típico a 29 %), e o dia típico sem horas válidas (a média e a estimativa sem valor, o perfil a zero) e refeito a cada quarto. Ensaiado no PC (`ensaios/motor_de_energia/correr.cmd`, ao lado de `inicial` e `reestruturacao`), com o motor compilado para `wasm32` (clang 23) e corrido no Node: a semana constante pelos dois ciclos, a interpolação, o mínimo de 12 horas, a hora incerta, e uma lacuna pelo perfil e a potência constante. A média e a estimativa, que são da tarefa e não do motor, só se veem em bancada. Com a janela cheia, a partir de 2026-11-08, ver o custo do dia típico no `duracaoMaximaCalculoDoDiaTipico` (11084), contra a estimativa de perto de 20 ms (20.1.6.4). E o quarto em vigor com excedente (20.5): com a bancada a exportar, ver o `quartoEmVigorExcedente` (11141) e o `quartoEmVigorCancelado` (11142) diferentes de zero, conferidos contra os brutos (11143 e 11144), e um consumo do princípio do quarto anulado por uma exportação no fim;
- 22.2.13. a RAM interna: mede-se a cada tarefa migrada (a memória livre e a mínima do sistema, a folga de pilha de cada tarefa). Se ficar crítica (com as ligações TLS e o ecrã, que a gastam mais), passam mais estados para a PSRAM (9.1.1). Com a agregacao_eletrica: 82 KB livres de 289 KB (28,5 %), mínima exata 75 KB; a pilha dela com 5 KB livres de 8 KB. Com a ligacao_local: 62 KB livres (21,6 %), mínima exata 44 KB (15,5 %), com o servidor e os sockets (25.9). Com os estados das duas agregações na PSRAM (9.1.1): 91 KB livres (28,9 %). Com o limiar da PSRAM e as pilhas reduzidas (19.6.3, 19.6.4): 87 KB livres em repouso, e os documentos do ArduinoJson acima de 512 B vão para a PSRAM. Com o ecra (28.4): de 89,9 KB para 76,6 KB livres em repouso (a pilha de 6 KB, 4,6 KB estáticos da LovyanGFX e das partículas, e os buffers do DMA), a mínima exata nos 70 KB;
- 22.2.14. a tabela de partições para a flash de 32 MB do produto, antes de haver produto em campo, porque mudar a tabela apaga a flash. Hoje ensaia-se numa de 16 MB, onde um trifásico não chega aos 12 meses de rotativos;
- 22.2.15. por validar em bancada no armazenamento: a reposição total (formata, e apaga também as credenciais do Wi-Fi), uma quarentena, a rotação por idade e por espaço, e a falha da montagem;
- 22.2.17. por validar em bancada na logs: a rotação ao 17.º ficheiro, uma gravação falhada, as mensagens descartadas numa rajada, e uma falta de energia.
- 22.2.18. por validar em bancada na agregacao_eletrica: um excesso no ICP (os dois EVENTO e o disparo previsto), o controlo da exportação, a janela da potência mínima a atravessar a meia-noite, e o trifásico (com 22.2.7): confirmar que o S+ e o S− agregados não são diferentes de zero ao mesmo tempo, e que a aparente total derivada bate com o S+ total, que é a aparente que o ICP conta. Ensaiado no PC (`ensaios/motor_eletrico/correr.cmd`): as médias, os fechos, os extremos, os resumos e os indicadores (com as janelas abertas e os extremos tirados das médias), a curva do ICP, a janela das horas, o dia legal pela fronteira (com os dias de 23 h e de 25 h), o empate entre uma leitura e uma média, e o minuto e os 5 min retomados depois de um reinício;
- 22.2.19. a potência contratada recomendada, para a página (que lê os ficheiros pelo `/api/ler` e pelo `/api/descarregar`, 25.7): a curva do ICP (24.6) corrida sobre as médias de 1 min dos ficheiros, para cada escalão do Quadro 12 da ERSE (1,15 a 20,7 kVA, e 27,6 a 41,4 kVA acima disso), com os disparos simulados por escalão e o tempo em cada faixa entre escalões. Os escalões valem nos dois mundos (há trifásicos de 5,75 kVA); um destino monofásico conta só o total, com o k do monofásico; um trifásico, o total e as fases, que um monofásico não conhece (a simulação dele para um trifásico é otimista). Os percentis ficaram de fora: custavam 1,2 MB de PSRAM por ano;
- 22.2.20. medir o desgaste da flash: o armazenamento conta os blocos escritos por dia, para confirmar em bancada a conta que deixou o elétrico de minuto a minuto (estimativa: décadas, com os 100 000 ciclos da ficha do módulo).
- 22.2.21. na página (sobre as rotas da ligacao_local, 25.3): julgar os cortes pelo ICP. Antes de cada lacuna dos ficheiros elétricos, ver se a aparente das médias de 1 min estava a subir acima do limiar do ICP; os EVENTO do excesso sem fim, quando os houver, reforçam-no. O produto não julga: mostra só o que existe. A página dá também os âmbitos maiores (os 365 dias, reservados na fórmula dos indicadores, ou o que o utilizador escolher), lendo os ficheiros pelo motor elétrico em WebAssembly;
- 22.2.22. o `.existeSe` (6.2.19) nos outros sete mundos: só o monofásico com exportação e V1 foi visto em bancada. No codec_mundo, a verificação em compilação garante que as máscaras batem com as listas (8.5); nas outras tarefas, as máscaras foram revistas uma a uma, mas só se veem com um contador desse mundo. A revisão faz-se com a ferramenta `ferramentas/existencia_por_mundo` (ao lado de `inicial` e `reestruturacao`);
- 22.2.23. o núcleo e a prioridade do ecra: ficou no núcleo 1, com a prioridade 1 (28.3.3). O dia típico da agregacao_energia (11 a 20 ms a cada 15 min, 20.1.6.4) atrasa no máximo um quadro. A reconstrução do arranque (as duas agregações, prioridade 2) para as partículas cerca de 2,5 s (o `intervaloMaximoEntreQuadrosMs`, 19056). Fica por ver se isso incomoda com os ecrãs de dados; se sim, a reconstrução cede o processador entre blocos de registos;
- 22.2.24. o nome mDNS de fábrica do Mostrador: hoje o `nomeMdnsDoMostrador` (4004) vem vazio, e o mDNS desligado de origem. Ou um nome de fábrica (do MAC, como o do AP), ou só o que o utilizador puser na página de configuração;
- 22.2.25. as rotas para pôr um ficheiro na flash e para apagar um ficheiro, com confirmação em dois passos: o primeiro pedido devolve um código de uso único, e só o segundo, com ele, executa. Os ficheiros dos logs ficam só para ler. A configuração pode trocar-se por um ficheiro novo, mas não se grava tal como chega: passa pelo percurso de escrita, valor a valor, num só lote, tudo ou nada e com o reinício, e o `********` num dado ofuscado mantém o valor gravado (25.5.2), para um ficheiro descarregado, editado e enviado de volta não trocar a palavra-passe por oito asteriscos. Entram pela rota `/api/carregar` (26.6), que só aceita os nomes que o Mostrador usa e entrega cada ficheiro ao dono dele; o armazenamento confere um ficheiro de dados e apaga-o se for inválido;
- 22.2.26. o lote de escrita, que passou a 48 itens com o ecra (25.5.3): revê-se quando a tarefa do dinheiro trouxer parâmetros, que podem ter uma estrutura diferente destes.
- 22.2.27. a ota, o lote por percentagem: cada produto tirava do MAC um número de 0 a 99 e só instalava abaixo da percentagem publicada no manifesto. A averiguar se vale a pena; numa frota pequena o desvio é grande;
- 22.2.28. a assinatura do firmware, antes de haver produto em campo: uma assinatura própria (ECDSA, a chave pública no firmware, a imagem assinada no PC) ou o secure boot, que queima eFuses e é irreversível (a averiguar o que implica). Hoje a imagem só tem o HTTPS e o SHA-256 do manifesto: quem controlar o servidor controla a frota. Até lá, o `/api/carregar` só existe em desenvolvimento (26.6), e a palavra-passe do AP dentro do `.bin` publicado (22.1.3) fica pendente com ela;
- 22.2.29. na página: o envio de um `.bin` de firmware escolhido no computador, pelo `/api/carregar` (26.6), com o progresso pelo `bytesGravados` (17014) e o aviso de uma versão abaixo da publicada com a instalação automática ligada (26.3.4); a versão lê-se no browser, na marca (26.2). Enquanto o servidor recebe (perto de 7 s por 1,6 MB, 26.7), não atende mais nada (25.1.1);
- 22.2.31. o servidor do site (27.8): o alojamento, as contas, os tokens, o emparelhamento do lado dele e o endereço de fábrica no `enderecoDoServidorRemoto` (18002), que hoje vem vazio;
- 22.2.32. o identificador da página (o SHA-256 do `.gz`, calculado pelo script que a embute) na passagem a WebSocket, quando a página existir. Até lá, vai a `VERSAO_DO_FIRMWARE`;
- 22.2.33. rever que reposições apagam a `chaveDoTunel` (18001): hoje só a `REPOR_CONFIGURACAO` e a `REPOR_TUDO`, porque quem muda de operador está na mesma casa;
- 22.2.34. um serviço de cópias de segurança da flash, cifradas no próprio Mostrador antes de saírem;
- 22.2.35. a cifra ponta-a-ponta: o bit 0x80 do tipo está reservado no envelope (27.3.4). Fica de fora da primeira versão: quem entrega a página podia alterá-la e roubar a chave;
- 22.2.36. abrir mais rotas ao remoto quando o servidor existir, a começar pelo `/api/ler` e o `/api/ficheiros`, sem os quais não há gráficos à distância. Em cada uma, é acrescentar `ORIGEM_REMOTA` no registo. O `/api/configuracao` só com o papel de dono confirmado no servidor;
- 22.2.37. a assinatura em vez da chave enviada (um par de chaves no Mostrador, e um desafio do servidor em cada ligação), de baixa prioridade: com o endereço fixo (27.2.2), só ajuda se o próprio site for atacado, e aí os dados já estariam expostos;
- 22.2.38. **a RAM interna sob carga simultânea** (27.7.3): a causa está medida e a solução aplicada (19.6.3, 19.6.4): com as quatro cargas e a ota, a mínima exata (8021) passou dos 180 B com falhas aos 65 KB sem falhas. Fica por rever com cada tarefa nova: com o ecrã, a tarefa do dinheiro e a do ambiente, a conta faz-se de novo (27.7.3.14). O `EVENTO` 806 (19.6.2) diz se volta a apertar. Fica por apurar o que parou o envio na única vez em que o túnel se prendeu (27.7.3.15);
- 22.2.39. por validar na ligacao_remota: o comando `remota` da consola, que só compilou (o `caminho=` foi ensaiado pela rota, que usa o mesmo código), e, com o servidor verdadeiro, o `wss://` com pedidos reais (o TLS só foi visto contra um servidor de eco, e os pedidos só por `ws://`). A `PILHA_DA_LIGACAO_REMOTA` pode baixar: gastou 4,6 KB dos 12 KB;
- 22.2.40. **o limiar da PSRAM na bancada longa** (19.6.3, 27.7.3.14.6): falta confirmar que nenhum `malloc` de 512 a 4096 B do core é usado com a cache desligada. Vê-se como um reinício inesperado (a razão do reset e o `AVISO` do arranque anterior): fecha-se ao fim de semanas de bancada sem nenhum, com as gravações e uma ota pelo meio. Se acontecer, procura-se o `malloc` em causa, porque subir o limiar acima dos 2312 B volta a deixar a receção do Wi-Fi na interna (27.7.3.13.2);
- 22.2.41. a `PILHA_DA_CONSOLA` (7,3 KB livres de 8 KB): medi-la com o cabo, com os comandos que mostram todas as tarefas, e reduzi-la se der (19.6.4).
- 22.2.43. o GC9B72 de 360×360, quando chegar (28.2.2): a frequência máxima do SPI, o `invert`, o tempo de um quadro inteiro (estimativa: 26 ms de envio a 80 MHz, mais a PSRAM) e, se não chegar, o envio só da zona que mudou; e a `PILHA_DO_ECRA`, que no 240 gasta 1,8 KB dos 6 KB e pode baixar.
- 22.2.44. o aviso da licença do Nunito (SIL OFL 1.1, `ferramentas/letra_da_hora/OFL.txt`) nas licenças do produto, a página de configuração ou o manual, quando existirem (28.3.4).
- 22.2.45. por validar em bancada, vindos do `esquema.md` antigo: a mudança de hora de 2027-03-28, 01:00 UTC (do inverno para o verão), sem a hora a saltar e sem a regra do verão a divergir, com um `EVENTO` da hora legal a passar a UTC+01:00, o dia de 92 quartos, e uma lacuna da Base pelo meio da mudança repartida como as outras; a Base pelo AP (`BASE_PELO_AP`), que nunca correu; e um contador HAN V0 (`HAN0`, com 22.2.22), que pede hardware.

## 23. Os logs

23.1. **Três peças**, cada uma com o seu papel (`logs.cpp`):

| N.º | Peça | O que guarda | Para que serve |
|---|---|---|---|
| 23.1.1 | fila (64) | as mensagens acabadas de chegar | quem regista (`registarLog`) entrega e continua, sem esperar; cheia, a mensagem perde-se, conta-se no `mensagensDescartadas`, e no fim da rajada regista-se "Mensagens de log descartadas" |
| 23.1.2 | anel (128, RAM interna) | as últimas entradas, carimbadas com o UTC e fundidas | o que ainda não foi para a flash, e as entradas recentes sem ler a flash |
| 23.1.3 | ficheiros (16 × 16 KB) | o histórico, de várias sessões | sobreviver à falta de energia |

23.2. **Fundir**: uma mensagem igual à última entrada (código, valor e nível), a menos de 10 min dela, funde-se nela, e a entrada fica com a data da última. Só enquanto essa entrada não está gravada: depois, a repetição começa uma entrada nova.

23.3. **A gravação**, aos lotes, pelas funções de ficheiro do armazenamento (`armazenamentoAcrescentarAoFicheiro`), com uma abertura, uma escrita e um fecho por ficheiro: o LittleFS só dá os bytes como do ficheiro no fecho, e por isso um corte ou uma falha deixam o ficheiro como estava.
- 23.3.1. a FALHA e o EVENTO gravam-se logo (quando a rajada acaba, ou ao fim de 1 s, e nunca a menos de 1 s do imediato anterior), levando tudo o que estava pendente;
- 23.3.2. o resto de 30 em 30 min; mais cedo com 96 entradas por gravar (3/4 do anel), e logo que o reinício é anunciado;
- 23.3.3. **O que custa a cadência de 30 min**: uma falta de energia, ou um reset que ninguém anunciou, perde até 30 min de DETALHES, NOTAS e AVISOS. Um reset não anunciado é um watchdog, um pânico, ou um reset pelo USB, que também acontece quando se abre a porta série no PC. É o preço de não gastar a flash: 48 gravações por dia, em vez das 288 de uma cadência de 5 min. Decidiu-se assim porque o que mais importa (a FALHA e o EVENTO) se grava logo.
- 23.3.4. **Para mudar**: a cadência é a `LOGS_INTERVALO_NORMAL_MS`, no `logs.cpp`. Encurtá-la perde menos numa falta de energia, mas faz mais gravações por dia. A outra via é gravar também o AVISO logo, ao lado da FALHA e do EVENTO, no `logsGuardar`. Pôs-se de lado porque os avisos podem vir em série (a rede a insistir, por exemplo).

23.4. **Os ficheiros** são `/logs-NNNNNN.bin`, numerados e não mensais (sem hora não há mês), e rodam só por tamanho: ao nascer o 17.º, sai o mais antigo. O teto de 256 KB fica fora da gestão de espaço do armazenamento, que não lhes toca. O formato é da logs, em big-endian: cabeçalho de 16 B (assinatura "LG", versão 2, tamanho do registo, número do ficheiro) e registos de 32 B (millis, UTC, valor, código, repetições, nível, sessão). Um ficheiro cujo cabeçalho não bata não se lê, e a rotação leva-o.

23.5. **A sessão** é o número do arranque contado nos ficheiros: a do último registo gravado, mais um. Sobrevive à falta de energia, ao contrário dos arranques do sistema (19.3). Não se mostra na linha: a mudança de sessão vê-se na coluna da duração, que recomeça perto de zero, e na linha "Arranque".

23.6. **Percorrer** (`logsPercorrer`, com um `FiltroDeLogs`): o anel e depois os ficheiros, do mais recente para trás. O filtro é igual em todos os canais: a sessão, a contar para trás da atual (`sessoesParaTras`, ou `TODAS_AS_SESSOES`), o nível mínimo, `saltar` e `quantos`. O `saltar` e o `quantos` contam-se depois da sessão e do nível. Quem recebe o pedido só traduz os argumentos para o filtro.

23.7. **O "já salvou"** (`logsJaSalvou`): a fila vazia e o anel todo nos ficheiros; sem flash, sim; com a montagem por decidir, não. Entra na `sistemaReinicioTodosJaSalvaram()`. O sistema marca na RTC, ao reiniciar, se os logs tinham salvo; a linha que o `pedirReinicioComLog` guarda na RTC só se volta a registar no arranque seguinte quando não tinham.

## 24. A agregação elétrica

24.1. **O que faz** (`agregacao_eletrica.h`): lê do codec_mundo a tensão de cada fase, a aparente de cada série e a potência ativa, e entrega-as ao motor elétrico (`motor_eletrico.h`, puro, ensaiado no PC). Os canais são os do codec_mundo: no monofásico, a tensão é a L1 e a aparente e a ativa são o total; no trifásico há tudo. A tensão não tem total.

24.2. **Os ficheiros**: um registo por minuto com as médias (a tensão quadrática, a aparente aritmética), e um por 5 min com os extremos das leituras, em famílias separadas. A tensão vai em décimas de V num `uint16`, a aparente em VA num `uint32`, como o codec_mundo as dá. Gravar de minuto a minuto faz um corte perder no máximo um minuto de médias.

| N.º | Família | Intervalo | Conteúdo | B | MB por ano |
|---|---|---|---|---|---|
| 24.2.1 | mono-eletrico (2) | 1 min | V, S | 6 | 3,15 |
| 24.2.2 | tri-eletrico (3) | 1 min | V1–V3, S1–S3 | 18 | 9,46 |
| 24.2.3 | mono-extremos (4) | 5 min | Vmin, Vmax, Smax | 8 | 0,84 |
| 24.2.4 | tri-extremos (5) | 5 min | Vmin/Vmax ×3, Smax ×3, Smax agregado | 28 | 2,94 |

- 24.2.5. No trifásico, a aparente total de um minuto é a soma das médias das fases, e não se guarda: refaz-se ao ler. O Smax agregado é o das leituras da aparente agregada, e não a soma dos máximos das fases, que podem ter acontecido em instantes diferentes.
- 24.2.6. Um intervalo fecha quando todos os canais de que depende já mostraram uma leitura depois do fim dele, ou, no máximo, quando o relógio passa o fim do intervalo seguinte. Uma média com menos leituras do que o `minimoDeAmostrasPorMedia` (0 de fábrica: as que houver) fica sem valor. O parâmetro é só desta tarefa: a energia sai de totalizadores e não precisa dele.

24.3. **Os resumos dos dias**: um por dia legal, num anel de 31 em PSRAM (~11 KB): por canal, os extremos (com o instante e a origem), as somas das médias de 1 min, os minutos com média e os intervalos com extremos. Recebem os minutos e os extremos que fecham em regime, e no arranque os dos ficheiros.

24.4. **A reconstrução** lê os ficheiros dos últimos 30 dias legais: primeiro os extremos, depois as médias. O dia legal de cada registo sai da fronteira do dia em curso (`DiaLegalEmCurso`): a hora legal só se pergunta quando um registo passa a meia-noite seguinte, que a `motorMeiaNoite` dá certa também nos dias de 23 h e de 25 h. Com dois dias de registos, 0,9 s (`duracaoDaReconstrucaoMs`, 15063).
- 24.4.1. **O que fica a meio num reinício anunciado**: com o `vaiReiniciar()`, a tarefa entrega ao armazenamento o registo do minuto e o dos 5 min que vão a meio, nas posições deles dos ficheiros de sempre, e diz que já salvou (`agregacaoEletricaJaSalvou`, 19.2.3). Se o intervalo fechar antes do reinício, o registo final escreve por cima. No arranque seguinte, um registo do intervalo em curso só pode ser um destes parciais: não entra nos resumos, e o motor retoma-o (`eletricoRetomarMinuto`, `eletricoRetomarExtremos`). Os extremos continuam exatos; a média parcial do minuto entra como uma leitura, e as seguintes juntam-se-lhe. Se o intervalo já passou, o parcial fica como o registo dele. Na falta de energia e nos resets que ninguém anuncia, perde-se o que vai a meio.
- 24.4.2. **Cada minuto entra também como extremo adaptado** (`eletricoExtremosDoMinuto`), sem contar no tempo conhecido: a mínima é a menor dos extremos e das médias, e a máxima a maior. Com extremos no intervalo quase nunca muda nada (uma média não passa as leituras que a fazem); sem eles, como o intervalo que um corte perde, preenche o buraco. Num empate, fica o mais recente; no mesmo segundo, a leitura ganha à média, para ficar o instante exato.
- 24.4.3. O último minuto gravado (`ultimoRegistoAntesDoArranqueEmUtc`, 15066) diz até quando o Mostrador esteve vivo. Os âmbitos maiores são da página (22.2.21): um ano de registos de um trifásico são ~12 MB a ler no arranque.

24.5. **Os indicadores**: hoje (desde a meia-noite legal) e os últimos 30 dias legais, com hoje incluído até agora, saídos dos resumos. Numeram-se por `numeroDoIndicadorEletrico(âmbito, série, indicador)`: o âmbito de 200 em 200 a partir de 15200 (hoje no 15200, os 30 dias no 15400, e o 15600 reservado para os 365 dias), a série de 40 em 40. Recalculam-se a cada passagem.
- 24.5.1. tensão: a mínima e a máxima das leituras, cada uma com nascimento (o instante dela, mostrado na hora legal) e origem (`OrigemDoValor`: medido, de uma leitura deste arranque; reconstruído, de um extremo do ficheiro, com o início do intervalo de 5 min como instante; reconstrução adaptada, de uma média de 1 min, um valor indireto); a média quadrática das médias de 1 min; o tempo conhecido de cada uma, em % da janela.
- 24.5.2. aparente: a máxima das leituras, com nascimento e origem; a média aritmética; o tempo conhecido das duas.
- 24.5.3. A mínima e a máxima contam também com os 5 min ainda abertos: uma leitura nova aparece logo. A média e o tempo conhecido contam só o que fechou.
- 24.5.4. Os nomes vão por âmbito, grandeza, estatística e fase, com a origem no fim: `hojeTensaoMinimaL1` (15240), `ultimos30DiasTensaoMinimaL1Origem` (15441), `ultimos30DiasTempoConhecidoAparenteMaxima` (15423). Os grupos são por série: `hoje_agregado` e `ultimos30dias_agregado` (a série agregada, só da aparente), e `hoje_l1` a `_l3` (a tensão e a aparente de cada fase).

24.5.5. **Os períodos**: cada intervalo diz-se do primeiro ao último segundo (18.7). Os fechados: `ultimoMinutoFechadoInicioEmUtc` e `…FimEmUtc` (15020 e 15028), `ultimosExtremosFechadosInicioEmUtc` e `…FimEmUtc` (15030 e 15041). Os que estão a ser calculados, na situação: `minutoAbertoInicioEmUtc` e `…FimEmUtc` (15011 e 15012), `extremosAbertosInicioEmUtc` e `…FimEmUtc` (15013 e 15014). O início de cada âmbito: `hojeInicioEmUtc` (15015) e `ultimos30DiasInicioEmUtc` (15016).

24.6. **O ICP**: a curva de disparo do DEF-C44-506 (E-REDES, JUL 2020, anexo B1), Tdisp = Q / (S / Slimite − k), corrida sobre as leituras. Só conta acima de k × Slimite; o contador de tempo sobe com o tempo entre leituras e volta a zero logo que se desce.
- 24.6.1. O total conta contra a potência contratada; no trifásico, cada fase também, contra o maior de contratada/3 e SPMF/k.
- 24.6.2. A aparente é a derivada do codec_mundo (`potenciaAparente`, 1005, e as das fases, 1006 a 1008), que existe em qualquer versão do HAN. Com o controlo da exportação desligado, uma série com a ativa negativa (`potenciaAtiva`, 1001 a 1004: a injetar) conta como zero; ligado, conta nos dois sentidos.
- 24.6.3. Os parâmetros (Q = 50, k = 1,2 no monofásico e 1,3 no trifásico, SPMF = 0, o controlo da exportação desligado) são os de fábrica do documento. O distribuidor pode tê-los mudado no contador e não há como os ler: ficam como parâmetros para se acertarem à mão. Os períodos de gestão da procura ignoram-se: o limite é sempre a contratada.
- 24.6.4. Por série: `emExcessoNoIcp` e `disparoDoIcpPrevistoEmMs` (pela idade, "daqui a x"). O ecrã lê os booleanos e decide.
- 24.6.5. O excesso e o fim dele são EVENTO, gravados logo, antes de o ICP abrir. Julgar se um corte foi o ICP é da página (22.2.21).

24.7. **A potência ativa mínima do dia**: a mínima das leituras da ativa, com sinal, entre duas horas legais dos parâmetros (03:00 às 04:59 de fábrica, com as duas horas incluídas e a passagem pela meia-noite). Conta uma leitura quando ela e o agora estão dentro da janela; a primeira de cada janela recomeça a conta, e até lá fica a anterior. Não vai para a flash: no arranque, reconstrói-se dos dois últimos dias das médias de 1 min da aparente (uma aproximação por cima), com a origem «reconstrução adaptada»; uma leitura medida menor passa-a a medida. O `aMedirPotenciaAtivaMinimaDoDia` diz se a janela está aberta.

## 25. A ligação local e a API

25.1. **O que faz** (`ligacao_local.h`): é a porta de entrada local. O servidor é o `esp_http_server` do ESP-IDF, no porto 80, em todos os endereços: serve o AP e a rede de casa sem os distinguir. Corre numa tarefa só dele (`httpd`: 8 KB de pilha, prioridade 1, núcleo 0), onde as rotas de todas as tarefas correm. A tarefa ligacao_local só vigia, de segundo a segundo: arranca o servidor quando o `apNoAr` (4005) fica verdadeiro, tenta de novo de 5 em 5 s se falhar, e anuncia o serviço `http` no mDNS quando o `mdnsNoAr` (4008) o está. O mDNS é só o nome: o servidor responde pelo IP sem ele.
- 25.1.1. Um pedido de cada vez. A resposta junta-se num buffer de 4 KB na PSRAM e sai aos pedaços (`Transfer-Encoding: chunked`); quando a rota diz o tamanho (um ficheiro), sai com o `Content-Length`, com os cabeçalhos escritos à mão, e o browser mostra o progresso.
- 25.1.2. Um envio que falha não pára a rota: o resto deita-se fora, e no fim a ligação corta-se, para quem recebe ver a resposta incompleta. Os envios e as receções esperam no máximo 10 s; há 4 sockets, e o mais antigo cede o lugar.
- 25.1.3. Os dados: o servidor (`situacaoDoServidor`, 16001, a `tentativasDeArranqueDoServidor`, 16002, o `servicoAceiteNoMdns`, 16003, sem valor sem mDNS, e a pilha do servidor, 16004 e 16005) e os pedidos (16006 a 16012: atendidos, interrompidos, o último pela idade, o caminho dele sem a consulta, que pode levar uma palavra-passe, o código, a duração e a duração máxima). Os contadores mudam na tarefa do servidor, debaixo de um spinlock; a ligacao_local copia-os e publica-os a cada segundo, e só ela publica (4.2).

25.2. **O registo das rotas** (`rotas.h`, módulo genérico): cada tarefa regista as suas no `Iniciar()` dela, com os métodos e as origens que aceita (`ORIGEM_LOCAL`, `ORIGEM_REMOTA`), como os comandos da consola. As portas (a ligacao_local e a ligacao_remota) só procuram o caminho e servem; a ligacao_local fica no fim da tabela do `mostrador.ino`, para todas as rotas estarem registadas antes de o servidor subir.
- 25.2.1. **O acesso muda-se numa linha**: um dado, pela `.leitura` e pela `.escrita` da linha dele, pelos canais que o pedido traz (`API_LOCAL` e `CFG_LOCAL` na porta local; `API_EXTERNA` e `CFG_REMOTA` no túnel); uma rota que não é de dados, pelas origens com que a dona a regista. Por omissão nada é remoto.
- 25.2.2. Uma rota "só em desenvolvimento" não existe sem `FIRMWARE_EM_DESENVOLVIMENTO`.
- 25.2.3. Os erros saem todos da mesma forma, `{"erro": {"codigo": 404, "descricao": "…"}}`, com o código HTTP: 400 argumentos, 403 origem, 404 rota ou recurso, 405 método, 409 em conflito (uma atualização em curso), 413 corpo grande, 422 ficheiro ilegível, 429 a fila do túnel cheia (27.5), 502 e 504 a Base, 503 sem memória ou sem flash. O código só se escolhe antes do primeiro byte; um erro a meio corta a ligação. Um argumento recusado diz o que se aceita e o que veio (`erroDoArgumento`: `ocultar: 0|1 (veio «sim»)`, ou `(não veio)`); os da logs também na consola. Um segundo `?` no endereço recusa-se logo na porta, com a explicação de que os argumentos se separam com `&`; vê-se antes de descodificar, para um `%3F` (num caminho da Base, por exemplo) continuar a passar.
- 25.2.4. O `/api` devolve a lista das rotas que a origem do pedido pode usar, cada uma com os métodos, as origens, o que faz (`descricao`) e os argumentos que aceita (`argumentos`: o nome, os valores e o que faz). A dona escreve-os ao registar a rota, numa lista ao lado da função que os lê (`ArgumentoDaRota`).
- 25.2.5. **Só o `/api/descarregar` descarrega ficheiros do produto**: a resposta leva o `Content-Disposition`, que faz o browser gravá-la como ficheiro na pasta das transferências, e o `Content-Length`. As outras rotas mostram, em JSON ou em texto, e o browser abre-as numa página.
- 25.2.6. **O texto**: as rotas que se leem de seguida aceitam `formato=texto`, e escrevem o mesmo texto que a consola, pelas mesmas funções, que escrevem para um `Print` (a `Serial`, ou a resposta, pela `TextoDaRota`): o `/api/estados` e o `/api/configuracao` (o `estados` da consola, `publicadorEscreverTarefaEmTexto`), o `/api/logs` e o `/api/ficheiros`. O `/api` também (`rotasListarEmTexto`), embora não tenha comando na consola: cada rota com os métodos e as origens, a descrição por baixo, e cada argumento com os valores ao lado do nome e o que faz na linha seguinte. Como não é uma rota registada, o `formato` confere-se no `rotasServir`, com o mesmo erro das outras.

25.3. **As rotas**:

| N.º | Caminho | Métodos | Origens | Dona | O quê |
|---|---|---|---|---|---|
| 25.3.1 | `/api/estados` | GET | local, remota | publicador | os dados pelo canal de consulta (25.4) |
| 25.3.2 | `/api/configuracao` | GET, POST | local | publicador | os parâmetros pelo canal de configuração; o POST grava (25.5) |
| 25.3.3 | `/api/logs` | GET | local, remota | logs | os logs, em JSON ou em texto (25.6) |
| 25.3.4 | `/api/erse` | GET | local | erse | a tabela da ERSE, para ver: a em uso, ou `origem=codigo`; para a guardar, o `/api/descarregar` (25.7.2) |
| 25.3.5 | `/api/ficheiros` | GET | local | armazenamento | a lista dos ficheiros e o espaço (25.7) |
| 25.3.6 | `/api/descarregar` | GET | local | armazenamento | um ficheiro inteiro (25.7) |
| 25.3.7 | `/api/ler` | GET | local | armazenamento | os registos de uma família, em binário (25.7) |
| 25.3.8 | `/api/reiniciar` | POST | local | sistema | `autorizado=1`, com o motivo `REINICIO_POR_ROTA` |
| 25.3.9 | `/api/repor` | POST | local, só em desenvolvimento | configuracao | `ambito=rede\|configuracao\|total` |
| 25.3.10 | `/api/base` | GET, POST | local | base | um pedido à Base, `caminho=/api/data`, devolvido com o código e os bytes dela; o POST leva o corpo |
| 25.3.12 | `/api/carregar` | POST | local, só em desenvolvimento | ota, por agora | um ficheiro para o produto, `nome=firmware….bin`; o firmware instala-se logo (26.6) |
| 25.3.13 | `/api/ota/instalar` | POST | local | ota | instala já a versão descarregada (26.5) |
| 25.3.14 | `/api/remota` | GET, POST | local | ligacao_remota | `caminho=` serve uma rota como se viesse pelo túnel; por POST, `acao=ativar\|desativar` (27.4) |
| 25.3.15 | `/api/ecra/adormecer` | POST | local, só em desenvolvimento | ecra | `autorizado=1`: adormece o painel, para ensaiar a deteção de um painel reiniciado (28.2.4) |

25.3.11. O `/api/reiniciar` e o `/api/repor` respondem primeiro e só depois pedem o reinício: a espera mínima do sistema (19.2.1) dá tempo à resposta de sair.

25.4. **`/api/estados`**: o `estados` da consola do outro lado da porta (`publicador.h`, genérico). Os argumentos são os da consola: `tarefa=rede`, ou `numeros=4013,4008` (até 64); `ocultar=1`; `grupo=hoje`; e `forma=compacta|descritiva` (por omissão, a descritiva). Com `formato=texto`, sai o texto da consola, e o `tempo=` passa a ser o da consola (`idade|instante|iso`, a forma dos nascimentos). Sai cada dado com o canal do pedido na `.leitura`, com a ofuscação desse canal (10.3). No topo, sempre, o `agoraEmMs` e o `agoraIso` (a hora legal do Mostrador, `null` sem hora): sem o agora, um instante cru não se lê. Cada tarefa sai de uma fotografia só (9.1), na PSRAM.
- 25.4.1. **A compacta**: o número e o valor, para programas que leem muitos valores e muitas vezes.
  ```
  {"agoraEmMs": 5123456, "agoraIso": "2026-11-05T14:03:35+00:00",
   "valores":      {"4013": -59, "108": 2388, "110": null},
   "nascimentos":  {"108": 5117000},
   "inexistentes": [110]}
  ```
  Sem valor sai `null`. O que não existe no contador sai também a `null` nos valores, e é a lista `inexistentes` que o distingue; com `ocultar=1` não sai de todo. Os valores e os nascimentos vão em objetos separados, para cada valor ter sempre a mesma forma. Os tempos saem pelo instante cru, e com `tempo=iso` pela hora ISO (os instantes, os UTC e os nascimentos; as durações ficam em ms). As fotografias das tarefas pedidas tiram-se todas antes de escrever, para as três partes baterem.
- 25.4.2. **A descritiva**: uma lista `dados`, com, por dado, o número, o nome, a tarefa, o rótulo, o grupo, o tipo, os elementos (numa lista ou num texto), a unidade e as casas, o `ofuscado`, o `existe`, o `valor` (o do JSON, `null` sem valor), o `texto` (como a consola o escreve), e nos dados de tempo a forma (`tempo`) e o `valorIso`; nos dados com nascimento, o `nascimentoEmMs` e o `nascimentoIso`. A ISO é `null` sem hora legal.
- 25.4.3. Sai aos pedaços, dado a dado. Medido em 2026-11-05, num monofásico: todas as tarefas na descritiva, 995 dados e 257 KB em 0,45 s; a agregacao_energia, 162 KB em 0,3 s na descritiva e 12 KB em 0,1 s na compacta.

25.5. **`/api/configuracao`**: o GET é o mesmo publicador pelo canal de configuração (`CFG_LOCAL`), com o que a página precisa para o formulário: o `alteravel` (o canal na `.escrita`), o `guardado`, o âmbito da reposição, a ajuda, a restrição (mínimo e máximo, comprimentos, caracteres, IP) e, nas opções, a lista com o texto e o rótulo.
- 25.5.1. O POST grava um lote, com o corpo em JSON (até 128 B por item do lote, 6 KB): `{"4009": "Casa", "15002": 21}`. As chaves são números, e os valores vêm na forma da compacta e dos ficheiros: os números na escala do campo, as opções pelo texto (`escritaAcrescentarJson`). Tudo ou nada (11.3), e o produto reinicia (11.4). Responde `{"gravados": 1, "nota": "a reiniciar para aplicar"}`.
  - 25.5.1.1. **Grava-se só por POST, e não pelo endereço** (decidido). Um GET que gravasse podia correr sem querer: o Chrome pré-carrega a sugestão do histórico enquanto se escreve na barra, e qualquer página aberta no browser pode pedir um endereço da rede local (uma imagem, por exemplo); e as palavras-passe ficariam no histórico em claro. Ponderou-se um `/api/configurar` por GET em dois passos (validar e mostrar, e gravar só com um código de confirmação de uso único e 60 s), e ficou de fora: para mudar à mão há o `configurar` na consola, e a página de configuração (10.5) usará o POST.
- 25.5.2. O `********` num dado que o canal ofusca quer dizer "mantém o que está gravado": não entra no lote. Assim o que se leu pode voltar sem trocar uma palavra-passe por oito asteriscos. Um lote só com isso responde `"gravados": 0, "nota": "nada mudou"`, e não reinicia.
- 25.5.3. **O lote é de 48 itens** (`NUMERO_MAXIMO_DE_ITENS_POR_LOTE`), na PSRAM: cada lote aplicado reinicia o produto, e por isso uma gravação inteira tem de caber num só. Com os do ecra há perto de 35 parâmetros; cada item custa 136 B (6,5 KB o lote). A lista dos ecrãs escolhidos (28.5) é um item só. Revê-se quando entrarem os parâmetros do dinheiro.

25.6. **`/api/logs`**: os filtros da consola (`sessao`, `nivel`, `quantos`, `saltar`), pela mesma `logsFiltroDosArgumentos` (14.2, 23.6). Em JSON, uma lista `logs`, cada entrada com o `instanteEmMs`, o `utc` e a `iso` (`null` sem hora), o nível, o código, o nome, o valor, a tradução (`null` sem tradutor), as `ocorrencias` e a sessão. Com `formato=texto`, as linhas da consola, para ler no browser.

25.7. **Os ficheiros** (o armazenamento):
- 25.7.1. `/api/ficheiros`: cada ficheiro da raiz com o tamanho, o `numeroDeFicheiros`, o total em bytes, e o espaço: `flashTotal`, `flashLivre` e `flashLivrePercentagem`, em décimas de %, pela mesma conta do 7006, com o `flashLivreTexto` ao lado ("98.9 %"), como o `texto` da descritiva. O comando `ficheiros` da consola escreve o mesmo, com a percentagem livre, e é esse texto que sai com `formato=texto`.
- 25.7.2. `/api/descarregar?nome=energia-2026-11.bin`: o ficheiro inteiro e cru, com o `Content-Length`. O tamanho fixa-se no primeiro pedaço: o mês corrente cresce enquanto se descarrega. Saem os registos e as quarentenas deles, os logs, a tabela da ERSE e o `ota.json`; os temporários não. Os ficheiros da configuração (o `/configuracao.json` e o que nasça dele, um temporário ou uma quarentena) passam pela configuracao (`configuracaoDescarregar`): saem no mesmo formato, com os dados que o canal ofusca a `********`; um que não se leia como JSON não se pode ofuscar, e não sai (422).
  - 25.7.2.1. `formato=texto` num ficheiro dos logs dá-o traduzido, `logs-NNNNNN.txt`, com as linhas da consola, do mais antigo para o mais recente (`logsDescarregarEmTexto`, da logs, que é a dona do formato). Duas passagens: a primeira conta os bytes do texto, a segunda envia-o com esse `Content-Length`, sem o guardar inteiro em memória. Medido: 512 registos, 56 KB em 1 s.
  - 25.7.2.2. `nome=tabela_erse.json` é a gravada na flash; com `origem=codigo`, a do firmware, que não é um ficheiro e vem da erse.
- 25.7.3. `/api/ler?familia=energia&desde=<UTC>&quantos=N`: os registos seguidos de uma família, sem cabeçalho, desde o limite desse UTC, a atravessar meses e sem ler o futuro, pela `armazenamentoLerRegistos`; o que não existe vem a 0xFF. A família vai pelo texto da `FamiliaDeRegisto`; as quantidades contam-se em registos, até 65535.

25.8. **O acesso à Base** (a base): a rota `/api/base` e o comando `base` na consola (`base caminho=/api/data`, ou `metodo=post corpo=...`). Corre na tarefa de quem pediu, que espera até 6 s; o pedido entra na fila da tarefa base como os outros. Na consola, o corpo da resposta corta-se em 1 KB, e diz-se. O corpo do POST na consola não pode levar aspas, porque a consola as come (14.1).

25.9. **A memória**, medida em 2026-11-05: o servidor usou 4,8 KB da pilha de 8 KB (com a descritiva de todas as tarefas, um descarregamento e os logs), e a tarefa que vigia 1,5 KB dos 4 KB. A RAM interna livre desceu de 82 KB para 62 KB (21,6 %), com a mínima exata nos 44 KB (15,5 %): o servidor, a pilha dele, os sockets e os documentos do ArduinoJson de cada valor, que vão para a interna (22.2.13).

## 26. A ota

26.1. **O que faz** (`ota.h`): as atualizações do firmware, e as duas partições de aplicação (`app0` e `app1`), que são dela. O LittleFS é do armazenamento (21); o `ota.json` da ota passa pelas funções de ficheiro dele, como o `configuracao.json`. Verifica uma vez por dia o manifesto, descarrega a versão nova para a partição inativa, instala-a na hora marcada ou por ordem, e confirma-a depois do arranque, ou volta à anterior.

26.2. **A marca do firmware**: o descritor da imagem (`esp_app_desc_t`) leva a versão das bibliotecas do Arduino (`arduino-lib-builder`), e não a nossa. Por isso cada firmware leva a `OTA_MARCA`, um padrão seguido da `VERSAO_DO_FIRMWARE`. Uma imagem sem a marca não é do Mostrador e recusa-se. É por ela que se lê a versão de uma imagem, num fluxo ou numa partição. O padrão só existe uma vez na imagem: quem procura usa o da própria marca.

26.3. **A verificação**:
- 26.3.1. Num segundo do dia em UTC tirado do MAC (`horaUtcDaVerificacaoMs`, 17005), para espalhar a frota pelo dia inteiro. Só com a `verificacaoAutomatica` (17003), a STA ligada e hora. Numa falha que pode passar sozinha (sem rede, a ligação, um erro HTTP, a descarga cortada), tenta-se de novo de 15 em 15 min, até quatro vezes; depois, só no dia seguinte.
- 26.3.2. **O manifesto** é o `enderecoDasAtualizacoes` (17002), por HTTPS com os certificados do core: `{"version": "0.0.2", "url": "https://…/firmware….bin", "sha256": "…"}`. O endereço tem de ser o do ficheiro em bruto (`raw.githubusercontent.com`), e não a página do GitHub, que devolve HTML.
- 26.3.3. **Só para a frente**: só se instala uma versão maior do que a em execução, comparada número a número. Um downgrade publica-se com um número maior. Uma versão retirada do manifesto deixa de se instalar.
- 26.3.4. **A descarga** vai para a partição inativa, à medida que chega. Antes de apagar o que quer que seja, confere-se o cabeçalho (o byte `0xE9`, o chip ESP32-S3 e o descritor da aplicação). No fim, o tamanho, o SHA-256 do manifesto, a marca com a versão do manifesto, e a imagem pelo `esp_ota_end`. A imagem descarregada não muda de partição: fica à espera, e aguenta um reinício (a versão lê-se na partição, pela marca). Uma versão carregada à mão, mais antiga do que a publicada, é substituída na verificação seguinte, a não ser que a instalação automática esteja desligada.
- 26.3.5. Na consola, `ota verificar` verifica e descarrega já, e `ota instalar` instala já a versão descarregada.

26.4. **A confirmação**: a imagem nova arranca por confirmar. O Arduino confirmava-a sozinho no arranque; a ota diz-lhe que não (`verifyRollbackLater`) e confirma-a ela, quando estão cumpridos todos estes critérios, pela ordem da lista `CriterioDaConfirmacao`. O primeiro em falta vê-se no `criterioEmFalta` (17021).

| N.º | Critério | Prova-o |
|---|---|---|
| 26.4.1 | as primeiras gravações válidas deste arranque: um poste de energia e um minuto elétrico com valor, gravados. Provam que os dados chegaram, foram processados e ficaram na flash, e chegam em poucos minutos (até 5 min o poste, perto de 2 min o minuto) depois de a Base responder. O enchimento a 0xFF não lhes toca. As agregações não mudam: a ota lê o que elas e o armazenamento já publicam | o `ultimoRegistoDeEnergiaEmUtc` (7023) com valor; e o `ultimoMinutoTensaoL1` (15021) ou o `ultimoMinutoAparente` (15024) com valor (só se publicam ao vivo), com o `ultimoMinutoFechadoInicioEmUtc` (15020) igual ao `ultimoRegistoDeMonoEletricoEmUtc` (7029), ou ao `ultimoRegistoDeTriEletricoEmUtc` (7032): o minuto gravado é o que teve valor, e não um anterior a 0xFF |
| 26.4.2 | a hora | a `situacaoDaHora` (3001), confirmada ou sem confirmação |
| 26.4.3 | a flash montada | a montagem do armazenamento |
| 26.4.4 | o servidor local no ar | a `situacaoDoServidor` (16001) |
| 26.4.5 | o mundo apurado | o `mundoApurado` (9001) |
| 26.4.6 | a Base a dar leituras válidas | pelo menos 10 `pedidosDeDadosRespondidos` (2005), o `ultimoCodigoDosDados` (2007) a 200, o `contadorEmSilencio` (2008) a falso, e a `energiaImportada` (2) com um nascimento deste arranque |
| 26.4.7 | todas as tarefas vivas | o `estadoAtualizadoEmMs` de cada tarefa registada, dentro de três cadências e 10 s |

- 26.4.8. **A Base é obrigatória**: é a peça basilar do produto. Se em 45 min (`confirmacaoAteEmMs`, 17020) não estiverem todos cumpridos, a ota volta à partição anterior pelo reinício do sistema (`LOG_OTA_NAO_CONFIRMADA`, com o critério em falta). Volta pelo `esp_ota_mark_app_invalid_rollback`, que marca a imagem em execução inválida e deixa a anterior no estado que tinha; o `esp_ota_set_boot_partition` fazia da anterior uma imagem nova, por confirmar, e podia saltar-se de partição em partição.
- 26.4.8.1. **Um reinício pedido por outro durante a confirmação** (um parâmetro gravado, a rota de reinício): o gestor de arranque voltaria à anterior. Por isso a ota entra nos que salvam antes do reinício (`otaJaSalvou`, 19.2.3): com o reinício anunciado, avalia os critérios. A regra é uma só: confirma-se só com todos cumpridos, as primeiras gravações incluídas. Com todos, confirma antes de reiniciar; com algum em falta, regista o `AVISO` 1710, "Confirmação interrompida", com o critério em falta, e a `situacaoDaOta` (17006) passa a "A reverter".
- 26.4.8.2. Num reinício sujo (um crash, uma falta de energia) não há aviso antes: o primeiro sinal é o `AVISO` 1705, "Versão nova revertida", no arranque seguinte.
- 26.4.9. **Nunca à primeira**: no arranque seguinte, a versão que voltou atrás conta uma falha (`versaoQueFalhou`, 17026, e `falhasDaVersao`, 17027). Tenta-se outra vez no dia seguinte, sem a descarregar de novo. À terceira, fica posta de parte. O carregamento à mão ignora isto. Uma versão que acaba por ser confirmada apaga as falhas dela: provou que funciona neste produto.

26.5. **A instalação**: muda a partição de arranque, escreve no `ota.json` a versão e a partição pendentes e a origem dela, e pede o reinício com `REINICIO_POR_OTA`. Faz-se por ordem (`/api/ota/instalar`, `ota instalar`) ou, com a verificação e a `instalacaoAutomatica` (17004) ligadas, na `horaDaInstalacao` (17001, hora legal, de fábrica às 20). Se a imagem chegar já dentro dessa hora, instala nela. O ecrã lê a `versaoDisponivel` (17011, sem valor sem versão nova), a `situacaoDaOta` (17006) e a `instalacaoMarcadaParaEmMs` (17013).
- 26.5.1. **A origem** (`origemDaImagem`, 17018, e `origemDaOutraParticao`, 17024): pela internet, carregada à mão, ou por cabo. O `ota.json` guarda a origem de cada partição, com a versão, escrita quando a imagem chega (no fim da descarga) e ao instalar: no máximo duas escritas por dia, que o LittleFS espalha pela partição. Sem registo para essa partição e essa versão, foi por cabo. Uma imagem em execução sem estado foi gravada por cabo: se o `ota.json` tiver para ela uma origem antiga com a mesma versão, corrige-se para "por cabo" nesse arranque.
- 26.5.1.1. **O estado e a origem mostram-se separados**, porque o gestor de arranque só conhece o percurso de arranque: diz "Sem estado: nunca arrancou pela ota" tanto a uma imagem gravada por cabo como a uma descarregada que ainda não se instalou (a ota só a entrega ao gestor ao instalar). Na imagem em execução, sem estado é sempre cabo, que apaga o `otadata`.
- 26.5.2. **O `ota.json`** tem tamanho fixo: a versão e a partição pendentes, a origem das duas partições, e a última versão que falhou, com as falhas. A rotação nunca lhe toca.
- 26.5.3. **As versões das duas partições**: `versaoEmExecucao` (17016) e `versaoNaOutraParticao` (17022), lado a lado no grupo `particoes`. A primeira é a mesma `VERSAO_DO_FIRMWARE` do `versaoDoFirmware` (8001), para se compararem as duas imagens sem sair da tarefa ota; a segunda lê-se na partição, pela marca (26.2).

26.6. **O carregamento** (`/api/carregar`, só em desenvolvimento até 22.2.28): o corpo é o ficheiro, e o `nome=` diz o que é. Só se aceitam os nomes que o Mostrador usa; hoje só o firmware, `firmware….bin`, que vai direto para a partição inativa pelas mesmas verificações da descarga (26.3.4), sem o SHA-256, e se instala logo. Corre na tarefa do servidor, e entrega o resultado à tarefa ota, que instala. Com a imagem em execução por confirmar, ou com uma descarga em curso, responde 409.

26.7. **Medido** em 2026-11-06: o manifesto por HTTPS em menos de 1 s; um carregamento de 1,6 MB em 6,7 s; a confirmação com a Base (com o mínimo de 5 min que vinha antes do 26.4.1); e o regresso à anterior por um reinício antes de confirmar, com a falha contada e a origem mantida. Pela internet, com a 0.0.2 no GitHub: a descarga, com a outra partição logo à vista; a instalação forçada (`ota instalar`) e a da hora marcada (com a `horaDaInstalacao`, 17001, na hora em curso: instalou-se logo que houve hora); o primeiro quarto válido (26.4.1), com o arranque às 19:45, o quarto das 20:00 às 20:15 e a confirmação às 20:15:24; e os dois ramos do 26.4.8.1 (com os critérios cumpridos, confirmou 1 s antes do reinício; sem hora, o `AVISO` 1710 antes e o 1705 no arranque seguinte, e a versão abortada não voltou a instalar-se). Depois, a origem da outra partição (17024) à vista logo a seguir à descarga, e a 0.0.2, com duas falhas de ensaios anteriores, confirmada às 22:15:10 com as falhas apagadas (26.4.9). Com as primeiras gravações (26.4.1): o arranque às 22:39:58 e a confirmação às 22:45:18, 5:20 depois, à espera do poste das 22:45; antes, a confirmação pelo quarto inteiro levava 26 a 30 min. E a regra única do 26.4.8.1: com as gravações aos 1:41, a confirmação antes do reinício pedido; sem elas, aos 28 s, o `AVISO` 1710 com o critério pelo nome e o 1705 no arranque seguinte. E a origem corrigida depois do cabo (26.5.1): a 0.0.1 gravada por cabo na app0, que o `ota.json` dava como carregada à mão, aparece como "Gravada por cabo" na outra partição, com a 0.0.2 confirmada na app1 em 2 min. A terceira falha (26.4.9): três ciclos de instalar e reiniciar aos 25 s, o `AVISO` 1707 à terceira, e depois o manifesto com "Versão posta de parte" e o `ota instalar` recusado. O prazo esgotado (26.4.8), com a Base afastada pelo `enderecoDaBase` (4027) num endereço que não existe: o 1706 aos 45:01 e o regresso à 0.0.1, que no primeiro ensaio ficou por confirmar (o `esp_ota_set_boot_partition`) e, corrigido, voltou no estado que tinha, com a 0.0.2 inválida. A pilha: 7,3 KB livres de 12 KB depois de uma descarga por HTTPS; fica nos 12 KB, porque 8 KB deixavam 3 KB de folga ao TLS. A ota custa 196 KB de flash (o TLS e os certificados; os certificados, 69 KB) e a pilha dela, 12 KB, na RAM interna, que ficou nos 76 KB livres (24 %).

26.8. **A cadência**: a tarefa dorme até ao próximo acontecimento (a próxima verificação, ou a instalação marcada), com um teto de 60 s; 1 s com bytes a passar (uma descarga ou um carregamento, para o `bytesGravados`, 17014, mostrar o progresso); 10 s com a imagem por confirmar. Uma ordem (`ota verificar`, `ota instalar`, o `/api/ota/instalar`, um carregamento, ou o `otaJaSalvou` do sistema) acorda-a logo, por uma notificação do FreeRTOS. A `cadenciaMs` (17030) é a espera da passagem (15.1.3).

## 27. A ligação remota

27.1. **O que faz** (`ligacao_remota.h`): é a porta de entrada remota. O Mostrador abre ele próprio um WebSocket para o servidor, para fora, o que atravessa o NAT sem abrir portas no router, e mantém-no aberto. Os pedidos que descem servem-se pelo registo das rotas, com a `ORIGEM_REMOTA` e os canais `API_EXTERNA` e `CFG_REMOTA`; as rotas não mudam (25.2). O servidor é carteiro: só reencaminha, e não guarda dados. Sem chave, sem endereço ou sem STA não há túnel: a tarefa nasce na mesma e dorme, e a `situacaoDoTunel` (18003) diz porquê.
- 27.1.1. **O transporte** é o `esp_transport_ws` do core, sobre o `esp_transport_ssl`, com o mesmo pacote de certificados da ota. O core não traz o `esp_websocket_client`, e assim não entra nenhuma biblioteca externa. O ping e as religações são nossos.
- 27.1.2. **Mantém-se aberto**: um ping de 30 em 30 s, e sem resposta durante 75 s dá-se por morto. Uma falha espera 5 s e dobra até 5 min (`tentativasFalhadasSeguidas`, 18004, e `proximaTentativaEmMs`, 18006). Uma queda volta a tentar ao fim de 5 s.

27.2. **A chave e o endereço**:
- 27.2.1. **A `chaveDoTunel` (18001)** são 32 bytes do gerador de hardware (`esp_fill_random`), em hexadecimal. O utilizador decide ativar, e é o Mostrador que a gera: uma chave escrita por pessoas é quase sempre fraca. Vive no `configuracao.json`, como os outros parâmetros, e sai sempre ofuscada: vê-se se existe, nunca qual é. Vazia, a ligação remota está desligada. Escreve-se só pelo canal `INTERNO` (3.12.7), pelo percurso de sempre: o lote, a gravação e o reinício (11.4). Não tem `REPOR_REDE`: quem muda de operador está na mesma casa (22.2.33).
- 27.2.2. **A chave vai ao servidor em cada ligação**, dentro do TLS, no `Authorization: Bearer` da passagem a WebSocket; o servidor guarda só o hash. Por isso o Mostrador entrega-a a quem estiver no `enderecoDoServidorRemoto` (18002), e **o endereço só se altera em desenvolvimento**: num produto, quem estivesse na rede de casa podia apontá-lo para um servidor dele, e receber a chave e os dados para sempre. Um domínio novo chega pela ota, porque quem tem ligação remota tem internet. Sem acesso ao código, ninguém pode usar um servidor próprio; se um dia se quiser essa opção, entra por uma versão de firmware com o endereço dele.
- 27.2.3. **Chave nova, emparelhamento novo**: o servidor só conhece o hash da antiga. Por isso `ativar` com chave não faz nada, e `desativar` pede o `autorizado=1` e avisa. Trocar de chave é desativar e ativar.
- 27.2.4. O `ws://`, sem TLS, só é aceite em desenvolvimento, para o servidor de ensaio no PC (`ferramentas/servidor_de_ensaio`). O `wss://` verifica sempre o certificado.

27.3. **O envelope**: cada mensagem do WebSocket é binária, com uma etiqueta de 5 bytes, o tipo e o id do pedido (em big endian), e o conteúdo tal como é. O JSON não se converte: já é uma sequência de bytes, e vai igual. Por cada pedaço de 4096 bytes, custa 5 B (0,1 %), contra perto de 34 % de um envelope em JSON com o binário em base64.

| N.º | Tipo | Sentido | Depois da etiqueta |
|---|---|---|---|
| 27.3.1 | `01` pedido | desce | o método (`G` ou `P`), o endereço com a consulta, `\0`, e o corpo |
| 27.3.2 | `02` início, `03` pedaço, `04` fim, `05` interrompida | sobe | no início: o código (2 B), o tamanho (8 B, −1 aos pedaços), o tipo e o nome do ficheiro, cada um com `\0`; no pedaço, os bytes |
| 27.3.3 | `10` não associado, `11` associado, `12` código | desce, desce, sobe | no código: a validade em segundos (4 B) e os seis caracteres |

- 27.3.4. O bit 0x80 do tipo fica reservado para a cifra ponta-a-ponta (22.2.35). Um tipo que não se conhece ignora-se. O servidor não parte as mensagens em fragmentos.
- 27.3.5. A versão do firmware vai no cabeçalho `X-Mostrador-Versao` da passagem a WebSocket, para o servidor saber logo que página entregar (22.2.32).

27.4. **A rota e o comando**: o `/api/remota` (25.3.14, só local) e o comando `remota` da consola fazem o mesmo.
- 27.4.1. `acao=ativar` e `acao=desativar&autorizado=1`, por POST; na consola, `remota ativar` e `remota desativar autorizado=1`. As duas reiniciam o produto.
- 27.4.2. `caminho=/api/estados&tarefa=rede` serve a rota como se viesse pelo túnel, com os outros argumentos a seguirem para ela. Só tira direitos, e mostra o que um utilizador remoto veria.

27.5. **Um pedido de cada vez, na tarefa**: as rotas correm na tarefa ligacao_remota, e entre dois pedidos lê-se o que entretanto chegou. Há uma fila de 4 na PSRAM, com até 4 KB de corpo por pedido. O que chega com ela cheia recebe logo o 429 (`pedidosRecusadosPorFilaCheia`, 18012). Um envio que falha fecha o túnel.

27.6. **O emparelhamento**, do lado do Mostrador: o servidor diz `10` a uma chave sem conta, e o Mostrador gera o `codigoDeEmparelhamento` (18009): seis caracteres de um alfabeto de 30 sem os ambíguos, do gerador de hardware, que não derivam do MAC nem da hora. Vale 10 min (18010) e renova-se enquanto não houver associação; envia-se ao servidor e lê-se no ecrã. Com o `11`, sai de cena, e a `situacaoDoTunel` passa de `por_associar` a `aberto`. Enquanto o servidor não disser nada, fica `por_associar`.

27.7. **Medido** em 2026-11-08, pelo Wi-Fi:
- 27.7.1. O TLS real, contra o `wss://echo.websocket.org`: abriu à 1.ª tentativa com o certificado verificado, e o ping respondeu de 30 em 30 s. A RAM interna livre: 74 KB antes da tarefa, 61 KB com ela, 52 KB com o túnel aberto; a mínima exata, 52 KB, 46 KB e 36 KB. O mbedTLS já reservava na PSRAM (19.6.1). Um ensaio destes apresenta a chave ao servidor de eco: usa-se uma chave descartável, e apaga-se a seguir.
- 27.7.2. O protocolo, pelo servidor de ensaio: as rotas certas e os 403 (também no POST), o 404, o 400 do segundo `?`, o `%XX`, os logs em texto, o `/api/estados` da agregacao_energia com 162 KB em 0,66 s (0,52 s pela local) e o JSON válido, uma rajada de 8 com seis 200 e dois 429, um pedido pelo túnel e outro local ao mesmo tempo, o código igual nos dois lados, o código errado recusado, a associação com o `1806`, a desassociação com um código novo, o servidor parado (o `1803` e as esperas a crescer) e a religação. A pilha gastou 4,6 KB dos 12 KB.
- 27.7.3. **A RAM interna sob carga**, em 2026-11-09, na mínima exata (8021), depois de um reinício por combinação, com 45 s de pedidos seguidos e todas as tarefas em cada um (265 KB). Parado, fica nos 44 a 49 KB.

  | N.º | Carga | Mínima exata |
  |---|---|---|
  | 27.7.3.1 | só os logs, pela local | 41 KB |
  | 27.7.3.2 | só o túnel | 40 KB |
  | 27.7.3.3 | só a local | 35 KB |
  | 27.7.3.4 | o túnel e os logs | 43 KB |
  | 27.7.3.5 | a rajada de 8, pelo túnel | 33 KB |
  | 27.7.3.6 | o túnel e a local | 27 KB |
  | 27.7.3.7 | as quatro ao mesmo tempo | 5,6 KB |

  - 27.7.3.8. Com as quatro ao mesmo tempo durante 30 min (302 voltas, das 23:40 às 00:10, com a passagem dos quartos e do dia), a mínima desceu aos 304 B (os `EVENTO` 806: 10 KB aos 25 s, 3 KB aos 3 min, 304 B aos 29 min). Não houve reinícios nem respostas cortadas: as grandes vieram todas a 200, e os 429 esperados nas rajadas. Volta sempre aos 58 KB livres: não é uma fuga. A mínima vista (8023) ficou nos 12 KB, por isso os apertos fundos são curtos.
  - 27.7.3.9. **O que se conclui**: o custo vem de muitos pedidos ao mesmo tempo, e não do túnel nem da hora. Os momentos dos eventos não coincidem com os quartos de hora. Duas portas com um pedido cada deixam 27 KB; o que esgota a RAM é somar-lhes as rajadas. Por isso o limite do servidor (27.8.4) é obrigatório (22.2.38). A causa vem a seguir: os três pontos 27.7.3.10 a 27.7.3.12 estão medidos por chamador, com a compilação de `ferramentas\diagnostico_ram`.
  - 27.7.3.10. **Quem reserva**, em 2026-11-09, com as quatro cargas durante 5 min: de 54,8 KB livres em repouso à mínima de 3,8 KB. A contabilidade fecha: o que não tem chamador (`total - livre - contabilizado`) mexeu 1 KB. As pilhas não explicam a descida: são 162 KB fixos, das 28 tarefas, e nenhuma se criou durante a carga. A `pilhaMinimaLivre` é a marca de água do FreeRTOS: um mínimo real desde o arranque, sem a hora.

    | N.º | Quem | Na mínima, acima do repouso | Soma dos picos | Nota |
    |---|---|---|---|---|
    | 27.7.3.10.1 | Wi-Fi, receção (`wifi_malloc` < `esf_buf_alloc_dynamic` < `wDev_IndicateFrame`) | 29,3 KB | 34,3 KB | 2312 B por trama, mesmo num ACK, até o lwIP a tratar; o Arduino configura até 32, ou seja, 77 KB com o que o heap acrescenta |
    | 27.7.3.10.2 | lwIP, envio (`pbuf_alloc` < `tcp_pbuf_prealloc`) | 15,9 KB | 32,4 KB | 1528 B por segmento, guardado até ao ACK |
    | 27.7.3.10.3 | Wi-Fi, envio (`ieee80211_alloc_tx_buf`) | 1,7 KB | 20,0 KB | 1626 B, pedidos explicitamente na interna com DMA; é onde as falhas acontecem |
    | 27.7.3.10.4 | cliente da Base (`NetworkClientRxBuffer`) | 1,5 KB | 1,5 KB | |
    | 27.7.3.10.5 | lwIP, ligações (`do_memp_malloc_pool`, incluindo os TIME_WAIT) | 0,8 KB | 3,4 KB | as ligações novas custam pouco |
    | 27.7.3.10.6 | ArduinoJson (22.2.13) | 0 | 10,7 KB | não coincidiu com a mínima |
    | 27.7.3.10.7 | ficheiros (`__smakebuf_r`, 4096 B por ficheiro aberto) | 0 | 17,9 KB | não coincidiu com a mínima |

  - 27.7.3.11. **O que falha**: 599 reservas em 5 min, e 5302 em 30 min, sem reinícios. Quase todas são do envio do Wi-Fi: a função devolve falta de memória, o TCP volta a tentar, e os pedidos saem a 200. Começam muito antes da mínima, com 15 KB livres, por dois motivos: esse pedido só serve com DMA, e 7,8 KB dos livres são a memória RTC, sem DMA; e o maior bloco já é menor do que os livres. Em 30 min, com 884 B livres na fotografia (a mínima exata foi de 180 B), o maior bloco era de 212 B. Em 100 ms de amostra, dos 5 min: 1490 de 3008 abaixo dos 20 KB, 309 abaixo dos 10 KB e 19 abaixo dos 6 KB. A mínima vista (8023) não os apanha.
  - 27.7.3.12. **A ota no meio da carga** (22.2.39): com o core por omissão, a descarga falhou duas vezes em duas. Uma com "A descarga parou a meio" (12): o AES por DMA pediu 1600 B com 7,4 KB de DMA livres e o maior bloco de 1588 B. A outra com "Sem memória" (14): os 4096 B do `otaDescarregar`, com 14,9 KB livres e o maior bloco de 3956 B. Não houve reinício, e a ota tenta de novo em 15 min (26.3.1).
  - 27.7.3.13. **Os ensaios A/B**: o `heap_caps_malloc_extmem_enable(N)` manda para a PSRAM primeiro os `malloc` acima de N bytes (o core traz 4096). Mudar só isto confirma a causa:

    | N.º | Limiar | Ensaio | Mínima | Falhas |
    |---|---|---|---|---|
    | 27.7.3.13.1 | 4096, o do core | 30 min | exata 180 B | 5302 |
    | 27.7.3.13.2 | 2400, a receção fica na interna | 150 s | 14,4 KB | 0 |
    | 27.7.3.13.3 | 1024 | 150 s | 49,2 KB | 0 |
    | 27.7.3.13.4 | 512, desde o arranque | 30 min, com a ota a descarregar | exata 47,7 KB | 0 |
    | 27.7.3.13.5 | 256 | 150 s | 49,0 KB | 0 |
    | 27.7.3.13.6 | 512, com `WiFi.useStaticBuffers(true)` | 5 min | exata 36,0 KB | 0 |

    - 27.7.3.13.7. Em 27.7.3.13.2, .3 e .5, o limiar mudou-se em funcionamento, sobre um arranque a 512. Nos outros, vale desde o arranque.
    - 27.7.3.13.8. Com 512 desde o arranque, o repouso sobe de 54 KB para 66 KB livres, o maior bloco fica nos 31,7 KB, a mínima de DMA fica nos 39,9 KB, e a PSRAM desce dos 7,46 MB aos 7,33 MB. A ota descarregou em 2 ensaios de 2.
    - 27.7.3.13.9. A velocidade não muda: com um só cliente, o `/api/estados` leva 0,52 a 0,56 s com 4096, e 0,54 a 0,55 s com 512. Em 30 min, 1728 pedidos locais e 1017 pelo túnel com 4096; 1743 e 1057 com 512.
    - 27.7.3.13.10. Os buffers estáticos do Wi-Fi tiram a oscilação (só 7 KB entre o repouso e a mínima), mas custam 22 KB em repouso: 43,5 KB livres. Ficam como recurso, se o ecrã precisar de um chão previsível.
  - 27.7.3.14. **O aplicado, e o resultado**: o limiar de 512 B e as pilhas reduzidas (19.6.3, 19.6.4), com a mesma carga:

    | N.º | | Antes | Depois |
    |---|---|---|---|
    | 27.7.3.14.1 | livre em repouso, em diagnóstico | 54 KB | 83 KB (87 KB no firmware do produto, sem o diagnóstico) |
    | 27.7.3.14.2 | mínima exata (8021), 30 min com as quatro | 180 B | 67,2 KB |
    | 27.7.3.14.3 | mínima exata, com uma descarga real da ota | 224 B | 65,4 KB |
    | 27.7.3.14.4 | reservas falhadas, 30 min | 5302 | 0 |
    | 27.7.3.14.5 | a descarga da ota sob carga | falhou 2 vezes em 2 | concluiu-se em 34 s |

    - 27.7.3.14.6. **O que ainda não está provado**: que nenhum `malloc` de 512 a 4096 B do core seja usado com a cache desligada. A receção e os `pbuf` na PSRAM são o que o ESP-IDF faz com a opção `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP`, e os ensaios com a ota, que apaga e grava a flash, passaram sem reinícios. Só a bancada longa o confirma.
    - 27.7.3.14.7. **A conta para o que falta** (estimativa, por medir com cada tarefa): dos 65 KB, um buffer de ecrã de 360×40×2 B (28,8 KB) e três pilhas novas (cerca de 20 KB) deixam uns 16 KB. O limiar não ajuda aqui: as pilhas e o envio do Wi-Fi ficam na interna, e o envio chega em teoria aos 52 KB (32×1626 B; medidos 30 KB). As saídas: mais pilhas reduzidas, um buffer de ecrã menor, ou os buffers estáticos do Wi-Fi (27.7.3.13.10).
  - 27.7.3.15. **O túnel preso, corrigido.** Uma vez, com o limiar de 4096 e a RAM esgotada, a tarefa da `ligacao_remota` ficou parada 4,5 min no meio de uma resposta. O socket caiu do lado do PC cerca de 21 s depois, e o aviso do ping (75 s) não correu, porque a mesma tarefa é que o verifica. Enquanto isso, retinha 17 KB de buffers de receção, e voltou sozinha.
    - 27.7.3.15.1. **O defeito, medido**: sem o socket aceitar dados, o `esp_transport_ws_send_raw` devolve `n=0` ao fim do limite de 10 s (registado: 10 001 ms), e o `ligacaoRemotaEnviar` só tratava `n < 0` como falha. Por isso passava ao pedaço seguinte, e esperava outros 10 s por cada um (uma resposta de 265 KB são uns 65 pedaços, até 11 min). Com o servidor a não ler, a tarefa ficou 183 s parada sem verificar o ping, até se cortar a ligação. Pelo código, um `n=0` seguido de recuperação deixaria um buraco numa resposta a 200.
    - 27.7.3.15.2. **A correção**: a falha é não ter ido tudo (`n != quantidade`). Com o servidor a não ler, o túnel fecha aos 10 s com "Um envio falhou", e reabre em 5 s. Em 30 min com as quatro cargas: 116 634 envios inteiros, nenhum curto nem a zero, nenhum fecho do túnel, e 691 respostas de JSON válido, em 691. Os 429 são os esperados (27.8.4).
    - 27.7.3.15.3. **Por apurar**: o que parou o envio naquela única vez. A hipótese de a caixa de receção do socket (6 entradas) encher e o lwIP deitar fora os ACK não se provocou com uma rajada espaçada. Pode ter vindo do ensaio e não do Mostrador: do servidor de ensaio, do PC ou da rede, que em casa passa por powerline. Os pedidos locais, que iam pela mesma rede, continuaram a responder a 200 nesse ensaio, o que não a inocenta nem a acusa. Com a correção, o efeito fica limitado a 10 s, e é o que conta: uma rede destas também existe em casa dos clientes.
    - 27.7.3.15.4. **Por explicar**: num ensaio da correção, ainda sem o limiar, o túnel fechou de 17 em 17 s sob carga. Não voltou a acontecer em três repetições, uma delas com o mesmo binário.
- 27.7.4. Por ensaiar: 22.2.39.

27.8. **O servidor**, por fazer (22.2.31). As linhas gerais decididas:
- 27.8.1. `mostrador.fabiotec.pt`: `/conta` e `/d/<id>/`, com os cookies `HttpOnly`, `Secure` e `__Host-`, nunca com `Domain=fabiotec.pt`, e com proteção CSRF.
- 27.8.2. Só reencaminha. Guarda os utilizadores, os dispositivos, as associações, os hashes das chaves e os tokens, e a página de cada versão de firmware. Sem túnel aberto, responde logo 503 ou 504.
- 27.8.3. **A página vem do servidor, e pelo túnel passam só dados**: é o mesmo ficheiro que o Mostrador serve localmente, identificado pelo SHA-256 (22.2.32), e nunca por um número escrito à mão, que alguém se esqueceria de subir. Usa caminhos relativos, trata os dados do dispositivo como texto, e vai com Content-Security-Policy.
- 27.8.4. Um pedido em curso por dispositivo, uma fila curta, e um limite por utilizador e por token. Os papéis (dono, só leitura) decidem-se no servidor.
- 27.8.5. Por decidir aí: o alojamento (um VPS ou Cloudflare Workers, preferencialmente grátis).

## 28. O ecrã

28.1. **O que faz** (`ecra.h`): a apresentação local, num ecrã redondo. Só lê: não escreve nos dados de ninguém. Falhar não bloqueia nada: o produto fica só sem apresentação local. Migra por fases: a primeira (feita) tem o painel, a hora legal em HH:MM ao centro e o brilho de noite; a seguir vêm os ecrãs de dados (28.5) e os de situação (28.6).

28.2. **O painel**, pela LovyanGFX e sem LVGL: os ecrãs são desenhos próprios (arcos, anéis, raios), e não botões nem listas, onde a LVGL ajudaria.
- 28.2.1. Redondo, por SPI de 4 fios (SCL, SDA, DC, CS, e ainda o RST e o BL por PWM), sem MISO e sem toque. Os pinos e o modelo estão no `vocabulario.h`.
- 28.2.2. Na bancada, o GC9A01 de 240×240; no produto, o GC9B72 de 360×360 (`Panel_GC9B72` da LovyanGFX). Mudar de ecrã é mudar o `MODELO_DO_ECRA`: o desenho escreve-se pelo raio, medido num de 240, e escala sozinho. O que falta confirmar no GC9B72 é o 22.2.43.
- 28.2.3. **O painel lê-se pelo SDA**, porque o módulo não tem MISO (`spi_3wire`, a 6 MHz), de 5 em 5 s e fora da duração do quadro: o identificador (comando 0x04, `identificadorDoPainel`, 19057), o estado (0x0A, `estadoDoPainel`, 19058), a orientação (0x0B, `orientacaoDoPainel`, 19059) e o formato do pixel (0x0C, `formatoDoPixelDoPainel`, 19060). O GC9A01 responde 0x009A01 e, a funcionar, 0x9C (booster ligado, fora do sono, modo normal, ecrã ligado), 0x08 (BGR) e 0x55 (16 bits). Só o identificador tem bit de espera, e a LovyanGFX salta um em todas as leituras: lê-se com os bits de espera de cada comando (`lerComando`), senão o estado sai deslocado (0x38).
- 28.2.4. **A situação do painel** (`situacaoDoPainel`, 19050): a iniciar, a funcionar, ou sem resposta (um identificador que não é o do modelo, `IDENTIFICADOR_DO_PAINEL`: um fio solto, ou sem painel). O painel inicia-se de novo, sem reiniciar o produto, em dois casos: quando volta a responder depois de não responder, porque não se sabe o que recebeu entretanto; e quando responde desconfigurado, com o estado fora do 0x9C ou a orientação e o formato do pixel diferentes dos que tinha logo a seguir à última iniciação. Cada nova iniciação conta no `reiniciosDoPainel` (19061), e o painel lê-se logo a seguir. O `situacaoDoPainelMudouEmMs` (19062) diz há quanto tempo mudou. Os logs, só nas transições: 1902 "Painel desconfigurado" (com o estado, a orientação e o formato lidos), 1903 "Painel sem resposta" (com o identificador) e 1904 "Painel voltou a responder".
  - 28.2.4.1. Ensaiado com o `/api/ecra/adormecer` (o ecrã desligado, 0x28, e o sono, 0x10): o estado lido 0x08, o 1902, um reinício contado, e o painel a funcionar logo a seguir.
  - 28.2.4.2. Desligar só o VCC do painel não o reinicia: os outros fios ficam a 1, e o controlador alimenta-se por eles, pelos díodos de proteção, sem perder os registos.
  - 28.2.4.3. **A luz numa nova iniciação**: a iniciação da LovyanGFX liga outra vez o pino da luz ao LEDC, e o core 3.x recusa ligar um pino já ligado: a luz ficava como saída simples a 0, e o ecrã preto, com o painel a funcionar. Solta-se o pino (`ledcDetach`) antes de iniciar de novo.
  - 28.2.4.4. **O DC solto** (o GPIO 12, em bancada): os pixels entram como comandos ao acaso. Uma vez o painel adormeceu (0x08); outra, respondeu 0x9C e mostrava preto, com registos trocados que o 0x0A não mostra. Daí a nova iniciação sempre que volta a responder, e a orientação e o formato do pixel conferidos. Os registos internos do GC9A01 não se leem: um fio que falhe e volte entre duas leituras, sem trocar nada do que se lê, passa despercebido. No produto, com o painel soldado, este caso não existe.
  - 28.2.4.5. **Os seis fios, um a um e todos de uma vez** (em bancada, 2026-11-09): cada fio solto deu o 1903 (o identificador a 0x000000, ou lixo como 0x04D00F) e, de volta, o 1904 e uma nova iniciação, com o ecrã a voltar sozinho. O painel sem alimentação nenhuma reiniciou-se de verdade, e viu-se no 1902 com os valores de fábrica do controlador: o estado 0x08, a orientação 0x00 e o pixel 0x66 (18 bits). Oito reinícios contados, um por cada 1904 e 1902, e o painel a funcionar no fim (0x9C, 0x08, 0x55).

28.3. **O quadro inteiro desenha-se num sprite na PSRAM e envia-se de uma vez**, perto de 30 vezes por segundo (`ECRA_CADENCIA_MS`).
- 28.3.1. O sprite tem o tamanho do ecrã a 16 bits (112,5 KB no 240, 253 KB no 360). Pede-se à PSRAM pelo `setPsram(true)`: sem ele, a LovyanGFX pedia-o à RAM interna com DMA, e não cabe.
- 28.3.2. **As partículas que andam à volta da hora são o sinal de vida**, cada uma com uma cor ao acaso, sorteada outra vez sempre que se apaga no seu ciclo (para ver como o painel mostra as cores): paradas, a tarefa encravou; aos soluços, o núcleo está ocupado ou a flash está a gravar (a escrita na flash para os dois núcleos, e com eles o código e o sprite). No estado: o `quadrosDesenhados` (19052) e o `quadrosNoUltimoSegundo` (19053); a duração do último quadro e a máxima (19054 e 19055), que contam só o tempo em que a tarefa correu (o contador do FreeRTOS, `vTaskGetInfo`, com um `taskYIELD` antes para fechar a conta da fatia em curso), e são o custo de um quadro; e o `intervaloMaximoEntreQuadrosMs` (19056), o maior tempo de relógio entre o fim de dois quadros, que é o tempo em que o ecrã esteve parado, venha a pausa de onde vier. Antes de 2026-11-09 a duração contava o tempo de relógio, e dava 1,27 s a um quadro que custa 20 ms: a reconstrução do arranque interrompia-o a meio.
- 28.3.3. Núcleo 1, prioridade 1 (a mais baixa): o trabalho sobre os dados passa à frente (22.2.23).
- 28.3.4. **A letra da hora é o Nunito Bold**, com anti-aliasing, no tamanho exato do painel (55 px no 240, 84 px no 360), só com os caracteres da hora (`0`–`9`, `:` e `-`), no formato VLW da LovyanGFX: `letra_da_hora.h`, gerado por `ferramentas/letra_da_hora` (14,6 KB no 240 e 32,7 KB no 360, na flash; só a do modelo compilado entra). Os algarismos têm todos o mesmo avanço, e a hora não salta para os lados. As letras da LovyanGFX tinham cantos e, ampliadas, degraus. A licença é a SIL OFL 1.1: pode ir num produto vendido, com o aviso junto (22.2.44).

28.4. **Medido** em 2026-11-09, no GC9A01 a 80 MHz: 31 quadros por segundo, com 20 a 21 ms por quadro (o desenho e o envio). A pilha com 4,3 KB livres de 6 KB; com a letra VLW (28.3.4), 3,1 KB livres. Com a duração pelo tempo da tarefa: 21 ms por quadro, 27 ms no máximo, e o maior intervalo entre quadros 2,55 s, na reconstrução do arranque. A RAM interna livre em repouso desceu de 89,9 KB para 76,6 KB (22.2.13). A reconstrução do arranque para as partículas cerca de 2,5 s (22.2.23).

28.5. **Os ecrãs de dados**, por fazer: definidos no código, cada um com um número que é a sua identidade (como um dado, 7.4) e com os mundos em que existe (como o `.existeSe`): um ecrã de fases só existe no trifásico, um de excedente só com exportação. O utilizador escolhe, na página de configuração, quais aparecem e por que ordem: um parâmetro em lista com os números dos ecrãs, que é um item só no lote (25.5.3). Um ecrã escolhido que não existe no mundo em vigor salta-se. Com mais de um, entra o tempo por ecrã. Os números de 19006 a 19049 ficam para estes parâmetros, e os de 19063 a 19195 para o estado.

28.6. **Os ecrãs de situação**, por fazer: não se escolhem, e passam à frente dos de dados quando a situação os pede (sem rede, sem Base, sem hora, a formatar a flash, a ota a instalar, o código de emparelhamento, 27.6). Com eles: o 22.1.6 (o botão) e o 22.1.7 (a formatação).

28.7. **O brilho**: o normal, `brilhoDoEcra` (19001, de fábrica 80 %, de 5 a 100, para não ficar apagado por engano), e o reduzido, `brilhoReduzido` (19002, de fábrica 40 %; com 0, o ecrã apaga-se), entre a `horaDeInicioDoBrilhoReduzido` (19004, 21) e a `horaDeFimDoBrilhoReduzido` (19005, 7), com o `brilhoReduzidoDeNoite` (19003) ligado.
- 28.7.1. As horas são legais e inclusive: de 21 a 7 é das 21:00:00 às 07:59:59, e de 21 a 21 é a hora das 21 completa. Um início maior do que o fim atravessa a meia-noite.
- 28.7.2. O `brilhoReduzidoEmVigor` (19051) diz se a janela está a decorrer agora: com a redução desligada é Não; sem hora fica sem valor, e o ecrã fica no brilho normal.
- 28.7.3. Ensaiado pela API: o brilho de 3 % recusado ("de 5 a 100"), e a janela de 17 a 17 às 17:5x, com o `brilhoReduzidoEmVigor` em Sim.
- 28.7.4. **Carregar e configurar na mesma volta tem uma ordem**: depois de um `/api/carregar`, espera-se pela confirmação da imagem (`estadoDaImagem`, 17017, Válida) antes de gravar a configuração. Uma gravação reinicia o produto, e um reinício antes da confirmação faz a ota voltar à versão anterior (26.4.8.1), como aconteceu no primeiro ensaio.
