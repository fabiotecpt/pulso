# Diagnóstico da RAM interna

1. **O que é**: uma compilação só de diagnóstico, que diz quem reserva a RAM interna do Mostrador, em que momento e quanto (as medições gerais, `documentacao/65_geral`). Não entra no produto: o `montar.sh` copia o projeto para fora da árvore, e só a cópia leva o `diag_ram.cpp`.

2. **Como funciona**: o `-Wl,--wrap` liga as funções do heap, por isso apanha também as bibliotecas pré-compiladas (Wi-Fi, lwIP, httpd), que as chamam como símbolos externos.
   - 2.1. Para cada bloco na RAM interna, regista a pilha de chamadas (8 níveis), a tarefa e o tamanho. As tabelas vivem na PSRAM.
   - 2.2. A cada nova mínima, tira uma fotografia dos bytes de cada chamador.
   - 2.3. **A prova de que nada escapa**: `total - livre - contabilizado` (o `resto`) fica constante, também na mínima. Nos ensaios, variou cerca de 1 KB, com mais blocos vivos.

3. **Como se monta**, em Git Bash:
   ```
   bash ferramentas/diagnostico_ram/montar.sh <pasta de trabalho> [versão]
   ```
   - 3.1. `LIMIAR=512` antes do comando põe o limiar da PSRAM desde o arranque.
   - 3.2. Uma versão abaixo da publicada no manifesto (`0.0.1`) faz a ota descarregar. A candidata fica marcada para a `horaDaInstalacao` (17001): tem de se substituir antes dessa hora, com um carregamento do firmware do produto.

4. **A rota**, só local: `/api/diag?acao=`

| N.º | Ação | O quê |
|---|---|---|
| 4.1 | `resumo` | o livre, a mínima, o DMA, a RTC, o `resto` e as falhas |
| 4.2 | `sitios` | todos os chamadores, em CSV, com os endereços |
| 4.3 | `passos` | as descidas da mínima, com o instante |
| 4.4 | `falhas` | as reservas que falharam: tamanho, capacidades e quem |
| 4.5 | `linha` | a mínima de cada 100 ms |
| 4.6 | `zero` | toma o estado atual como base, sem reiniciar |
| 4.7 | `limiar&n=` | muda o limiar da PSRAM (`heap_caps_malloc_extmem_enable`) em funcionamento |
| 4.8 | `ota` | o `ota verificar`, sem série |
| 4.9 | `tarefas`, `pilhas` | a folga de pilha de cada tarefa, e onde está parada |

5. **Os ensaios**:
   - 5.1. `tunel.sh` (re)arranca o servidor de ensaio e associa o túnel.
   - 5.2. `carga.sh <segundos> tunel local logs rajada` faz a carga. Ao lado, faz sempre um ping por segundo ao Mostrador e diz, no fim, os intervalos sem resposta: se o túnel cair, mostra se a rede de casa falhou à mesma hora.
   - 5.3. `relatorio.js <.elf> <pasta> <etiqueta>` lê a rota, traduz os endereços com o `addr2line` e agrupa por chamador.
   - 5.4. `ensaio_ota.sh <segundos> <.elf> <pasta> <etiqueta> [limiar]` faz a descarga da ota no meio da carga.

6. **No fim**: `18001` e `18002` vazios (`LEIAME.md` do servidor de ensaio, ponto 6), o firmware do produto carregado duas vezes (para substituir as duas partições) e o servidor parado.
