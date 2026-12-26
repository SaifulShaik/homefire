// The settings page.
import assert from 'node:assert/strict';
import { appTest, startApp } from './support/app.js';
import { until } from './support/engine.js';

const app = startApp({ seed: null });
const heading = (page = app.page) => page.run(() => document.querySelector('h1').innerText);
const valueOf = (name, page = app.page) => page.run((name) => [...document.querySelectorAll('main input, main textarea')].find((field) => field.labels[0].innerText.trim() === name).value, name);
const remembered = () => app.page.run(() => JSON.parse(localStorage.getItem('settings')));

appTest('opens from the list of chats, and changes count from the next answer on', async () => {
  await app.page.click('Settings');
  await app.page.until(() => document.title === 'Settings · Homefire' && document.activeElement.matches('main'));
  await app.page.click('Instructions');
  await app.page.type('Be brief.');
  await app.page.click('Longest answer');
  await app.page.run(() => document.activeElement.select());
  await app.page.type('12');
  await app.page.click('Temperature');  // in its middle
  assert.equal(await valueOf('Temperature'), '1');
  await app.page.key('ArrowDown', { times: 2 });
  assert.equal(await valueOf('Temperature'), '0.9');
  assert.match(await app.page.run(() => document.querySelector('main').innerText), /Usually 0\.2\./);
  await app.page.click('Seed');  // without one, the tiny model ends 1 of 400 answers before the limit
  await app.page.type('1');
  await app.page.click('Back');
  await app.page.until(() => document.querySelector('h1').innerText === 'What would you like to know?' && document.activeElement.matches('textarea'));
  await app.ask('is 42');
  await app.isDone(1);
  const asked = app.engine.asked.at(-1);
  assert.deepEqual([asked.messages[0], asked.max_tokens, asked.temperature, asked.seed], [{ role: 'system', content: 'Be brief.' }, 12, 0.9, 1]);
  assert.match(await app.page.run(() => document.querySelector('article footer').innerText), /^12 tokens/);
  app.noErrors();
});

appTest('an answer that was cut off leads to the setting for that, and back', async () => {
  await app.page.click('Change that');
  await app.page.until(() => document.querySelector('h1').innerText === 'Settings');
  await app.page.click('Back');
  await app.page.until(() => document.querySelector('article'));
  assert.equal(await heading(), 'is 42', 'the same chat as before');
});

appTest('wrong numbers are explained and not used', async () => {
  await app.page.click('Settings');
  await app.page.click('Longest answer');
  await app.page.run(() => document.activeElement.select());
  for (const wrong of ['0', '99999', '1.5', 'many', '']) {
    await app.page.run(() => document.activeElement.select());
    if (wrong) await app.page.type(wrong); else await app.page.key('Backspace');
    await app.page.until(() => document.activeElement.getAttribute('aria-invalid') === 'true');
    assert.match(await app.page.run(() => document.querySelector('main').innerText), /This has to be a whole number from 1 to 8,192\. Until then, 12 counts\./);
    assert.equal((await remembered()).longest, 12);
  }
  await app.page.click('Seed');
  await until(async () => await valueOf('Longest answer') === '12', 'the last good number to come back');
  await app.page.run(() => document.activeElement.select());
  await app.page.type('77');
  assert.equal((await remembered()).seed, 77);
  await app.page.run(() => document.activeElement.select());
  await app.page.key('Backspace');
  assert.equal((await remembered()).seed, null, 'empty means a new one each time');
  app.noErrors();
});

appTest('everything is still there after a reload, and in another window', async () => {
  const before = await remembered();
  await app.page.call('Page.reload');
  await app.isReady();
  await app.page.until(() => document.querySelector('main input[type=range]'));
  assert.equal(await valueOf('Instructions'), 'Be brief.');
  assert.deepEqual(await remembered(), before);
  const other = await app.browser.open(`${app.engine.url}/#/settings`);
  await other.until(() => document.querySelector('main textarea')?.value === 'Be brief.');
  await other.click('Instructions');
  await other.type(' Be kind.');
  await until(async () => await valueOf('Instructions') === 'Be brief. Be kind.', 'the other window to agree');
  await other.close();
});

appTest('a reset can be undone', async () => {
  const before = await remembered();
  await app.page.click('Reset all settings');
  await app.page.until(() => document.querySelector('main textarea').value === '');
  assert.deepEqual(await remembered(), { instructions: '', temperature: 0.2, topP: 0.9, topK: 0, longest: 512, seed: null });
  await app.page.click('Undo');
  await app.page.until(() => document.querySelector('main textarea').value !== '');
  assert.deepEqual(await remembered(), before);
  await app.page.click('Reset all settings');
  await app.page.click('Instructions');
  await app.page.type('New');
  assert.equal(await app.page.run(() => [...document.querySelectorAll('button')].some((button) => button.innerText === 'Undo')), false, 'something new has begun');
  app.noErrors();
});

appTest('day, night, or like the computer', async () => {
  const theme = () => app.page.run(() => document.documentElement.dataset.theme);
  const choose = (name) => app.page.click(name, { role: 'label' });
  await choose('Day');
  assert.equal(await theme(), 'light');
  assert.equal(await app.page.run(() => document.querySelector('header').getBoundingClientRect().top), 0, 'only the page scrolls, never the whole app');
  await choose('Computer');
  await app.page.look({ width: 1280, height: 800, scheme: 'dark' });
  await until(async () => await theme() === 'dark', 'the night');
  await app.page.look({ width: 1280, height: 800, scheme: 'light' });
  await until(async () => await theme() === 'light', 'the day');
  await app.page.call('Page.reload');
  await app.isReady();
  assert.equal(await theme(), 'light', 'also right after opening it');
  await app.page.until(() => document.querySelector('main input[value=system]')?.checked);
  // With the keyboard, and with the button at the top.
  await app.page.click('Computer', { role: 'label' });
  await app.page.key('ArrowUp', { times: 2 });
  assert.equal(await theme(), 'dark');
  await app.page.click('Switch to light');
  assert.equal(await theme(), 'light');
  assert.equal(await app.page.run(() => document.querySelector('main input[value=light]').checked), true);
  await choose('Night');
  app.noErrors();
});
