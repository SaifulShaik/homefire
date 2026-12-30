# The API

`homefire serve` starts a small web server that the app uses to talk to the engine. Other programs on the same computer can use it too. The chat endpoint follows the OpenAI format, so many existing tools work with it.

```bash
./build/homefire serve --model SmolLM2-135M-Instruct
```

The address is `http://127.0.0.1:4663`. On the keys of a phone, 4663 spells HOME. `--port` picks another one, and `--open` opens the app in the browser.

| Address | Purpose |
|---|---|
| `/` | The app itself |
| [`/health`](#get-health) | Is the engine ready? |
| [`/v1/models`](#get-v1models) and [`/v1/chat/completions`](#post-v1chatcompletions) | Chat, in the OpenAI format |
| [`/api/models`](#models) | Download, load and delete models |
| [`/api/chats`](#saved-chats) | Saved conversations |
| [`/metrics`](#get-metrics) and [`/api/steps`](#get-apisteps) | What the engine is doing |

Requests with a body need the header `Content-Type: application/json`. Times are seconds since the start of 1970.

## Who can use it

The server only listens on this computer, so nobody on the network or the internet can reach it. A website open in your browser could still try, because the browser runs on this computer too. That is why these requests are refused with status 403:

- The `Host` header isn't `127.0.0.1:4663` or `localhost:4663`.
- There is an `Origin` header, and it isn't Homefire's own address.
- There is a `Sec-Fetch-Site` header, and it says that another site sent the request.

## Errors

Every error has the same form, with a message that can be shown to a person:

```json
{"error": {"type": "invalid_request_error", "code": "too_long", "message": "This is too long for the model. ..."}}
```

`type` is `invalid_request_error` if the request has to change, and `server_error` if it doesn't.

| Status | `code` | What happened |
|---|---|---|
| 400 | `invalid_request` | The request isn't valid JSON, or a field has a wrong name or value |
| 400 | `too_long` | The conversation doesn't fit into the model |
| 403 | `not_allowed` | The request came from somewhere else, see above |
| 404 | `not_found` | There is no such address, chat or model |
| 404 | `model_not_loaded` | The request asks for another model than the one in use |
| 404 | `not_installed` | The model has to be downloaded first |
| 409 | `already_downloading` | Another model is being downloaded |
| 413 | `too_large` | The request is larger than 1 MB |
| 415 | `not_json` | The `Content-Type` header isn't `application/json` |
| 429 | `busy` | 32 answers are already waiting for their turn |
| 500 | `failed` | Something went wrong on this computer. For example, the disk is full |
| 503 | `no_model` | No model is loaded, or it is still loading, or it couldn't be loaded |

## GET /health

Says whether the engine can answer questions.

```json
{"status": "ready", "model": "SmolLM2-135M-Instruct", "version": "0.1.0"}
```

| `status` | Meaning |
|---|---|
| `no_model` | Nothing is loaded. `model` is `null` |
| `loading` | `model` is being loaded, or will be as soon as the answer before it is finished |
| `ready` | `model` can answer questions |
| `failed` | `model` couldn't be loaded. `message` says why |

## GET /v1/models

Lists the models on this computer.

```json
{"object": "list", "data": [{"id": "SmolLM2-135M-Instruct", "object": "model", "loaded": true}]}
```

`loaded` is true for the one that is in use.

## POST /v1/chat/completions

Answers the last message of a conversation.

```json
{
  "messages": [
    {"role": "system", "content": "You answer in one short sentence."},
    {"role": "user", "content": "What is the capital of France?"}
  ],
  "stream": true
}
```

| Field | Default | Meaning |
|---|---|---|
| `messages` | Needed | The conversation, oldest message first: 1 to 1,000 messages. `role` is `system`, `user` or `assistant`, and `content` is text of up to 100,000 bytes. Without a system message at the start, the model's usual one is used |
| `model` | The loaded one | Only to make sure that it is the right one |
| `stream` | `false` | `true` sends the answer while it is being written |
| `logprobs` | `false` | Adds how likely the model thought each token of the answer |
| `stream_options` | None | `{"include_usage": true}` adds the numbers to a streamed answer |
| `temperature` | 0.2 | How adventurous the answer is, from 0 (always the likeliest token) to 2 |
| `top_p` | 0.9 | Only use the likeliest tokens that together reach this share, from 0 to 1 |
| `top_k` | 0 | Only use this many of the likeliest tokens. 0 means all of them. Not part of the OpenAI format |
| `seed` | Random | The same seed gives the same answer again |
| `max_tokens` | 512 | The answer is cut off after this many tokens. `max_completion_tokens` means the same |
| `stop` | None | One text, or a list of up to 4. The answer ends right before any of them |
| `truncation` | `disabled` | What happens if the conversation is too long for the model. `disabled` refuses it with the code `too_long`. `auto` leaves out the oldest messages, see [below](#long-conversations) |

A field that isn't in this table is refused, so that nothing is ignored without telling you. The only exceptions are `n`, `presence_penalty`, `frequency_penalty` and `logprobs`, if they ask for what Homefire does anyway. A field set to `null` counts as left out.

### In one piece

```json
{
  "id": "chatcmpl-5f0c2a9d41e87b36",
  "object": "chat.completion",
  "created": 1798163102,
  "model": "SmolLM2-135M-Instruct",
  "choices": [
    {"index": 0, "message": {"role": "assistant", "content": "The capital of France is Paris."}, "finish_reason": "stop"}
  ],
  "usage": {"prompt_tokens": 31, "completion_tokens": 7, "total_tokens": 38, "prompt_tokens_details": {"cached_tokens": 16}},
  "timings": {"first_token_seconds": 0.29, "tokens_per_second": 87.1}
}
```

`finish_reason` is `stop` if the answer is complete, or `length` if it was cut off. `cached_tokens` is the part of the prompt that the cache still knew from an earlier question. `timings` isn't part of the OpenAI format. `first_token_seconds` counts from the moment the request arrived, so it includes waiting for other answers. `tokens_per_second` leaves out the first token, and is 0 if there was only one.

### As a stream

The answer arrives as [server-sent events](https://developer.mozilla.org/en-US/docs/Web/API/Server-sent_events): lines that start with `data: `, each followed by an empty line.

```text
data: {"id":"chatcmpl-5f0c2a9d41e87b36","object":"chat.completion.chunk","created":1798163102,"model":"SmolLM2-135M-Instruct","choices":[{"index":0,"delta":{"role":"assistant","content":""},"finish_reason":null}]}

data: {"id":...,"choices":[{"index":0,"delta":{"content":"The"},"finish_reason":null}]}

data: {"id":...,"choices":[{"index":0,"delta":{},"finish_reason":"stop"}]}

data: {"id":...,"choices":[],"usage":{...},"timings":{...}}

data: [DONE]
```

The event with the numbers only comes with `include_usage`. If something goes wrong after the start, an event with an `error` comes instead, in the form shown above, and the stream ends without `[DONE]`.

### How likely each token was

With `"logprobs": true`, each choice also has this, in one piece or in the parts of a stream:

```json
"logprobs": {"content": [{"token": " Paris", "logprob": -0.021, "bytes": [32, 80, 97, 114, 105, 115], "top_logprobs": []}]}
```

`logprob` is the natural logarithm of the chance that the model gave this token, before temperature, top-k and top-p. A character can consist of several tokens. Then only their `bytes` together are readable. Because of that, a part of a stream can have a token and no text yet.

### Long conversations

A model can only read a certain number of tokens at once: 8,192 for the SmolLM2 models. With `"truncation": "auto"`, the oldest messages are left out until the rest fits. The system message always stays, and so does the last question. If that one is too long by itself, the request is still refused. Some room is kept free for the answer: `max_tokens`, but at most a quarter of what the model can read.

If messages were left out, `dropped_messages` says how many, not counting the system message. It is part of an answer in one piece, or of the first event of a stream. The name and values of `truncation` come from OpenAI's newer Responses API.

### Stopping

To stop an answer, close the connection. The engine stops before its next step and frees the memory. This also works for an answer in one piece, and for one that is still waiting for its turn. Up to 8 answers are written at the same time, and more wait for a place.

## Models

### GET /api/models

Lists every model that Homefire can use, also those that aren't on this computer yet.

```json
{
  "models": [
    {
      "name": "SmolLM2-135M-Instruct",
      "status": "downloading",
      "loaded": false,
      "download_bytes": 271169733,
      "downloaded_bytes": 105000000,
      "memory_bytes": 151331328,
      "fits": true
    }
  ],
  "computer_memory_bytes": 8589934592
}
```

| Field | Meaning |
|---|---|
| `status` | `not_installed`, `downloading` or `installed` |
| `loaded` | It is the one in use |
| `download_bytes` | The size of all its files |
| `downloaded_bytes` | How much of that is on this computer. A download that was stopped keeps what it has |
| `memory_bytes` | How much memory its weights take up, with the number of bits that `--bits` sets. A conversation needs a little more |
| `fits` | Whether that is at most three quarters of this computer's memory. The rest is for everything else. A larger model isn't loaded |
| `message` | Why its last download failed. Left out if it didn't |

To follow a download, ask again every second or so.

### POST /api/models/download

Starts to download a model, or continues where an earlier download stopped. The response comes right away, with status 202 and the model as it is in the list above. Only one model can be downloaded at a time.

```json
{"model": "SmolLM2-135M-Instruct"}
```

Models come from `https://huggingface.co`. `homefire serve --mirror <address>` takes them from a copy of it instead, which is how the app's tests work without the internet. The files have to be the same ones either way, because the engine knows their checksums.

### DELETE /api/models/download

Stops the download, if there is one, and keeps what has arrived. The response is empty, with status 204.

### POST /api/models/load

Switches to another model, which has to be on this computer. The body names it, as for a download. The response comes right away, with status 202 and the same content as [`/health`](#get-health). The answers that are being written are finished first. Questions that are still waiting for the old model fail.

### DELETE /api/models/{name}

Deletes a model from this computer, including what an unfinished download left behind. If it is in use, the engine lets go of it. The response is empty, with status 204.

## Saved chats

Every chat is a file of its own, in the folder `Homefire/chats` of your user data. It is written to a temporary file first and then renamed, so a crash can't leave half a chat behind.

```json
{
  "id": "5f0c2a9d41e87b36",
  "title": "Capital of France",
  "created": 1798163102.25,
  "updated": 1798163110.5,
  "messages": [
    {"role": "user", "content": "What is the capital of France?"},
    {
      "role": "assistant",
      "content": "The capital of France is Paris.",
      "model": "SmolLM2-135M-Instruct",
      "finish_reason": "stop",
      "completion_tokens": 7,
      "first_token_seconds": 0.29,
      "tokens_per_second": 87.1
    }
  ]
}
```

A message needs a `role` and a `content`, with the same limits as for [`/v1/chat/completions`](#post-v1chatcompletions). An answer can also have the other fields shown here, and `dropped_messages`. Its `finish_reason` can be `stop`, `length`, `cancelled` or `failed`.

| Request | What it does | Response |
|---|---|---|
| `GET /api/chats` | Lists all chats, the latest one first | `{"chats": [...], "unreadable": []}`. The chats come without their messages. `unreadable` has the ids of files that are damaged |
| `POST /api/chats` | Saves a new chat. `title` and `messages` can be given | 201 and the chat, without its messages |
| `GET /api/chats/{id}` | Opens a chat | The chat |
| `PATCH /api/chats/{id}` | Replaces the `title`, the `messages`, or both. New messages also change `updated` | The chat, without its messages |
| `DELETE /api/chats/{id}` | Deletes a chat for good | Empty, with status 204 |

A title has 1 to 200 bytes. A chat that is created without one is called "New chat".

## GET /metrics

Numbers about the last minute, for the dashboard. They are worked out from the engine's latest steps, 10,000 at most. A number is `null` if nothing happened that it could be worked out from.

```json
{
  "gpu": "Apple M2",
  "running": 1,
  "waiting": 0,
  "cache_blocks": {"used": 14, "kept": 9, "total": 4096},
  "tokens_per_second": 87.1,
  "prompt_tokens_per_second": 131.5,
  "token_seconds": {"median": 0.0114, "p99": 0.0129},
  "first_token_seconds": {"median": 0.29, "p99": 0.34}
}
```

| Field | Meaning |
|---|---|
| `gpu` | The name of the graphics chip that runs the model, or `null` if the processor does |
| `running`, `waiting` | How many answers are being written, and how many wait for their turn |
| `cache_blocks` | The memory for what the model remembers, in blocks of 16 tokens. `used` counts those of running answers and those that are `kept` for later questions. There can be `total` |
| `tokens_per_second` | How fast answers are written, all together. Time without work doesn't count |
| `prompt_tokens_per_second` | How fast questions are read |
| `token_seconds` | How long a step takes that writes a token for each answer: the middle value, and the one that 99% stay below |
| `first_token_seconds` | How long it took until an answer began, waiting included |

## GET /api/cache

A map of the memory for what the model remembers.

```json
{"total": 4096, "block_tokens": 16, "blocks": [[0, 7, true], [1, 8, false]]}
```

Each entry is a block that is in use: its place, the number of the answer it belongs to, and whether that answer is over and the block only stays for later questions. Answers are numbered from 1, starting when the engine starts.

## GET /api/steps

A stream of [server-sent events](https://developer.mozilla.org/en-US/docs/Web/API/Server-sent_events) that begins now and never ends: one event for every step of the engine. In one step, the engine reads up to 32 tokens of questions, and writes one token for every answer that has begun.

```text
data: {"index":812,"start":1798163102.251,"seconds":0.0114,"read":0,"written":1,"running":1,"waiting":0}
```

The step that reads the last part of a question also writes the first token of the answer. A step that did neither is one in which the model decided to end its answer. If somebody reads the stream too slowly, the oldest steps are skipped, which shows in the `index`. While nothing happens, a line with only a colon comes every second.
