// Everything around the answers, as a person sees it.
import assert from 'node:assert/strict';
import { existsSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { appTest, startApp } from './support/app.js';
import { wait } from './support/browser.js';
import { until } from './support/engine.js';

const app = startApp();

appTest('edits a question with the keyboard', async () => {
  await app.ask('is 45');
  await app.isDone(1);
  await app.page.click('Edit question');
  await app.page.until(() => document.activeElement.getAttribute('aria-label') === 'Edit your question');
  await app.page.type(' or 46');
  await app.page.key('Escape');
  assert.equal(await app.page.run(() => document.querySelector('article h2').innerText), 'is 45', 'Escape changes nothing');
  await app.page.until(() => document.activeElement.getAttribute('aria-label') === 'Edit question');
  await app.page.click('Edit question');
  await app.page.until(() => document.activeElement.getAttribute('aria-label') === 'Edit your question');
  await app.page.type(' or 46');
  await app.page.key('Enter');
  await app.page.until(() => document.querySelector('article h2')?.innerText === 'is 45 or 46');
  await app.isDone(1);
  await until(async () => (await app.titles())[0] === 'is 45 or 46');
  app.noErrors();
});

appTest('renames, finds and deletes chats', async () => {
  await app.page.click('Rename is 45 or 46');
  await app.page.until(() => document.activeElement.getAttribute('aria-label') === 'New name of this chat');
  await app.page.type('Numbers');  // replaces the old name, which is selected
  await app.page.key('Enter');
  await until(async () => (await app.titles())[0] === 'Numbers');
  assert.equal(await app.page.run(() => document.activeElement.getAttribute('aria-label')), 'Rename Numbers');

  await app.page.click('Search chats');
  await app.page.type('45 numb');
  await until(async () => (await app.titles()).join() === 'Numbers');
  assert.equal(await app.page.run(() => document.querySelector('aside mark').innerText), '45');
  await app.page.key('Escape');
  await app.page.until(() => !document.querySelector('aside mark'));

  const folder = join(app.engine.home, 'Library/Application Support/Homefire/chats'), linux = join(app.engine.home, '.local/share/homefire/chats');
  const files = () => readdirSync(existsSync(folder) ? folder : linux).length;
  const before = files();
  await app.page.click('Delete Numbers');
  await app.page.until(() => document.activeElement.innerText === 'Keep it');
  await app.page.key('Enter');
  assert.equal(files(), before);
  await app.page.click('Delete Numbers');
  await app.page.click('Delete chat', { inside: 'dialog' });
  await app.page.until(() => document.querySelector('h1').innerText === 'What would you like to know?' && location.hash === '#/');
  assert.ok(!(await app.titles()).includes('Numbers'));
  assert.equal(files(), before - 1);
  assert.ok(await app.hasFocus('textarea'));
  app.noErrors();
});

appTest('follows new text only for somebody who is at the end', async () => {
  await app.page.look({ width: 1280, height: 420 });
  // The tiny model says something else every time, and one answer can be too short to fill the window.
  await app.startChat();
  await app.ask('is 46');
  await app.isDone(1);
  app.engine.delay = 20;
  await app.ask('is 47');
  // A question takes the view to the end, so scrolling up only counts after that.
  await app.page.until(() => document.querySelector('header [role=status]').innerText === 'Writing');
  const place = () => app.page.run(() => { const { scrollTop, scrollHeight, clientHeight } = document.querySelector('main'); return { top: scrollTop, left: scrollHeight - clientHeight - scrollTop }; });
  await until(async () => { const { top, left } = await place(); return top > 60 && left < 2; }, 'the view to follow');
  await app.page.scroll(700, 200, -40);
  await app.page.until(() => [...document.querySelectorAll('button')].some((button) => button.innerText.trim() === 'Jump to latest'));
  const { top } = await place();
  await wait(500);
  assert.equal((await place()).top, top, 'the view stays where the reader is');
  await app.page.click('Jump to latest');
  await until(async () => (await place()).left < 2);
  await wait(300);
  assert.ok((await place()).left < 2, 'and it follows again');
  // A finger on a trackpad starts with a few pixels.
  await app.page.scroll(700, 200, -4);
  await wait(300);
  app.engine.delay = 0;
  await app.isDone(2);
  await wait(300);
  assert.ok((await place()).left > 8, 'the smallest step up is enough to stay');
  await app.page.look({ width: 1280, height: 800 });
  app.noErrors();
});

appTest('says when a long chat loses its oldest messages', async () => {
  for (let answers = 3; answers < 7 && !(await app.page.run(() => document.querySelector('main').innerText.includes('no longer sees'))); ++answers) {
    await app.page.type('is 48');
    await app.page.key('Enter');
    await app.isDone(answers);
  }
  assert.match(await app.page.run(() => document.querySelector('main').innerText), /The model no longer sees what is above this line[^]*This chat is too long for the model. It answered without the first (message|\d+ messages)\./);
  app.noErrors();
});

appTest('text from a model can not do anything', async () => {
  const attack = '<img src=x onerror="window.hacked=1"><script>window.hacked=1</script>\n\n[click](javascript:window.hacked=1) [site](https://example.com)\n\n<style>body{display:none}</style>\n\n```html\n<script>window.hacked=1</script>\n```';
  const response = await fetch(`${app.engine.url}/api/chats`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ title: attack.slice(0, 60), messages: [{ role: 'user', content: attack }, { role: 'assistant', content: attack }] }) });
  const { id } = await response.json();
  const page = await app.browser.open(`${app.engine.url}/#/chat/${id}`);
  await page.until(() => document.querySelector('main')?.innerText.includes('onerror'));
  const found = await page.run(() => ({ hacked: window.hacked, elements: document.querySelectorAll('main img, main script, main style, main iframe').length, links: [...document.querySelectorAll('main a')].map((link) => [link.href, link.target, link.rel]) }));
  assert.deepEqual(found, { elements: 0, links: [['https://example.com/', '_blank', 'noopener noreferrer']] });
  assert.deepEqual(page.errors, []);
  await page.close();
});

appTest('starts at night, and remembers whoever prefers the day', async () => {
  const background = () => app.page.run(() => getComputedStyle(document.body).backgroundImage);
  const night = await background();
  await app.page.click('Switch to light');
  const day = await background();
  assert.notEqual(night, day);
  await app.page.call('Page.reload');
  await app.isReady();
  assert.equal(await background(), day);
  await app.page.click('Switch to dark');
  assert.equal(await background(), night);
  app.noErrors();
});
