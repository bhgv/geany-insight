/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Enqueue an order notification and display its stable logical ID in the test page.
 * RU: Ставит уведомление о заказе в очередь и показывает его устойчивый ID. */
'use strict';
const field = document.querySelector('#key');
const status = document.querySelector('#status');

/* EN: Submit the current order key to the application, preserving it for later interactions.
 * RU: Отправляет приложению текущий ключ заказа и оставляет его для следующих действий. */
async function submit() {
    const response = await fetch('/orders', {method: 'POST', body: field.value});
    status.textContent = response.ok ? 'Queued ' + (await response.json()).id : 'Rejected';
}

document.querySelector('#send').addEventListener('click', submit);
