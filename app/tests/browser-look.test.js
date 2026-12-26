// Whether everybody can use it: contrast, keyboard, calm motion, narrow windows.
import assert from 'node:assert/strict';
import { mkdirSync } from 'node:fs';
import { appTest, startApp } from './support/app.js';
import { wait } from './support/browser.js';
import { contrastsIn, describeFocus, smallTargets } from './support/look.js';

const app = startApp();
const pictures = process.env.PICTURES;  // a folder, for somebody who wants to look at all of this
if (pictures) mkdirSync(pictures, { recursive: true });

// Everything that can turn up in an answer.
const everything = `# Heading\n\nSome **bold**, *italic*, ~~deleted~~ and \`code\`, with [a link](https://example.com).\n\n> A quote\n\n1. One\n   - Two\n2. Three\n\n- [x] Done\n- [ ] Open\n\n| Planet | Moons |\n|---|--:|\n| Mars | 2 |\n\n---\n\n\`\`\`python\n# A comment\ndef half(x):\n    return "text", x / 2${' + 0'.repeat(40)}\n\`\`\``;
const numbers = { model: 'tiny', finish_reason: 'stop', completion_tokens: 71, first_token_seconds: 0.36, tokens_per_second: 88.9 };
const chats = [
  { title: 'Everything', messages: [{ role: 'system', content: 'Be brief.' }, { role: 'user', content: 'Show me everything' }, { role: 'assistant', content: everything, ...numbers }] },
  { title: 'What went wrong', messages: [{ role: 'user', content: 'One' }, { role: 'assistant', content: 'Stopped here', finish_reason: 'cancelled' }, { role: 'user', content: 'Two' }, { role: 'assistant', content: 'Too long', ...numbers, finish_reason: 'length', dropped_messages: 2 }, { role: 'user', content: 'A very long word: ' + 'x'.repeat(200) }, { role: 'assistant', content: 'Broke off', finish_reason: 'failed' }] },
];
const ids = {};

const isReady = (page) => page.until(() => document.querySelector('header [role=status]')?.innerText === 'Ready');
// The pages share what they remember, so one of them may start with the choice of the one before.
async function wear(page, scheme) {
  if (await page.run(() => document.documentElement.dataset.theme) !== scheme) await page.click(`Switch to ${scheme}`);
}

appTest('chats to look at', async () => {
  for (const chat of chats) {
    const response = await fetch(`${app.engine.url}/api/chats`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(chat) });
    ids[chat.title] = (await response.json()).id;
  }
});

const pages = {
  'a new chat': async (page) => { await page.until(() => document.querySelector('h1')); },
  models: async (page) => { await page.run(() => { location.hash = '#/models'; }); await page.until(() => document.querySelectorAll('main li').length === 3); },
  settings: async (page) => { await page.run(() => { location.hash = '#/settings'; }); await page.until(() => document.querySelector('main input[type=range]')); },
  'the end of the settings': async (page) => {
    await page.click('Reset all settings');
    await page.click('Seed');
    await page.type('no number');
    await page.run(() => document.querySelector('main').scrollTo(0, 1e6));
  },
  everything: async (page) => { await page.run((id) => { location.hash = `#/chat/${id}`; }, ids.Everything); await page.until(() => document.querySelector('main table')); },
  editing: async (page) => { await page.click('Edit question'); await page.until(() => document.activeElement.matches('main textarea')); },
  problems: async (page) => { await page.run((id) => { location.hash = `#/chat/${id}`; }, ids['What went wrong']); await page.until(() => document.querySelector('main [role=alert]')); },
  'the list of chats': async (page, isNarrow) => { if (isNarrow) await page.click('Chats'); await page.click('Search chats'); await page.type('broke'); await page.until(() => document.querySelector('aside mark')); },
  'deleting': async (page) => { await page.click('Delete What went wrong'); await page.until(() => document.querySelector('dialog')); },
};
for (const scheme of ['light', 'dark']) {
  for (const width of [1280, 390]) {
    appTest(`${scheme}, ${width} px wide`, async () => {
      const page = await app.browser.open(app.engine.url, { reduce: true, width, height: width < 700 ? 844 : 800 });
      await isReady(page);
      await wear(page, scheme);
      let lowest = Infinity, texts = 0;
      for (const [name, open] of Object.entries(pages)) {
        await open(page, width < 700);
        if (pictures) await page.picture(`${pictures}/${name.replaceAll(' ', '-')}-${scheme}-${width}.png`);
        const found = await contrastsIn(page);
        assert.deepEqual(found.filter(({ contrast, need }) => contrast < need), [], name);
        texts += found.length;
        lowest = Math.min(lowest, ...found.filter(({ need }) => need === 4.5).map(({ contrast }) => contrast));
        assert.ok(await page.run(() => document.documentElement.scrollWidth <= innerWidth && document.querySelector('main').scrollWidth <= document.querySelector('main').clientWidth), `${name} is not wider than the window`);
        assert.deepEqual(await page.run(smallTargets, width < 700 ? 44 : 32), [], `${name}: everything is easy to hit`);
      }
      console.log(`${scheme}, ${width} px: ${texts} texts, lowest contrast ${lowest.toFixed(2)}`);
      assert.deepEqual(page.errors, []);
      await page.close();
    });
  }
}

