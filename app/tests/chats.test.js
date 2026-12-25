// What happens in the chats, with the real engine but without a browser.
import assert from 'node:assert/strict';
import { after, afterEach, before, beforeEach, test } from 'node:test';
import { Chats } from '../src/chat/chats.ts';
import { Api } from '../src/engine/api.ts';
import { startEngine, until } from './support/engine.js';

let engine, api, chats;
before(async () => { engine = await startEngine(); });
after(() => engine.close());
beforeEach(() => {
  api = new Api(engine.url);
  chats = new Chats(api);
});
afterEach(() => Object.assign(engine, { delay: 0, refuse: null, requests: [], leftEarly: 0 }));

const conversation = (id) => chats.read().conversations[id];
const isDone = (id) => until(() => conversation(id).writing === null && !chats.saves.has(id), 'the end of the answer');
const isWriting = (id) => until(() => conversation(id).writing?.content.length > 10, 'the first words');
const saved = async (id) => (await api.openChat(id)).messages;
async function ask(text, id = null) {
  const chat = await chats.ask(id, text);
  await isDone(chat);
  return chat;
}

test('asks, shows the answer while it grows, and saves it with its numbers', async () => {
  engine.delay = 1;
  const lengths = [];
  chats.subscribe(() => lengths.push(Object.values(chats.read().conversations)[0]?.writing?.content.length ?? 0));
  const id = await chats.ask(null, '# What is 42?\nPlease explain.');
  assert.deepEqual(await saved(id), [{ role: 'user', content: '# What is 42?\nPlease explain.' }], 'the question is safe before there is an answer');
  await isDone(id);
  assert.ok(new Set(lengths).size > 10, 'the answer grows');
  const [question, answer] = conversation(id).messages;
  assert.equal(question.role, 'user');
  assert.ok(answer.content.length > 10 && answer.completion_tokens > 10 && answer.tokens_per_second > 0 && answer.first_token_seconds > 0);
  assert.equal(answer.model, 'tiny-grouped-tied');
  assert.deepEqual(await saved(id), conversation(id).messages);
  assert.equal(chats.read().list[0].title, 'What is 42?');
});

test('sends the whole chat, and keeps the latest one at the top', async () => {
  const first = await ask('is 42'), second = await ask('is 43');
  assert.deepEqual(chats.read().list.slice(0, 2).map(({ id }) => id), [second, first]);
  await ask('and 44', first);
  assert.deepEqual(chats.read().list.slice(0, 2).map(({ id }) => id), [first, second]);
  assert.deepEqual((await saved(first)).map(({ role }) => role), ['user', 'assistant', 'user', 'assistant']);
});

test('stops at once and keeps what was written', async () => {
  engine.delay = 5;
  const id = await chats.ask(null, 'is 42');
  await isWriting(id);
  const start = performance.now();
  chats.stop(id);
  await isDone(id);
  assert.ok(performance.now() - start < 500);
  const [, answer] = conversation(id).messages;
  assert.equal(answer.finish_reason, 'cancelled');
  assert.ok(answer.content.length > 10);
  assert.equal(conversation(id).problem, null);
  assert.deepEqual(await saved(id), conversation(id).messages);
  await until(() => engine.leftEarly === 1, 'the engine to notice');
});

test('a question that was stopped before the first word has no answer, and can be asked again', async () => {
  engine.delay = 300;
  const id = await chats.ask(null, 'is 42');
  chats.stop(id);
  await isDone(id);
  assert.equal(conversation(id).messages.length, 1);
  engine.delay = 0;
  chats.tryAgain(id);
  await isDone(id);
  assert.equal((await saved(id)).length, 2);
});

test('trying again replaces the answer, but only if there is a new one', async () => {
  const id = await ask('is 42');
  const old = conversation(id).messages;
  engine.delay = 300;
  chats.tryAgain(id);
  assert.equal(conversation(id).messages.length, 1, 'the old answer is out of sight');
  chats.stop(id);
  await isDone(id);
  assert.deepEqual(conversation(id).messages, old);

  engine.refuse = ({ url }) => url.startsWith('/v1/chat');
  chats.tryAgain(id);
  await isDone(id);
  assert.deepEqual(conversation(id).messages, old);
  assert.equal(conversation(id).problem, 'The disk is full.');
  assert.deepEqual(await saved(id), old);

  engine.refuse = null;
  engine.delay = 0;
  chats.tryAgain(id);
  await isDone(id);
  assert.equal(conversation(id).problem, null);
  assert.equal(conversation(id).messages.length, 2);
  assert.notEqual(conversation(id).messages[1].content, old[1].content);
  assert.deepEqual(await saved(id), conversation(id).messages);
});

test('editing replaces everything after the question, and a title that came from it', async () => {
  const id = await ask('is 42');
  await ask('is 43', id);
  await chats.edit(id, 2, 'is 44');
  await isDone(id);
  assert.deepEqual((await saved(id)).filter(({ role }) => role === 'user').map(({ content }) => content), ['is 42', 'is 44']);
  assert.equal(chats.read().list[0].title, 'is 42');
  await chats.edit(id, 0, 'is 45');
  await isDone(id);
  assert.equal((await saved(id)).length, 2);
  assert.equal((await api.openChat(id)).title, 'is 45');
  await chats.rename(id, 'My numbers');
  await chats.edit(id, 0, 'is 46');
  await isDone(id);
  assert.equal((await api.openChat(id)).title, 'My numbers');
});

