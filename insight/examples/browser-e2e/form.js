/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Submit the same order key from any tab of the tutorial fixture.
 * RU: Отправляет один и тот же ключ заказа из любой вкладки учебного примера. */
'use strict';
const field = document.querySelector('#key');
const status = document.querySelector('#status');

/* EN: Send the current key and show whether the local server accepted it.
 * RU: Отправляет текущий ключ и показывает результат локального сервера. */
async function submit() {
    status.textContent = 'Sending';
    const response = await fetch('/entries', {method: 'POST', body: field.value});
    status.textContent = response.ok ? 'Saved' : 'Retry';
}

document.querySelector('#send').addEventListener('click', submit);
