-- EN: Keep an independent record of whether the result update actually changed the queue.
-- RU: Отдельно записывает, изменила ли попытка сохранить результат состояние очереди.
CREATE TABLE decisions (actor TEXT, attempt INTEGER, state TEXT, outcome TEXT);
