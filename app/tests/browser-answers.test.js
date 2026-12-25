// Asking and answering, as a person sees it.
import assert from 'node:assert/strict';
import { appTest, startApp } from './support/app.js';
import { wait } from './support/browser.js';
import { until } from './support/engine.js';

const app = startApp();

appTest('answers a question while showing every word', async () => {
  app.engine.delay = 5;
  assert.ok(await app.hasFocus('textarea'), 'typing works right away');
  await app.page.type('is 42');
  await app.page.key('Enter', { shift: true });
  await app.page.type('or not?');
  assert.equal(await app.page.run(() => document.querySelector('textarea').value), 'is 42\nor not?');
  await app.page.key('Enter');
  await app.isWriting();
  assert.ok(await app.page.run(() => document.querySelector('#chats [aria-label="Saved chats"] li .animate-breathe') && document.querySelector('article .animate-stream')), 'the constellation in the list breathes, and the line next to the answer moves');
  const length = () => app.page.run(() => document.querySelector('article').innerText.length);
  const early = await length();
  await wait(200);
  assert.ok(await length() > early);
  app.engine.delay = 0;
  await app.isDone(1);
  assert.equal(app.engine.asked.at(-1).seed, 1, 'the same answer in every test run');
  assert.match(await app.page.run(() => document.querySelector('article footer').innerText), /\d+ tokens\s+[\d.]+ per second\s+[\d.]+ s to the first word/);
  assert.equal(await app.page.run(() => document.querySelector('article h2').innerText), 'is 42\nor not?');
  assert.equal(await app.page.run(() => document.title), 'is 42 · Homefire');
  assert.ok(await app.hasFocus('textarea'), 'the next question can be typed right away');
  app.noErrors();
});

appTest('one Enter too many does nothing, and a double-click does not stop its own question', async () => {
  app.engine.delay = 20;
  await app.startChat();
  await app.page.key('Enter');
  await app.page.type('is 43');
  const before = (await app.titles()).length;
  await app.page.click('Send', { times: 2 });
  await app.isWriting();
  await app.page.click('Your message');
  await app.page.type('too early');
  await app.page.key('Enter');
  await wait(100);
  assert.equal(await app.status(), 'Writing');
  assert.equal((await app.titles()).length, before + 1);
  await app.page.click('Stop');
  await app.isDone(1);
  assert.match(await app.page.run(() => document.querySelector('article footer').innerText), /^Stopped/);
  assert.equal(await app.page.run(() => document.querySelector('textarea').value), 'too early', 'what was typed in the meantime is still there');
  assert.ok(await app.hasFocus('textarea'));
  await app.page.key('Enter');
  await app.isDone(2);
  app.noErrors();
});

appTest('the chat is still there after a reload, and after a restart of the engine', async () => {
  const before = await app.page.run(() => document.querySelector('main').innerText);
  await app.page.call('Page.reload');
  await app.isDone(2);
  assert.equal(await app.page.run(() => document.querySelector('main').innerText), before);
  app.noErrors();

  await app.engine.stop();
  await app.page.until(() => document.querySelector('[role=alert]')?.innerText.includes("The engine isn't running"));
  await app.page.type('waiting');
  assert.equal(await app.page.run(() => [...document.querySelectorAll('button')].find((button) => button.innerText.trim() === 'Send').disabled), true);
  await app.engine.start();
  await app.isReady();
  assert.equal(await app.page.run(() => document.querySelector('[role=alert]')), null);
  await app.page.key('Enter');
  await app.isDone(3);
  app.page.errors.length = 0;  // the browser itself reports that the engine was gone
});

appTest('an answer that breaks off is saved once the engine is back, and can be tried again', async () => {
  app.engine.delay = 10;
  await app.startChat();
  await app.ask('is 44');
  await app.isWriting();
  await app.engine.stop();
  await app.page.until(() => document.body.innerText.includes('The engine stopped in the middle of the answer.') && document.body.innerText.includes('Keep it open until then'));
  app.engine.delay = 0;
  await app.engine.start();
  await app.isReady();
  await app.page.until(() => !document.body.innerText.includes('Keep it open until then'));
  await until(() => app.engine.requests.filter((request) => request.startsWith('PATCH')).length > 0);
  await app.page.call('Page.reload');
  await app.page.until(() => document.querySelector('article [role=alert]')?.innerText.includes('Something went wrong before this answer was complete.'));
  await app.page.click('Try again');
  await app.page.until(() => !document.querySelector('article [role=alert]') && document.querySelector('article footer')?.innerText.includes('per second'));

  const answer = () => app.page.run(() => document.querySelector('article h2 + div').innerText);
  const old = await answer();
  app.engine.refuse = ({ url }) => url.startsWith('/v1/chat');
  await app.page.click('Try again');
  await app.page.until(() => document.querySelector('article [role=alert]')?.innerText.includes('The disk is full.'));
  assert.equal(await answer(), old, 'the old answer is still there');
  app.page.errors.length = 0;
});

appTest('closing the page in the middle of an answer keeps what was written', async () => {
  app.engine.delay = 10;
  await app.startChat();
  await app.ask('is 45');
  await app.isWriting();
  const address = await app.page.run(() => location.href);
  await app.page.close();
  app.page = await app.browser.open(address);
  await app.isDone(1);
  assert.match(await app.page.run(() => document.querySelector('article footer').innerText), /^Stopped/);
  assert.ok(await app.page.run(() => document.querySelector('article').innerText.length > 40));
  app.noErrors();
});