test('a long chat loses its oldest messages, and says how many', async () => {
  const id = await ask('is 42');
  for (let i = 0; i < 4 && !conversation(id).messages.at(-1).dropped_messages; ++i) await ask('is 43', id);
  const { dropped_messages: dropped } = conversation(id).messages.at(-1);
  assert.ok(dropped >= 1);
  assert.equal((await saved(id)).at(-1).dropped_messages, dropped);
});

test('an answer that breaks off is kept and marked, and the reason is shown', async () => {
  engine.delay = 5;
  const id = await chats.ask(null, 'is 42');
  await isWriting(id);
  for (const answer of engine.answers) answer.destroy();
  await isDone(id);
  assert.equal(conversation(id).messages[1].finish_reason, 'failed');
  assert.ok(conversation(id).messages[1].content.length > 10);
  assert.match(conversation(id).problem, /The engine stopped in the middle of the answer/);
  assert.equal((await saved(id))[1].finish_reason, 'failed');
});

test('says if an answer could not be saved, and saves it later', async () => {
  engine.refuse = ({ method }) => method === 'PATCH';
  const id = await ask('is 42');
  assert.equal(conversation(id).unsaved, 'The disk is full.');
  assert.equal((await saved(id)).length, 1);
  engine.refuse = null;
  await chats.saveAgain();
  assert.equal(conversation(id).unsaved, null);
  assert.deepEqual(await saved(id), conversation(id).messages);
});

test('a question that is refused changes nothing', async () => {
  const id = await ask('is 42');
  const old = conversation(id).messages;
  await assert.rejects(chats.ask(id, 'ü'.repeat(60_000)), /too long/);
  engine.refuse = ({ method }) => method !== 'GET';
  await assert.rejects(chats.ask(id, 'is 43'), /disk is full/);
  await assert.rejects(chats.edit(id, 0, 'is 43'), /disk is full/);
  const { list } = chats.read();
  await assert.rejects(chats.ask(null, 'is 43'), /disk is full/);
  assert.deepEqual([conversation(id).messages, conversation(id).writing, chats.read().list], [old, null, list]);
});

test('a question that is too long for the model is saved, with the reason', async () => {
  const id = await ask('word '.repeat(400));
  assert.match(conversation(id).problem, /too long for the model/);
  assert.equal((await saved(id)).length, 1);
});

test('two chats can be answered at the same time', async () => {
  engine.delay = 2;
  const [one, two] = await Promise.all([chats.ask(null, 'is 42'), chats.ask(null, 'is 43')]);
  await until(() => conversation(one).writing?.content && conversation(two).writing?.content);
  await assert.rejects(chats.ask(one, 'is 44'), /still being answered/);
  chats.stop(one);
  await Promise.all([isDone(one), isDone(two)]);
  assert.equal(conversation(one).messages[1].finish_reason, 'cancelled');
  assert.notEqual(conversation(two).messages[1].finish_reason, 'cancelled');
});

test('a chat that is deleted while it is being answered stays deleted', async () => {
  engine.delay = 5;
  const id = await chats.ask(null, 'is 42');
  await isWriting(id);
  await chats.delete(id);
  await new Promise((done) => setTimeout(done, 100));
  assert.equal(conversation(id), undefined);
  assert.ok(!chats.read().list.some((chat) => chat.id === id));
  await assert.rejects(api.openChat(id), { code: 'not_found' });
});

test('notices what another window did', async () => {
  const id = await ask('is 42');
  await chats.refresh();
  engine.requests = [];
  await chats.refresh();
  assert.deepEqual(engine.requests, ['GET /api/chats'], 'nothing is opened again without a reason');
  await api.changeChat(id, { messages: [{ role: 'user', content: 'from the other window' }], title: 'Other' });
  await chats.refresh();
  assert.equal(conversation(id).messages[0].content, 'from the other window');
  assert.equal(chats.read().list[0].title, 'Other');
});

test('an old list does not hide a chat that was made in the meantime', async () => {
  const list = api.chats;
  api.chats = async () => {
    const old = await list();
    api.chats = list;
    await chats.ask(null, 'made in the meantime');
    return old;
  };
  await chats.refresh();
  assert.equal(chats.read().list[0].title, 'made in the meantime');
  await isDone(chats.read().list[0].id);
});

test('reads the texts for the search only once', async () => {
  const id = await ask('is   42\nneedle');
  await chats.refresh();
  await chats.loadTexts();
  assert.ok(chats.read().texts[id].text.startsWith('is 42 needle '));
  engine.requests = [];
  await chats.loadTexts();
  assert.deepEqual(engine.requests, []);
  await ask('is 43', id);
  await chats.loadTexts();
  assert.equal(engine.requests.filter((request) => request === `GET /api/chats/${id}`).length, 1);
});

test('everything is still there after a restart', async () => {
  const id = await ask('is 42');
  const { messages } = conversation(id);
  await engine.stop();
  await assert.rejects(chats.refresh(), { code: 'unreachable' });
  await engine.start();
  chats = new Chats(api);
  await chats.refresh();
  await chats.open(id);
  assert.deepEqual(conversation(id).messages, messages);
});
