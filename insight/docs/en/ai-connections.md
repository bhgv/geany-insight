# Shared AI Connections

Open **Tools → AI Connections…** or **AI Connections…** in any assistant. The same named profiles serve source lookup, editor/project review, documentation/comments, local terminal, SSH, compiler messages and program help. Open assistant windows share profile selection and receive updated connection settings. Previously saved endpoint/model/Python settings are imported into Default; the old settings file remains a nonsecret compatibility mirror.

![Shared AI request flow](../media/ai-connections.svg)

A profile contains a name, API address, model ID, Python 3 interpreter, optional API key and key environment variable. The provider preset supplies a starting address. Cloud profiles use HTTPS. The home profiles accept loopback and private LAN addresses over HTTP or HTTPS.

Add, Update and Remove manage up to 16 profiles; one must remain. The profile selector in every assistant selects one connection. Existing connection fields can be edited; Send saves those fields back into the selected shared profile. Connection settings live in `insight-ai-profiles.conf`. Query/context/conversation/answers are not stored there. Changing connections does not send a request.

Keys stay in memory by default; an environment variable can supply the key when the profile key is empty. **Save API key in private config (not encrypted)** explicitly opts that profile into plaintext persistence using the platform's private-file creation mode. Clear that option and Update to omit the key from the next saved configuration. This is not an encrypted credential vault. Key fields are masked. The nonsecret legacy mirror does not contain keys.

## Connect step by step

1. Open **Connection Wizard…** in the assistant's always-visible profile row or in **AI Connections…**. Choose your provider and click **Next**. The wizard fills in the profile name, sample API endpoint and key environment variable, and looks for Python on your PATH.
2. Open **Open provider setup guide** and follow your provider's API account setup. Create an API key and copy the exact model ID available to your account. For a custom server, start the server and copy its full chat/completions URL and model ID. For Qwen, replace the sample URL with the complete endpoint for your workspace and region.
3. Enter the model ID and either paste the key or leave the key field empty and set the suggested environment variable before starting Geany. A local server may work without a key. If Python is missing from PATH, enter the path to a Python 3 executable.
4. Click **Test connection**. The wizard sends a short sample request, which may consume API quota. It sends no source, history or attachments. For HTTP 401 or 403, check the key and account access. For HTTP 404, check the endpoint and model ID. For HTTP 429, check quota or rate limits.
5. Click **Save and activate**. The new profile is shared by the assistants. You can save before testing. A pasted key lasts until Geany closes unless you explicitly enable key storage.

Once connected, open the [console assistant](console-ai.md) or [editor assistant](editor-ai.md). Enter a question, review the context and attachments, then click **Send**. Review code suggestions in Diff/Merge before applying them.


In **AI Connections…**, select a profile and click **Test connection**. The test uses the fields currently displayed, including unsaved changes. To keep your changes, click **Update profile** after testing. Click **Use selected profile** to switch all open assistants to the saved profile. The **Active profile** column follows the shared selection. In comparison mode, the manager shows the mode above the profile fields.

## Home servers on Windows or Linux

Start the model server, then choose its provider in **Tools → AI Connections… → Connection Wizard…**.

| Provider | Same PC | Another PC on the home network |
| --- | --- | --- |
| LM Studio | Start the server on the **Developer** page. Use `http://127.0.0.1:1234`. | Turn on **Serve on Local Network** and copy the displayed address. Enter the API token if **Require Authentication** is enabled. |
| Ollama | Start the app or run `ollama serve`. Install a local model with `ollama pull MODEL`. Use `http://127.0.0.1:11434`. | Set `OLLAMA_HOST=0.0.0.0:11434` on the server and restart Ollama. Use the server IP in Geany. A proxy that requires authentication can use a Bearer key. It must expose `/api/tags`, `/api/show` and `/v1/chat/completions` on the same base address. |
| Strata (Niko1221) | Start a model in **Serving** and copy the displayed address. The CLI server commonly uses `http://127.0.0.1:8080`. | Enable network access in **Serving**, or bind with `--host 0.0.0.0` and configure a key. Enter the server IP and port in Geany, and enter the key separately. |

Allow the server port in the Windows private-network firewall profile or Linux server firewall. Use plain HTTP on a trusted network. Home profiles accept the server address, a base ending in `/v1`, or a full `/v1/chat/completions` endpoint. Use brackets around IPv6 addresses. Select **List models** or enter the model ID manually. Then click **Test connection** and **Save and activate**. In the manager, use **Add profile** or **Update profile**, then **Use selected profile** to switch every assistant immediately.

![Home profiles in AI Connections with a test server](../media/ai-home-connections.jpg)

