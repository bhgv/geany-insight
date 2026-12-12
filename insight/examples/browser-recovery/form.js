/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Retry a local fixture order without changing its logical key, and show its durable ID.
 * RU: Повторяет отправку с тем же ключом и показывает сохранённый ID заказа. */
'use strict';
const field = document.querySelector('#key');
const status = document.querySelector('#status');

/* EN: Send the order and retain the same key if the server connection is lost.
 * RU: Отправляет заказ и оставляет тот же ключ при потере соединения с сервером. */
async function submit() {
    status.textContent = 'Sending';
    try {
        const response = await fetch('/entries', {method: 'POST', body: field.value});
        status.textContent = response.ok ? 'Saved #' + (await response.json()).id : 'Retry';
    } catch (error) {
        status.textContent = 'Retry';
    }
}

document.querySelector('#send').addEventListener('click', submit);