appTest('the glow of the horizon leaves everything above it readable', async () => {
  const page = await app.browser.open(app.engine.url, { reduce: true, width: 1280, height: 600 });
  await isReady(page);
  app.engine.delay = 60;
  await page.type('is 42');
  await page.key('Enter');
  await page.until(() => document.querySelector('header [role=status]').innerText === 'Writing');
  for (const scheme of ['light', 'dark']) {
    await pages.everything(page);
    await wear(page, scheme);
    await page.run(() => document.querySelector('main').scrollTo(0, 1e6));
    await wait(100);
    if (pictures) await page.picture(`${pictures}/glow-${scheme}.png`);
    const found = await contrastsIn(page);
    assert.ok(await page.run(() => document.querySelector('#chats [aria-label="Saved chats"] .animate-breathe')), 'the model is still at work');
    assert.deepEqual(found.filter(({ contrast, need }) => contrast < need), [], scheme);
    console.log(`with the glow, ${scheme}: lowest contrast ${Math.min(...found.filter(({ need }) => need === 4.5).map(({ contrast }) => contrast)).toFixed(2)}`);
  }
  app.engine.delay = 0;
  await page.until(() => !document.querySelector('#chats [aria-label="Saved chats"] .animate-breathe'));
  const id = await page.run(() => [...document.querySelectorAll('#chats [aria-label="Saved chats"] a')].find(({ title }) => title === 'is 42').hash.split('/').at(-1));
  assert.ok((await fetch(`${app.engine.url}/api/chats/${id}`, { method: 'DELETE' })).ok);
  await page.close();
});

appTest('Tab reaches everything, and always shows where it is', async () => {
  const page = await app.browser.open(`${app.engine.url}/#/chat/${ids.Everything}`);
  await page.until(() => document.querySelector('main table') && document.activeElement.matches('textarea'));
  await page.key('Tab');
  const stops = [];
  for (let i = 0; i < 40; ++i) {
    await page.key('Tab');
    const stop = await page.run(describeFocus);
    if (stop.isPage) continue;
    if (stop.name === stops[0]?.name) break;
    stops.push(stop);
  }
  assert.deepEqual(stops.filter(({ isVisible }) => !isVisible), []);
  // This one is only there while the end of the chat is out of sight.
  const names = stops.map(({ name }) => name).filter((name) => name !== 'Jump to latest');
  assert.deepEqual(names, ['New chat', 'Search chats', 'What went wrong', 'Everything', 'Rename Everything', 'Delete Everything', 'Models', 'Dashboard', 'Settings', 'Chats', 'tiny grouped tied', 'Switch to light',
    'Conversation', 'a link', 'Table', 'Copy code', 'Code', 'Copy answer', 'Try again', 'Edit question', 'Your message']);
  await page.run(() => document.querySelector('main').scrollTo(0, 0));
  await page.until(() => [...document.querySelectorAll('button')].find((button) => button.innerText.trim() === 'Jump to latest')?.focus() === undefined && document.activeElement.innerText.trim() === 'Jump to latest');
  assert.equal((await page.run(describeFocus)).isVisible, true);
  await page.close();
});

appTest('the list of chats covers a narrow window, and can be left with Escape', async () => {
  const page = await app.browser.open(app.engine.url, { width: 390, height: 844 });
  await page.until(() => document.querySelector('header [role=status]')?.innerText === 'Ready');
  const isShown = () => page.run(() => document.querySelector('aside').checkVisibility());
  assert.equal(await isShown(), false);
  await page.click('Chats');
  assert.equal(await isShown(), true);
  assert.equal(await page.run(() => document.querySelector('header').closest('[inert]') !== null), true, 'nothing behind it can be reached');
  await page.key('Escape');
  assert.equal(await isShown(), false);
  assert.equal(await page.run(() => document.activeElement.getAttribute('aria-label')), 'Chats');
  await page.click('Chats');
  await page.click('Everything');
  await page.until(() => document.querySelector('main table') && !document.querySelector('aside').checkVisibility());
  await page.close();
});

appTest('copies code and answers as they were written', async () => {
  const page = await app.browser.open(`${app.engine.url}/#/chat/${ids.Everything}`);
  await page.until(() => document.querySelector('main table'));
  // Stands in for the clipboard, because the real one belongs to whoever runs the tests.
  await page.run(() => { navigator.clipboard.writeText = async (text) => { window.copied = text; }; });
  await page.click('Copy code');
  assert.match(await page.until(() => window.copied), /^# A comment\ndef half\(x\):\n    return "text"/);
  await page.until(() => [...document.querySelectorAll('figure button')].some((button) => button.innerText.trim() === 'Copied'));
  await page.click('Copy answer');
  assert.equal(await page.until((everything) => window.copied === everything && window.copied, everything), everything);
  await page.close();
});

appTest('nothing moves for somebody who does not want that', async () => {
  const page = await app.browser.open(app.engine.url, { reduce: true });
  await page.until(() => document.querySelector('header [role=status]')?.innerText === 'Ready' && document.activeElement.matches('textarea'));
  app.engine.delay = 10;
  await page.type('is 42');
  await page.key('Enter');
  await page.until(() => document.querySelector('header [role=status]').innerText === 'Writing');
  await wait(100);
  assert.equal(await page.run(() => document.getAnimations().length), 0);
  await page.close();
});
