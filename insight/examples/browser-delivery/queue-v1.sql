-- EN: Define the old queue layout used by the intake server.
-- RU: Определяет старую схему очереди сервера приёма.
CREATE TABLE jobs (id TEXT PRIMARY KEY, payload TEXT NOT NULL, request_id TEXT NOT NULL);
