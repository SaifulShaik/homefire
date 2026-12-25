// The small parts that only work with text.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { exchangesOf } from '../src/chat/exchanges.ts';
import { titleFrom } from '../src/chat/title.ts';
import { readEvents } from '../src/engine/events.ts';
import { groupsOf } from '../src/sidebar/days.ts';
import { search } from '../src/sidebar/search.ts';

test('titles come from the first line with something in it', () => {
  const cases = {
    'What is a token?': 'What is a token?',
    '\n\n  ## Fix   this\ncode': 'Fix this',
    '```\nx = 1\n```': 'x = 1',
    '\n \n': 'New chat',
    'Write a Python function that converts Celsius to Fahrenheit': 'Write a Python function that converts Celsius…',
  };
  for (const [question, title] of Object.entries(cases)) assert.equal(titleFrom(question), title);
  for (const letter of ['a', 'é', '語', '🔥']) assert.ok(Buffer.byteLength(titleFrom(letter.repeat(500))) <= 200, letter);
  assert.equal(titleFrom('🔥'.repeat(60)), `${'🔥'.repeat(48)}…`, 'no letter is cut in half');
});

test('events can be cut anywhere', async () => {
  const bytes = new TextEncoder().encode('data: {"a":"é🔥"}\n\n: still here\n\ndata: two\n\ndata: [DONE]\n\n');
  for (let size = 1; size < bytes.length; ++size) {
    const stream = new ReadableStream({
      start(controller) {
        for (let i = 0; i < bytes.length; i += size) controller.enqueue(bytes.slice(i, i + size));
        controller.close();
      },
    });
    assert.deepEqual(await Array.fromAsync(readEvents(stream)), ['{"a":"é🔥"}', 'two', '[DONE]']);
  }
});

test('leaving a stream closes its connection', async () => {
  let closed = false;
  const stream = new ReadableStream({ pull: (controller) => controller.enqueue(new TextEncoder().encode('data: x\n\n')), cancel: () => { closed = true; } });
  for await (const _ of readEvents(stream)) break;
  assert.ok(closed);
});

test('puts questions and answers together', () => {
  const roles = (list) => exchangesOf(list.map((role) => ({ role, content: '' }))).map(({ index, question, answer }) => [index, question?.role, answer?.role]);
  assert.deepEqual(roles(['user', 'assistant', 'user']), [[0, 'user', 'assistant'], [2, 'user', undefined]]);
  assert.deepEqual(roles(['system', 'assistant', 'assistant', 'user', 'user']), [[0, 'system', undefined], [1, undefined, 'assistant'], [2, undefined, 'assistant'], [3, 'user', undefined], [4, 'user', undefined]]);
  assert.deepEqual(roles([]), []);
});

test('sorts chats into the days of the calendar', () => {
  const now = new Date(2026, 10, 3, 0, 30);  // half an hour after midnight
  const at = (...date) => ({ id: date.join(), title: '', created: 0, updated: new Date(...date).getTime() / 1000 });
  const chats = [at(2026, 10, 3, 0, 31), at(2026, 10, 3, 0, 1), at(2026, 10, 2, 23, 59), at(2026, 10, 2, 0, 0), at(2026, 10, 1, 23, 59), at(2026, 9, 27, 0, 0), at(2026, 9, 26, 23, 0), at(2026, 9, 4), at(2026, 9, 3), at(2026, 8, 30), at(2025, 11, 31)];
  assert.deepEqual(groupsOf(chats, now).map(({ name, chats }) => [name, chats.length]), [
    ['Today', 2], ['Yesterday', 2], ['Last 7 days', 2], ['Last 30 days', 2], ['October 2026', 1], ['September 2026', 1], ['December 2025', 1]]);
  assert.deepEqual(groupsOf([], now), []);
});

test('finds chats by their title and by what was said', () => {
  const chats = ['Paris', 'Été in Nice', 'Code (C++)'].map((title, i) => ({ id: String(i), title, created: 0, updated: 0 }));
  const texts = { 0: { text: 'The capital of France is Paris, and it is large. '.repeat(5) }, 1: { text: 'Sunny beaches' } };
  const find = (query) => [...search(chats, texts, query)].map(([id, excerpt]) => (excerpt ? `${id}: ${excerpt.before}[${excerpt.match}]${excerpt.after}` : id));
  assert.deepEqual(find('paris'), ['0']);
  assert.deepEqual(find('ÉTÉ'), ['1']);
  assert.deepEqual(find('  beach   nice '), ['1: Sunny [beach]es']);
  assert.deepEqual(find('france'), ['0: The capital of [France] is Paris, and it is large. The capital of France is Paris,…']);
  assert.deepEqual(find('large'), ['0: …and it is [large]. The capital of France is Paris, and it is large. The…']);
  assert.deepEqual(find('c++)'), ['2']);
  assert.deepEqual(find('.*'), []);
  assert.deepEqual(find('paris beach'), []);
  assert.deepEqual(find('\ud800'), []);
});
