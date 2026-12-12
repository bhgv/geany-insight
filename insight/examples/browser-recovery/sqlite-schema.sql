-- EN: Create the preloaded SQLite fixture with one unrelated order and an empty outbox.
-- RU: Создаёт начальную SQLite с одним сторонним заказом и пустой очередью.
CREATE TABLE entries (id INTEGER PRIMARY KEY, key TEXT NOT NULL);
INSERT INTO entries (id, key) VALUES (1, 'seed');
CREATE TABLE outbox (id INTEGER PRIMARY KEY, key TEXT NOT NULL);
