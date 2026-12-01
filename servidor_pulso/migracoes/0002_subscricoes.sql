-- A subscrição e o número de série.
--
-- A subscrição é do dispositivo: uma casa, uma subscrição. O Mostrador recebe
-- só a validade (o 15, a cada ligação), e o estado fica para quem lê a tabela.
-- Por agora preenche-se à mão (o LEIAME); a conta que paga e o plano entram
-- com o fornecedor do pagamento.
--
-- O número de série é o MAC de fábrica, que o Mostrador manda na ligação. Não
-- prova nada: serve para reconhecer o aparelho quando volta a ser emparelhado
-- na mesma conta com uma chave nova, e passar-lhe o nome e a subscrição.

CREATE TABLE subscricoes (
  dispositivo_id TEXT PRIMARY KEY REFERENCES dispositivos(id),
  valida_ate     INTEGER NOT NULL,  -- o último instante em que vale (ms)
  estado         TEXT NOT NULL CHECK (estado IN ('ativa', 'em_atraso', 'cancelada')),
  alterada_em    INTEGER NOT NULL
);

ALTER TABLE dispositivos ADD COLUMN numero_de_serie TEXT;
CREATE INDEX dispositivos_por_serie ON dispositivos(conta_id, numero_de_serie);

-- O código chega pelo túnel antes de haver dispositivo: a série vai com ele,
-- para se saber, ao associar, de que aparelho é.
ALTER TABLE codigos_ecra ADD COLUMN numero_de_serie TEXT;
