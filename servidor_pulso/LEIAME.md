# O servidor do Pulso

1. **O que é**: o outro lado do túnel da ligacao_remota, em `pulso.fabiotec.pt`. Um Worker da Cloudflare (na conta do fabiotec.pt), uma base D1 e um Durable Object por túnel, em JavaScript e sem bibliotecas. O que faz e porquê: `documentacao\18_ligacao_remota\18.4_servidor`.

2. **Os ficheiros**:

| Ficheiro | O quê |
|---|---|
| `src\indice.js` | o Worker: as páginas, as contas, os formulários e a porta do túnel |
| `src\tunel.js` | o Durable Object de cada túnel: o WebSocket e os pedidos que descem |
| `src\paginas.js` | o HTML das páginas |
| `src\email.js` | o envio do código, pelo Resend |
| `src\util.js` | os segredos, os cookies, os limites e as respostas |
| `migracoes\` | o esquema da D1 |
| `publico\estatico\` | o estilo, o script da entrada e as letras |
| `ferramentas\mostrador_simulado.js` | um Mostrador a fingir, para ensaiar sem a placa |
| `ferramentas\copiar_letras.js` | copia as letras dos pacotes do npm para `publico` |

3. **Instalar**, na pasta `servidor_pulso`: `npm install`. A conta da Cloudflare entra com `npx wrangler login` (no browser, com o fabiotecpt@gmail.com).

4. **Ensaiar em local**, sem emails: o `.dev.vars` (fora do git) leva `DESENVOLVIMENTO=1`, e os códigos aparecem na consola.
   ```
   npx wrangler d1 migrations apply pulso --local
   npx wrangler dev --local
   node ferramentas\mostrador_simulado.js ws://localhost:8787/tunel
   ```
   O simulado escreve o código de emparelhamento; cria-se a conta em `http://localhost:8787/criar`.

5. **Publicar** (mexe no site em produção: só com ordem):
   ```
   npx wrangler d1 migrations apply pulso --remote
   npx wrangler deploy
   ```

6. **O segredo do Resend**: `RESEND_API_KEY`, uma chave só de envio e só para o `mail.fabiotec.pt`. Guarda-se com `npx wrangler secret put RESEND_API_KEY`, e nunca se escreve em ficheiros.

7. **Os registos em produção**: `npx wrangler tail pulso`.
