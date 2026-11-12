# Mostrador

Projeto ESP32 em Arduino: o firmware do Mostrador do Contador Inteligente, organizado em tarefas, como descreve a pasta `documentacao`.

## 1. Mapa do projeto

1.1. **`mostrador`**: o código, onde se altera e compila. O que uma tarefa expõe às outras vive nos comuns desta pasta (`vocabulario.h`, `comum.h`, `modbus.h`, …) e no `.h` dela.

1.2. **`documentacao`**: a documentação de trabalho, uma pasta por tarefa, `NN_<tarefa>`, em que NN é o primeiro bloco da tarefa a dividir por 1000, e a `65_geral`, para o que não é de nenhuma tarefa.
- 1.2.1. **`NN.1_tarefa.md`**: o que a tarefa faz e porquê. O primeiro ponto diz o que faz e porque existe; seguem-se os capítulos que a tarefa pedir, por assunto (o que lê das outras e o que lhe pedem, as decisões, as alternativas postas de lado). Fica ao nível do comportamento; o como (nomes, números, tamanhos, funções) fica no código.
  - 1.2.1.1. **Um ficheiro parte-se quando junta assuntos que se leem em separado**, na mesma pasta, com os números seguintes (`NN.4_<assunto>.md`). Vale para todos, os do 65 incluídos. Os 15 KB são o sinal para olhar, e não a ordem de partir: um ficheiro lê-se sempre inteiro, e o que conta é não obrigar a ler um assunto de que a tarefa não precisa.
- 1.2.2. **`NN.2_pendencias.md`**: o que falta. Uma lista simples, e cada pendência começa pelo tipo: **Por fazer**, **Por decidir** ou **Por validar** (os "por validar em bancada" são pendências). Diz onde se faz (a função e o ficheiro), quando já se souber. Uma pendência que se fecha sai. **As pendências registadas contam como autorizadas.**
- 1.2.3. **`NN.3_medicoes.md`**: o que já aconteceu. Uma lista simples, cada entrada com a data e o tipo: **Validado**, **Medido** ou **Falha encontrada** (com a causa e a correção, em poucas linhas). Quando uma pendência por validar se valida, sai do `.2` e entra aqui. As histórias dos defeitos corrigidos ficam aqui: o utilizador não lê o git.
  - 1.2.3.1. **Só entra o que muda o que se faz a seguir na tarefa**: uma medição, uma validação, um defeito do produto. Um erro de escrita na documentação corrige-se e não se regista.
  - 1.2.3.2. Há entradas antigas "sem data registada". Quando uma dessas validações se refaz, a entrada nova, com a data, substitui a antiga.
- 1.2.4. **`65_geral`**: o núcleo do projeto, partido por assunto. O `65.1_geral.md` abre com a tabela do que está em cada um, e tem o objetivo, a tabela das tarefas, os termos e as regras. O `65.2` e o `65.3` são as pendências e as medições que tocam mais do que uma tarefa, ou que ainda não se sabe de quem são.
- 1.2.5. **Nada se escreve em dois ficheiros.** Uma pendência ou uma medição de uma só tarefa fica na pasta dela; de várias, ou de dono por saber, fica no 65. Os outros sítios apontam para lá.
- 1.2.6. **`000. NÃO LER`**: o arquivo do que já não vale (o `arquitetura.md` antigo, entre outros). **Nunca se lê**, nem se pesquisa: o `.ignore` da raiz tira-a das pesquisas.

1.3. **`ensaios`** e **`ferramentas`**: o que corre no PC sobre o código, lido tal como está em `mostrador`. O que é cada um e quando se usa está no `65.8_ferramentas.md`; como se corre, no `LEIAME.md` de cada ferramenta. O `ferramentas\servidor_de_ensaio` arranca-se e pára-se sem pedir nada ao utilizador: a rede de casa está marcada como privada no Windows, e o Node aceite nessas redes.

1.4. **`base`**: o código da Base, o outro produto. **Só se consulta quando o utilizador o disser expressamente**; fora disso, não se lê nem se altera. O `.ignore` da raiz tira-a das pesquisas, e o `.gitignore` tira-a deste git.

## 2. Dados técnicos

2.1. **arduino-cli** (não está no PATH):
```
"C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
```

2.2. **Placa**: ESP32S3 Dev Module (ESP32-S3-WROOM-1-N16R8), core esp32 **3.3.11** (APIs 3.x). FQBN completo, com todas as opções escritas para não depender dos valores por omissão do core:
```
esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default
```

2.3. **Compilar** sempre pelo caminho completo de `mostrador`, com o máximo da partição de aplicação. O core escreve 16 MB à mão para o esquema "Custom" e não lê o `partitions.csv`; o tamanho da `app0` (0x300000) passa-se assim:
```
--build-property upload.maximum_size=3145728
```
- 2.3.1. **A compilação fica no scratchpad da conversa** (`--build-path <scratchpad>\build`), e nunca dentro de `mostrador`: lá, a cópia do código que ela guarda aparecia nas pesquisas e no git. O `.bin` que se carrega, pela COM4 (`upload --input-dir` da mesma pasta) ou pela API (2.6.2), é o dessa pasta.

