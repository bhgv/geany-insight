/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Sends only the visible browser prompt to its Geany share and renders the reply as text.
 * RU: Отправляет только видимый промпт в Geany и выводит ответ обычным текстом. */
const russian = navigator.language.toLowerCase().startsWith("ru");
const statusLine = document.querySelector("#status");
const reply = document.querySelector("#reply");
const submit = document.querySelector("#submit");

if (russian) {
    document.documentElement.lang = "ru";
    document.title = "Geany · Общий ИИ";
    document.querySelector("#title").textContent = document.title;
    document.querySelector("#key-label").textContent = "Ключ общего доступа";
    document.querySelector("#prompt-label").textContent = "Запрос";
    submit.textContent = "Отправить";
}

// EN: Send the form in event, keep its key in the current page and report HTTP or network errors.
// RU: Отправляет форму из event, держит ключ на текущей странице и показывает ошибки HTTP или сети.
async function sendPrompt(event) {
    event.preventDefault();
    submit.disabled = true;
    reply.textContent = "";
    statusLine.textContent = russian ? "Модель отвечает…" : "Waiting for the model…";
    try {
        const key = document.querySelector("#key").value;
        const prompt = document.querySelector("#prompt").value;
        const response = await fetch("/v1/chat/completions", {
            method: "POST",
            headers: { "Content-Type": "application/json", Authorization: "Bearer " + key },
            body: JSON.stringify({ model: "geany-home", messages: [{ role: "user", content: prompt }] }),
        });
        if (!response.ok) {
            statusLine.textContent = response.status === 401
                ? (russian ? "Проверьте ключ общего доступа." : "Check the sharing key.")
                : (russian ? "Модель или сервер недоступны." : "The model or server is unavailable.");
            return;
        }
        const answer = await response.json();
        reply.textContent = answer.choices[0].message.content;
        statusLine.textContent = "";
    } catch (error) {
        statusLine.textContent = russian ? "Не удалось получить ответ сервера." : "Could not read the server reply.";
    } finally {
        submit.disabled = false;
    }
}

document.querySelector("#form").addEventListener("submit", sendPrompt);
