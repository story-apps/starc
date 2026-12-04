"""Drop-in replacement for the supplied Django handler. Deploy before the new client."""
import copy
import hashlib
import hmac
import json
import os
import re
import time

import requests as http_requests
from django.http import HttpResponse, JsonResponse
from django.views.decorators.csrf import csrf_exempt
from django.views.decorators.http import require_POST

OPENAI_BASE = 'https://forward.storyapps.dev:4444/openai/v1'
# https://developers.openai.com/api/docs/models/gpt-6-luna
CONTEXT_TOKENS = 1_050_000
OUTPUT_TOKENS = 16_384
FRAMING_RESERVE = 1_024
INPUT_BUDGET = CONTEXT_TOKENS - OUTPUT_TOKENS - FRAMING_RESERVE


class ChatRequestError(ValueError):
    def __init__(self, message, status=400):
        super().__init__(message)
        self.status = status


def parse_chat(prompt):
    try:
        data = json.loads(prompt)
    except (ValueError, TypeError):
        return None
    if not isinstance(data, dict) or data.get('format') != 'starc-chat-v1':
        return None  # Plain prompts and user-authored JSON retain the legacy contract.
    for key in ('chat_id', 'instructions', 'context', 'question'):
        if not isinstance(data.get(key), str):
            raise ChatRequestError(f'Invalid chat field: {key}')
    if not data['question'].strip() or not data['chat_id']:
        raise ChatRequestError('Missing chat ID or question')
    if not isinstance(data.get('history'), list):
        raise ChatRequestError('Invalid chat history')
    for message in data['history']:
        if (not isinstance(message, dict) or message.get('role') not in ('user', 'assistant')
                or not isinstance(message.get('content'), str)):
            raise ChatRequestError('Invalid history message')
    return data


def text_message(role, text):
    return {'role': role, 'content': text if role == 'assistant' else [
        {'type': 'input_text', 'text': text}]}


def chat_input(chat, start=0):
    return ([text_message('developer', chat['instructions'])]
            + [text_message(m['role'], m['content']) for m in chat['history'][start:]]
            + [text_message('user', chat['question']), text_message('user', chat['context'])])


def fit_chat(chat, count_tokens):
    """Keep the longest fitting suffix of whole exchanges, measured by OpenAI.

    GPT-6 has no published exact local tokenizer. Failed counting never falls
    back to a character/token guess. Current sources and question stay intact.
    """
    measured = {}
    def count(start):
        if start not in measured:
            value = count_tokens(chat_input(chat, start))
            if type(value) is not int or value < 0:
                raise ChatRequestError('Invalid response from the token counter', 502)
            measured[start] = value
        return measured[start]
    if count(0) <= INPUT_BUDGET:
        return chat_input(chat), 0, measured[0]
    history = chat['history']
    starts = [i for i, m in enumerate(history)
              if i > 0 and m['role'] == 'user' and m.get('kind') != 'context']
    starts.append(len(history))
    if count(starts[-1]) > INPUT_BUDGET:
        raise ChatRequestError('The current question and sources exceed the model context window.', 413)
    lo, hi = 0, len(starts) - 1
    while lo < hi:
        mid = (lo + hi) // 2
        if count(starts[mid]) <= INPUT_BUDGET:
            hi = mid
        else:
            lo = mid + 1
    start = starts[lo]
    return chat_input(chat, start), start, count(start)


def cache_boundaries(messages, history=None):
    """Three boundaries: instructions and the latest two actual user questions.

    The current question becomes history on the next turn. Keep the prior question's
    boundary for lookup even when many context-change notices have been appended.
    Volatile source context always comes last, outside the reusable prefix.
    """
    result = copy.deepcopy(messages)
    eligible = [i for i in range(1, len(result) - 2) if result[i]['role'] == 'user'
                and (history is None or history[i - 1].get('kind') != 'context')]
    eligible.append(len(result) - 2)
    for index in [0] + eligible[-2:]:
        result[index]['content'][-1]['prompt_cache_breakpoint'] = {'mode': 'explicit'}
    return result