2.4. **Partições**: conta o `partitions.csv` de `mostrador`.

2.5. **Porta**: COM4. Autorizado a carregar firmware e a ler e escrever no monitor série (115200). Se a porta der "Acesso negado", está aberta noutro programa (normalmente o Monitor Série do IDE): pede-se ao utilizador que a liberte.

2.6. **Pela rede**: o Mostrador está em `192.168.1.200`, na rede de casa (o que é da rede confirma-se no `estados rede`). Sem a COM4, ensaia-se pela API:
- 2.6.1. os estados pelo `/api/estados?tarefa=<tarefa>&formato=texto`, os logs pelo `/api/logs?formato=texto`, a configuração pelo POST ao `/api/configuracao`, e o reinício pelo POST ao `/api/reiniciar` com `autorizado=1`;
- 2.6.2. o firmware carrega-se pelo `/api/carregar` (só em desenvolvimento). **Espera-se que o `estadoDaImagem` (17017) fique em Válida antes de gravar a configuração**: uma gravação reinicia o produto, e um reinício antes da confirmação faz a ota voltar à versão anterior.

2.7. **Validar em bancada**: pela consola (`estados <tarefa>`, `logs`, `configurar`) ou pela API (2.6).

## 3. Regras de trabalho

3.1. **TODOS OS PARÁGRAFOS SÃO NUMERADOS, E A RESPOSTA A UM PONTO FICA NO NÚMERO DELE**, nas respostas e nos documentos, para o utilizador poder apontar um em concreto. O que se acrescenta ao ponto X.Y são os subpontos X.Y.1, X.Y.2…, e NUNCA um número novo no fim da secção. Só um assunto que ainda não tinha ponto ganha número novo.

3.2. **Nunca se gera código sem ordem do utilizador, nem enquanto houver dúvidas.** As dúvidas discutem-se primeiro. Numa resposta que ainda leva perguntas, não se altera nenhum ficheiro do projeto, nem as partes já decididas.

3.3. **Antes de gerar os ficheiros de uma tarefa, listam-se as pendências que ela desbloqueia** — incluindo as que estão noutras tarefas mas esperavam por ela — e pergunta-se se se fazem nessa passagem.

3.4. **Explicar com clareza**: primeiro o que é, depois porquê.

3.5. **Nenhuma regra é imutável**, nem estas nem as da documentação. Se uma regra não fizer sentido face ao que se for encontrando, não se bloqueia nem se segue às cegas: aponta-se o problema, explica-se porquê e propõe-se a alteração, para o utilizador decidir.

3.6. **As perguntas ficam no ponto onde nascem.** Não se acrescenta, no fim de uma resposta, uma lista de pendências ou perguntas se todas já foram especificadas em pontos anteriores.

3.7. **Um dado diz-se pelo nome e pelo número**: `potenciaAtivaMinimaDoDia` (15071), e não "a potência mínima". Assim não há dúvida sobre de que dado se fala.

3.8. **Onde se escreve cada coisa**, na mesma passagem em que se decide ou se mede: o porquê no `.1` da tarefa, o como no comentário do código, o que se mediu ou falhou no `.3`, e o que fica por fazer, decidir ou validar no `.2`. Nenhuma decisão fica só na conversa.

3.9. **O código não cita pontos da documentação.** Um comentário explica como o código funciona; quando o porquê está na documentação, diz-se no máximo a tarefa ("o porquê: documentação da ota, 17").

3.10. **Entre documentos, cita-se a tarefa e o assunto, e não o número do ponto** ("a confirmação, na ota (17)"). Dentro de cada ficheiro, os pontos levam o prefixo dele (17.1.1, 17.1.2…) e renumeram-se à vontade.

3.11. **Todas as respostas começam pelo nome do utilizador, Fábio.**

## 4. Como se faz uma tarefa

4.1. **Ler**: o `65.1_geral.md` e os outros do 65 que a tarefa tocar; o `.1` e o `.2` da tarefa e os das tarefas que ela lê ou que esperam por ela; e os `.2` de todas, pelas pendências que ela desbloqueia (regra 3.3). Os `.2` leem-se todos de uma vez, num só comando, e não um a um. O `.3` lê-se só quando a tarefa toca no que lá está medido.

4.2. Fazer a revisão dos dados (`65.6_integracao.md`, a revisão), campo a campo.

4.3. Levantar as dúvidas e as pendências, e discuti-las até não sobrar nenhuma.

4.4. Gerar só com ordem, pelos passos da integração (`65.6_integracao.md`). Uma tarefa nova ganha também a sua pasta na documentação.

4.5. Compilar, carregar e ensaiar. Depois, atualizar o `.1`, o `.2` e o `.3` da tarefa e a tabela das tarefas (`65.1_geral.md`), conferir os números citados (`ferramentas\numeros_na_documentacao`), e fazer commit.

4.6. **Uma conversa por tarefa**: cada tarefa, ou cada trabalho grande sobre uma tarefa existente, começa numa conversa nova, aberta na pasta `Projeto`, para o contexto não crescer sem necessidade.
