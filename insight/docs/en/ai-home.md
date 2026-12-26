# Connect to home AI

Open **Tools → AI Assistant → Connect to home AI…** for setup, sharing and remote projects. Use the **?** button to return to this guide.

![Home AI menu in a Linux GUI test](../media/ai-home-menu.jpg)

## On the same computer

When an AI profile is still unconfigured, Geany checks the standard loopback ports at startup and selects a chat model it can identify. An already configured profile keeps its selection. The scan lists model metadata locally without sending prompts or project data. Use the wizard for a custom port or a server that requires a key.

1. Start the model on Windows or Linux.
2. Choose **AI runs on this computer…**, select your provider and click **Next**. The wizard fills the local address and looks for models. If your server uses another port or requires a key, fill in those fields and click **List models** again.
3. Choose a model or type its ID. Click **Test connection → Save and activate** to update the open assistants using shared selection.

| Provider | Start up and default address |
| --- | --- |
| LM Studio | Start the server on **Developer**. Use `http://127.0.0.1:1234`. Enter a token if authentication is enabled. |
| Ollama | Start the app or run `ollama serve`. Install a local model with `ollama pull MODEL`. Use `http://127.0.0.1:11434`. |
| Strata (Niko1221) | Start a model in **Serving** and copy the displayed address. The CLI commonly uses `http://127.0.0.1:8080`. |

The check uses synthetic prompts for chat, edit JSON, project JSON, regression and debugger requests. An automatic run also needs an open project and a configured local recipe.

For a first edit, select a few lines and choose **Open in AI Assistant…**. Describe the change, send it and check the proposal in Diff/Merge. Click **Apply** and save. For project files, applying the edit adds a history entry.

## On another computer

Choose **AI runs on another computer…**. Allow the server port in the Windows private network profile or Linux firewall. Enter the server IP in Geany, for example `http://192.168.1.15:11434`.

- **LM Studio** — turn on **Serve on Local Network** and copy the address and optional token.
- **Ollama** — set `OLLAMA_HOST=0.0.0.0:11434` on the server and restart it. For local-only mode on cloud-capable versions, set `OLLAMA_NO_CLOUD=1`. A reverse proxy must expose `/api/tags`, `/api/show` and `/v1/chat/completions`.
- **Strata** — enable network access in **Serving**, or bind with `--host 0.0.0.0` and configure a key. Use the address and port reported by Strata.

Use the server root, a base ending in `/v1`, or a full `/v1/chat/completions` URL. Use brackets around IPv6 addresses. Use plain HTTP on the same PC or a trusted network. Home profiles use only the selected server and reject redirects. **Cancel request** closes the connection. The server controls when inference stops.

Server references [LM Studio](https://lmstudio.ai/docs/developer/core/server/serve-on-network), [Ollama](https://docs.ollama.com/faq), [Strata](https://github.com/Niko1221/Strata/blob/v0.2.41/docs/DETAILS.md).

## Choose, download and load a model

Open **Model setup assistant…** or expand the same section inside the connection wizard. Choose explanations, a single-file edit, or project/automatic work. Use **List models** for models already on the host. A compact model is a starting point for explanations and simple edits. For larger tasks, verify project JSON and check that the model and context fit your host.

- **Ollama and LM Studio** — use a recommended ID or enter a catalog ID, then click **Download model**. After downloading, refresh the list and choose the installed ID. **Load model** prepares it for chat. LM Studio model management uses its native v1 API (LM Studio 0.4.0 or later).
- **Strata** — the assistant links to the pack catalog. **Prepare Strata Coder…** uses the installed Strata Terminal on this computer to download and start the Coder pack on loopback. This can take tens of gigabytes and preserves any running server. For other packs or a remote host, choose the pack in Strata on that host. **Load model** loads the model configured in Strata Serving.

Choose **Save and activate** to apply the model to assistants using shared selection. Cancelling the editor's wait does not guarantee that the server stops its download.

## Change models in a running conversation

Use the selector next to the saved profiles. Switching keeps the current draft.

| Mode | Behavior |
| --- | --- |
| **Switch all dialogs** | Changes the profile in every dialog using shared selection. Conversations on different addresses stay separate. |
| **Choose home model for this task** | Uses a saved LM Studio, Ollama or Strata profile. For edits, prefers a saved coding model on the same server. This mode sends requests only to the selected home server. |
| **History per model in this dialog** | Selects a profile for this window. Switching back restores that model's turns in memory until the window closes. |

On the assistant's **Connection** tab, leave **Home context tokens** at **0** to use the loaded model's reported window. A direct home connection assumes 4096 tokens when the server does not report it. Enter the actual server setting to use a larger window. This setting controls what Geany sends. The server controls how much the model can hold.

- In **LM Studio**, set **Context Length** when loading the model. In **Ollama**, use the context setting or start the server with `OLLAMA_CONTEXT_LENGTH`. In **Strata**, pass the window when serving the model, for example `strata launch --family coder --context 32k` if memory allows.
- Geany keeps the current request, selected source and attachments intact. It keeps recent diagnostics and conversation turns when space is limited. For large projects, the model can search for paths omitted from the preview. If the task itself exceeds the window, select a smaller fragment or ask for fewer files at a time.

[Ollama context](https://docs.ollama.com/context-length) · [LM Studio model loading](https://lmstudio.ai/docs/developer/rest/load) · [Strata launch](https://github.com/Niko1221/Strata/blob/v0.2.41/docs/TERMINAL_LAUNCH.md)

## Share a model from Geany

Activate any saved single AI profile. Click **Share the active model… → Start sharing**. Geany shows the address and generates a new sharing key. The server uses the profile and credentials selected at startup. With a hosted provider, client prompts go to that provider and use your account’s quota. Closing the window or clicking **Stop sharing** closes the listener and revokes the key.

- **On the LAN**, enter this computer's private IP under **Listening IP**. On the other PC, open the URL in a browser and paste the key. To use the share from another Geany, choose **Geany AI share**, enter the address and key, and select `geany-home`.
- **Over the internet with SSH**, leave the host listener at `127.0.0.1:8765`. On the client run `ssh -N -L 8765:127.0.0.1:8765 user@host`. While SSH is running, use `http://127.0.0.1:8765` in the browser or in Geany with the share key.
- **Over the internet with HTTPS**, publish the loopback listener through your reverse proxy with a TLS certificate. Open its HTTPS address in your browser. From Geany, select **Custom compatible API**, enter the full HTTPS `/v1/chat/completions` URL, `geany-home` and the share key.

The API serves `GET /v1/models` and `POST /v1/chat/completions` with Bearer authentication, text messages and non-streaming replies. The client sends its own prompt and any text it supplies. The share keeps your editor's files, logs and upstream key private.

See [OpenSSH](https://man.openbsd.org/ssh) and [reverse proxy configuration](https://caddyserver.com/docs/caddyfile/directives/reverse_proxy).

## Work on a project on another computer

Choose **Open a remote project over SSH…**. Fill in the host, login and key on the Connection tab. On Transfer, enter the absolute path of the remote `.geany` file and choose **Open project**.

Geany opens a local SSH cache of the project. After editing, use **Save remote** or enable **Auto upload on save** to send your edits back. Run remote commands in the SSH terminal. The project's location and the AI profile are independent.

[Set up SSH and work with remote files](panel-ssh.md)
