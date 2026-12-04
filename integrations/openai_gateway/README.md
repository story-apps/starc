# GPT-6 Luna chat gateway

`openai_text.py` is a drop-in replacement for the Django handler supplied by the user.
It is **not deployed by the desktop application**. Install it first, keeping the existing
URL, `STARC_API_KEY`, `STARC_API_OPENAI_KEY` and URL routing. No server database migration
is required. Old plain-text requests and `instructions`/`schema` requests remain supported.

## Transport and context window

The new cloud module sends an authenticated `starc-chat-v1` JSON envelope in the existing
`prompt` field. Its HMAC covers the exact prompt plus email, as before. Unlike ordinary
editor generation, chat envelopes are not followed by a legacy language instruction.

The gateway builds Responses API messages in this order:

1. Stable developer instructions.
2. Whole historical user/assistant messages, oldest first.
3. The current question, which becomes history on the next turn.
4. Current document/project sources and the research protocol.

Source snapshots are deliberately last, so changes to the document or search page do not
invalidate the preceding conversation. At most three explicit cache boundaries cover the
instructions and latest two actual user questions. Context-change notices do not displace
the previous question's boundary. Cache keys are scoped to account and chat; the default
cache lifetime is 30 minutes. Actual cache hits must be verified from live
`usage.input_tokens_details.cached_tokens`; local tests check request structure only.

The context window is **1,050,000 tokens**. Reserving 16,384 tokens for output (including
reasoning) and 1,024 for framing leaves **1,032,592 input tokens**, shared by instructions,
history, question and sources. The handler calls `POST /v1/responses/input_tokens` with the
actual model and messages; it does not guess tokens from character counts. If necessary,
a binary search retains the longest fitting suffix of whole exchanges. The current
question and sources are never truncated. Full history remains in the client's SQLite
file. A current question/context that cannot fit even without history gets HTTP 413.

## Required server configuration

- Deploy this view **before releasing the updated client**. The old view would treat the
  envelope as plain text and cannot provide message-boundary caching or token budgeting.
- The forwarding proxy must support `/responses/input_tokens` as well as `/responses`
  and pass GPT-6 cache options. Counting failure returns HTTP 502; it never sends an
  unmeasured oversized request.
- Allow large request bodies through Django and the proxy, for example
  `DATA_UPLOAD_MAX_MEMORY_SIZE = 64 * 1024 * 1024` with a corresponding reverse-proxy
  body limit. Django's default 2.5 MB can reject histories that fit the token window.
- Align proxy/worker timeouts with the handler's 540-second deadline. Counting calls
  allow up to 30 seconds; generation up to 300 seconds within the remaining deadline.
  Desktop chat and its network request use 600 seconds. Ordinary editor tools retain
  their existing limits. Terminal network failures release the untagged transport once;
  the session still consumes late responses safely.
- The response preserves OpenAI usage and includes `starc_context` budget metadata.
  Client diagnostics report input, cached, cache-write and output tokens instead of
  dumping the growing prompt into the log.

References:

- https://developers.openai.com/api/docs/models/gpt-6-luna
- https://developers.openai.com/api/docs/guides/prompt-caching
- https://developers.openai.com/api/docs/guides/counting-tokens

Run mocked tests without paid API calls:

```sh
python -m pip install django requests
python -m unittest discover -s integrations/openai_gateway -v
```

Tests cover multilingual long messages, exact budget boundaries, whole-exchange overflow,
context notices, stable prefixes across turns/document switches, HMAC validation, both
legacy contracts, failed token counting and incomplete generation. Live proxy support and
provider cache hits still need checking after deployment.