The synthetic connection test samples chat, single-file edit JSON and multi-turn project JSON. A model that replies in plain text can still explain errors. A failed project test means project and automatic edits may be unavailable for that model. Automatic mode also needs an open project and a local build or test recipe. The test also samples regression-test and debugger-request formats. Results on real tasks depend on the model and project settings.

For a first edit, select a few lines, open **Open in AI Assistant…**, and send a specific edit request. Inspect the proposal in Diff/Merge, click **Apply**, and save. For project files, applied edits are also recorded in project history.

Home profiles use one server, bypass environment HTTP proxies, reject redirects, and exclude Ollama cloud models. On versions of Ollama that support cloud features, set `OLLAMA_NO_CLOUD=1` on the server to use its local-only mode. **Cancel request** closes the connection and discards the reply. The server controls when inference stops.

Server setup references: [LM Studio](https://lmstudio.ai/docs/developer/core/server/serve-on-network), [Ollama](https://docs.ollama.com/faq), [Strata](https://github.com/Niko1221/Strata/blob/v0.2.41/docs/DETAILS.md).

## Parallel answers

Home profiles use one server per request. For other profiles, mark **Include in parallel comparison** on between one and four profiles and Update each. Choose **Compare checked AI profiles** in an assistant, inspect the visible context/prompt/attachments, then Send. Every chosen API receives its own captured copy of the same prompt/context/code/history. Requests run concurrently; subsequent connection edits cannot change those snapshots.

**Compare AI Answers** has a separate tab for each profile. Results and failures appear independently. Inspect explanations, suggested commands and any replacement source, copy an explanation, then **Use selected answer**. Other requests are cancelled. Cancel requests, the parent Cancel button or closing the comparison discards the pending choice. A failed or unfinished answer cannot be selected; a completed answer may be used while another is still pending.

The chosen console answer uses the existing command-insertion and guarded Diff/Merge review. The chosen editor answer stages a variant in the existing editable review, with accumulated requirements and variant Undo/Redo. No answer automatically applies source changes or runs a command. Cancelling a comparison leaves source and accepted variants intact. Provider requests already received cannot be retracted by local cancellation.

## Lookup and context entry points

**Search → Look up selection with AI…** and the editor popup capture an ordinary selection up to 64 KiB, or the caret word when empty. The editable assistant context shows exactly that text; Send is explicit. This is AI explanation/lookup, without a claim that the model performed live web research. Use Search Web for browser searches.

**Ask AI…** in the help viewer captures selected rendered help text, or a bounded page excerpt (64 KiB). **Ask AI about messages…** in compiler/messages/status popup menus captures the selected row or up to 200 recent rows within 64 KiB. Review context before sending. Attach the current file explicitly if a code proposal is needed.

Editor documentation, comment generation, naming and algorithm tasks use these same profiles through the existing standard-task list. Local terminal and SSH buttons use the same assistant and selection controls. Each conversation retains its own source attachment and history; shared connection settings do not combine those contexts.

## Diff/Merge tabs and AI answers

Controls above the source panes are grouped into **Files and comparison**, **Merge and history**, **View**, **Search**, **Replace**, and **Navigation** tabs. Controls use roughly two thirds of their former size; source text retains its font size. Overflowing tab contents can be scrolled.

After choosing a parallel response, **AI answers** compares any completed answer with the captured source or another answer. Left selects the source or an original answer; Right selects a working answer. Manual Result corrections stay with each right answer when switching. The explanation follows the answer. Applying still checks the actual captured source buffer, including when comparing two answers.

Only successful responses completed at selection time are retained; pending requests are cancelled. Choices belong to the current round. Navigating accepted variants in the editor assistant clears these choices while preserving the normal variant Undo/Redo history.

All three code panes use the editor lexer and palette for the file type. Coloring refreshes after text changes rather than cursor movement; work is bounded to 1 MiB and 20,000 style transitions per pane.

![Tabs and answer comparison](../media/diff-answer-tabs.svg)

## Connection fields, collapse and a unified conversation screen

API URL, model, key and helper executable fields have purpose tooltips and expand with the window. The **Collapse** tab folds the top block down to its tab strip; select another tab to restore its content. The conversation receives the freed height.

In the regular AI window, input and replies share one black screen. Earlier messages are protected; edit the current request after **You>**. **Enter** inserts a line; **Ctrl+Enter** or **Send** submits. Native selection, copy and paste are supported. Select a saved request to edit it before resending. Command actions, attachments and answer variants are in the upper tabs. The editor assistant retains its main Diff / Merge area for reviewing code.

Initial geometry is bounded to the current monitor's work area, accounting for the titlebar. Title buttons minimize, maximize/restore and close the window. Resizing gives free space primarily to the conversation screen (or code comparison in the editor assistant).
