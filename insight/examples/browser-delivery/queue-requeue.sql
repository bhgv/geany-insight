-- EN: Requeue the single failed training job after the receiver has recovered.
-- RU: Возвращает единственное сбойное учебное задание в очередь после восстановления получателя.
UPDATE jobs SET state='pending', attempt=0, next_due=0, lease_until=0
WHERE id='order-42-notice' AND state='failed';
