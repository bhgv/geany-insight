-- EN: Give the new producer an optional discriminator; the old writer can continue without it.
-- RU: Добавляет необязательный признак производителя, сохраняя работу старого сервера.
ALTER TABLE jobs ADD COLUMN producer TEXT DEFAULT 'v1';