@csrf_exempt
@require_POST
def openai_text(request):
    email = request.POST.get('email', '')
    prompt = request.POST.get('prompt', '')
    instructions = request.POST.get('instructions', '')
    schema = request.POST.get('schema', '')
    is_structured = 'instructions' in request.POST or 'schema' in request.POST
    secret = os.environ.get('STARC_API_KEY', '')
    if not secret:
        return JsonResponse({'error': 'Service authentication is not configured'}, status=503)
    signed = prompt + instructions + schema + email if is_structured else prompt + email
    expected = hmac.new(secret.encode(), signed.encode(), hashlib.sha256).hexdigest()
    if not hmac.compare_digest(expected, request.POST.get('hash', '')):
        return JsonResponse({'error': 'Invalid hash'}, status=403)
    model = request.POST.get('model', 'gpt-6-luna')
    payload = {'model': model, 'input': prompt, 'user': email,
               'prompt_cache_key': request.POST.get('chat_id', email)}
    headers = {'Authorization': 'Bearer ' + os.environ.get('STARC_API_OPENAI_KEY', ''),
               'Content-Type': 'application/json'}
    deadline = time.monotonic() + 540
    metadata = None
    try:
        chat = parse_chat(prompt)
        if chat is not None:
            if is_structured or model != 'gpt-6-luna':
                raise ChatRequestError('Chat v1 requires gpt-6-luna without legacy structured-output fields')
            def count_tokens(messages):
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise ChatRequestError('Token counting timed out', 504)
                response = http_requests.post(OPENAI_BASE + '/responses/input_tokens', headers=headers,
                    json={'model': model, 'input': messages}, timeout=(10, min(30, remaining)))
                if response.status_code != 200:
                    raise ChatRequestError('The proxy could not count input tokens. Check /responses/input_tokens support.', 502)
                try:
                    return response.json()['input_tokens']
                except (ValueError, KeyError, TypeError):
                    raise ChatRequestError('Invalid response from the token counter', 502)
            messages, dropped, tokens = fit_chat(chat, count_tokens)
            payload.update(input=cache_boundaries(messages, chat['history'][dropped:]),
                max_output_tokens=OUTPUT_TOKENS, prompt_cache_options={'mode': 'explicit', 'ttl': '30m'},
                prompt_cache_key=hashlib.sha256((email + '/' + chat['chat_id']).encode()).hexdigest())
            metadata = {'input_tokens': tokens, 'history_messages_omitted': dropped,
                        'context_window': CONTEXT_TOKENS, 'max_output_tokens': OUTPUT_TOKENS}
        else:
            if instructions:
                payload['instructions'] = instructions
            if schema:
                try:
                    schema_json = json.loads(schema)
                except ValueError:
                    raise ChatRequestError('Invalid schema')
                payload['text'] = {'format': {'type': 'json_schema',
                    'name': re.sub(r'[^a-zA-Z0-9_-]', '_', request.POST.get('schema_name', ''))[:64] or 'response',
                    'schema': schema_json, 'strict': request.POST.get('strict', 'true').lower() == 'true'}}
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise ChatRequestError('Request timed out', 504)
        response = http_requests.post(OPENAI_BASE + '/responses', headers=headers,
                                      json=payload, timeout=(10, min(300, remaining)))
        try:
            data = response.json()
        except ValueError:
            return HttpResponse(response.text, status=response.status_code, content_type='text/plain')
        if not isinstance(data, dict):
            raise ChatRequestError('Invalid response from the AI service', 502)
        if (is_structured or chat is not None) and response.status_code == 200:
            refused = any(c.get('type') == 'refusal' for item in data.get('output') or []
                          for c in item.get('content') or [])
            if data.get('status') != 'completed' or refused:
                return JsonResponse({'error': 'Model refused' if refused else f"Response status is {data.get('status')}",
                    'status': data.get('status'), 'incomplete_details': data.get('incomplete_details'),
                    'usage': data.get('usage')}, status=502)
        if metadata is not None:
            data['starc_context'] = metadata
        return JsonResponse(data, status=response.status_code)
    except ChatRequestError as error:
        return JsonResponse({'error': str(error)}, status=error.status)
    except (http_requests.RequestException, ValueError) as error:
        return JsonResponse({'error': f'OpenAI request failed: {type(error).__name__}'}, status=502)
