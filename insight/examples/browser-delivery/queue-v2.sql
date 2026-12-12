-- EN: Add compatible defaults so the old server can still write after the new worker is deployed.
-- RU: Добавляет значения по умолчанию, чтобы старый сервер мог писать после запуска нового воркера.
ALTER TABLE jobs ADD COLUMN state TEXT NOT NULL DEFAULT 'pending';
ALTER TABLE jobs ADD COLUMN attempt INTEGER NOT NULL DEFAULT 0;
ALTER TABLE jobs ADD COLUMN next_due INTEGER NOT NULL DEFAULT 0;
ALTER TABLE jobs ADD COLUMN lease_until INTEGER NOT NULL DEFAULT 0;
