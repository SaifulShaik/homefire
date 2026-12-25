# The API

`homefire serve` starts a small web server that the app uses to talk to the engine. Other programs on the same computer can use it too. The chat endpoint follows the OpenAI format, so many existing tools work with it.

```bash
./build/homefire serve --model SmolLM2-135M-Instruct
```

The address is `http://127.0.0.1:4663`. On the keys of a phone, 4663 spells HOME. `--port` picks another one.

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
| 404 | `not_found` | There is no such address |
| 404 | `model_not_loaded` | The request asks for another model than the one in use |
| 413 | `too_large` | The request is larger than 1 MB |
| 415 | `not_json` | The `Content-Type` header isn't `application/json` |
| 429 | `busy` | 32 answers are already waiting for their turn |
| 500 | `engine_failed` | Something went wrong while the answer was being written |
| 503 | `no_model` | No model is loaded, or it is still loading, or it couldn't be loaded |

## GET /health

Says whether the engine can answer questions.

```json
{"status": "ready", "model": "SmolLM2-135M-Instruct", "version": "0.1.0"}
```

| `status` | Meaning |
|---|---|
| `no_model` | Nothing is loaded. `model` is `null` |
| `loading` | `model` is being loaded |
| `ready` | `model` can answer questions |
| `failed` | `model` couldn't be loaded. `message` says why |

## GET /v1/models

Lists the models on this computer.

```json
{"object": "list", "data": [{"id": "SmolLM2-135M-Instruct", "object": "model", "loaded": true}]}
```

`loaded` is true for the one that is in use.

## POST /v1/chat/completions

Answers the last message of a conversation. The `Content-Type` header has to be `application/json`.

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
| `stream_options` | None | `{"include_usage": true}` adds the numbers to a streamed answer |
| `temperature` | 0.2 | How adventurous the answer is, from 0 (always the likeliest token) to 2 |
| `top_p` | 0.9 | Only use the likeliest tokens that together reach this share, from 0 to 1 |
| `top_k` | 0 | Only use this many of the likeliest tokens. 0 means all of them. Not part of the OpenAI format |
| `seed` | Random | The same seed gives the same answer again |
| `max_tokens` | 512 | The answer is cut off after this many tokens. `max_completion_tokens` means the same |
| `stop` | None | One text, or a list of up to 4. The answer ends right before any of them |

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
  "usage": {"prompt_tokens": 31, "completion_tokens": 7, "total_tokens": 38},
  "timings": {"first_token_seconds": 0.29, "tokens_per_second": 87.1}
}
```

`finish_reason` is `stop` if the answer is complete, or `length` if it was cut off. `timings` isn't part of the OpenAI format. `tokens_per_second` leaves out the first token, and is 0 if there was only one.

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

To stop an answer, close the connection. The engine stops before its next step and frees the memory. This also works for an answer in one piece, and for one that is still waiting for its turn. Answers are written one after the other.
