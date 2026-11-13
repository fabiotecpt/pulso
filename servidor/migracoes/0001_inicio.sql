-- O Pulso: as contas, as sessões, os códigos e os dispositivos.
-- Os instantes são milissegundos desde 1970 (UTC). Os segredos guardam-se só
-- pelo hash (SHA-256, em hexadecimal): as chaves dos túneis, os cookies e os
-- códigos.

CREATE TABLE contas (
  id        TEXT PRIMARY KEY,
  email     TEXT NOT NULL UNIQUE,
  criada_em INTEGER NOT NULL
);

-- Uma por browser em que a conta está aberta. O "id" é o que a página da conta
-- mostra para a terminar; o "hash" é o do cookie, que nunca se mostra.
CREATE TABLE sessoes (
  id        TEXT PRIMARY KEY,
  hash      TEXT NOT NULL UNIQUE,
  conta_id  TEXT NOT NULL REFERENCES contas(id) ON DELETE CASCADE,
  aparelho  TEXT NOT NULL,
  criada_em INTEGER NOT NULL,
  usada_em  INTEGER NOT NULL,
  expira_em INTEGER NOT NULL
);
CREATE INDEX sessoes_por_conta ON sessoes(conta_id);

-- Um código enviado por email, preso ao browser que o pediu (o hash do cookie
-- do pedido). A finalidade: entrar, criar (com o código do ecrã) ou
-- mudar_email (para o email novo). Numa entrada com um email sem conta, a
-- conta_id fica vazia e o código nunca vale: a página não o distingue.
CREATE TABLE pedidos (
  hash        TEXT PRIMARY KEY,
  finalidade  TEXT NOT NULL,
  email       TEXT NOT NULL,
  conta_id    TEXT,
  codigo_ecra TEXT,
  codigo_hash TEXT NOT NULL,
  tentativas  INTEGER NOT NULL DEFAULT 0,
  enviado_em  INTEGER NOT NULL,
  expira_em   INTEGER NOT NULL,
  volta       TEXT
);

-- Um Mostrador associado a uma conta. Removido, fica para sempre: a chave dele
-- recebe sempre o 13, e nunca volta a associar-se.
CREATE TABLE dispositivos (
  id           TEXT PRIMARY KEY,
  hash_chave   TEXT NOT NULL UNIQUE,
  conta_id     TEXT REFERENCES contas(id),
  nome         TEXT NOT NULL,
  estado       TEXT NOT NULL CHECK (estado IN ('associado', 'removido')),
  versao       TEXT,
  visto_em     INTEGER,  -- o último contacto: quando o túnel abriu, ou quando caiu
  associado_em INTEGER NOT NULL,
  removido_em  INTEGER
);
CREATE INDEX dispositivos_por_conta ON dispositivos(conta_id);

-- O código que o Mostrador mostra no ecrã, enquanto não está associado. Chega
-- pelo túnel (o 12), e vale o tempo que ele disser.
CREATE TABLE codigos_ecra (
  codigo     TEXT PRIMARY KEY,
  hash_chave TEXT NOT NULL,
  versao     TEXT,
  expira_em  INTEGER NOT NULL
);
CREATE INDEX codigos_ecra_por_chave ON codigos_ecra(hash_chave);

-- Os limites por hora: a chave diz o quê e de quem, a janela é a hora.
CREATE TABLE limites (
  chave    TEXT PRIMARY KEY,
  janela   INTEGER NOT NULL,
  contagem INTEGER NOT NULL
);
