-- EN: Remove the optional v2 producer metadata while keeping pending work and v1 worker columns.
-- RU: Удаляет необязательные метаданные производителя v2, сохраняя задания и поля воркера.
ALTER TABLE jobs DROP COLUMN producer;
