// Starts the app in a real browser, with the real engine, and knows what a person can see and do in it.
import assert from 'node:assert/strict';
import { after, afterEach, before, test } from 'node:test';
import { chrome, startBrowser } from './browser.js';
import { startEngine } from './engine.js';

export const appTest = (name, action) => test(name, { skip: !chrome && 'needs Chrome' }, action);

// The tiny model's answers are random, and about 3 of 100 end after a few words, before a test can watch them being
// written. With a seed, and with exact weights, they are the same every time.
export function startApp({ seed = 1, ...options } = {}) {
  const app = new App();
  if (!chrome) return app;
  before(async () => {
    // Each is noted as soon as it runs, so that it is closed again even if the other one doesn't start.
    await Promise.all([startEngine(options).then((engine) => { app.engine = engine; }), startBrowser().then((browser) => { app.browser = browser; })]);
    app.page = await app.browser.open(app.engine.url);
    // As if the seed had been set in another window. The app takes that over.
    if (seed !== null) await app.page.run((seed) => { localStorage.setItem('settings', JSON.stringify({ seed })); dispatchEvent(new StorageEvent('storage', { key: 'settings' })); }, seed);
    if (options.model !== null) await app.isReady();
  });
  after(() => Promise.all([app.engine?.close(), app.browser?.close()]));
  afterEach(() => Object.assign(app.engine, { delay: 0, refuse: null }));
  return app;
}

class App {
  status = () => this.page.run(() => document.querySelector('header [role=status]').innerText);
  isReady = () => this.page.until(() => document.querySelector('header [role=status]')?.innerText === 'Ready');
  isWriting = () => this.page.until(() => document.querySelector('header [role=status]').innerText === 'Writing' && document.querySelector('article:last-of-type').innerText.length > 60);
  isDone = (answers) => this.page.until((answers) => document.querySelector('header [role=status]')?.innerText === 'Ready' && document.querySelectorAll('article footer').length === answers, answers);
  hasFocus = (selector) => this.page.run((selector) => document.activeElement.matches(selector), selector);
  titles = () => this.page.run(() => [...document.querySelectorAll('#chats [aria-label="Saved chats"] a')].map((link) => link.title));

  async startChat() {
    await this.page.click('New chat');
    await this.page.until(() => document.querySelector('h1')?.innerText === 'What would you like to know?' && document.activeElement.matches('textarea'));
  }
  async ask(text) {
    await this.page.type(text);
    await this.page.key('Enter');
  }

  // Nothing may show up in the browser's console.
  noErrors() {
    assert.deepEqual(this.page.errors.splice(0), []);
  }
}
