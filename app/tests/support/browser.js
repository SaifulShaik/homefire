// Drives the Chrome that is installed on this computer, with an empty profile of its own. That needs no library:
// Chrome can take commands through a WebSocket (https://chromedevtools.github.io/devtools-protocol/).
import { spawn } from 'node:child_process';
import { existsSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const usualPlaces = ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/usr/bin/google-chrome', '/usr/bin/chromium', '/usr/bin/chromium-browser'];
export const chrome = process.env.CHROME ?? usualPlaces.find((path) => existsSync(path));

export const wait = (milliseconds) => new Promise((done) => setTimeout(done, milliseconds));

export async function startBrowser() {
  const profile = mkdtempSync(join(tmpdir(), 'homefire-chrome-'));
  const program = spawn(chrome, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check',
    '--disable-background-networking', '--disable-component-update', '--disable-sync', '--use-mock-keychain', '--hide-scrollbars', 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
  const address = await new Promise((done, fail) => {
    let output = '';
    program.stderr.on('data', (data) => {
      output += data;
      const found = output.match(/listening on (ws:\S+)/);
      if (found) done(found[1]);
    });
    program.on('exit', () => fail(new Error(`Chrome did not start: ${output}`)));
  });
  const socket = new WebSocket(address);
  await new Promise((done) => { socket.onopen = done; });

  const answers = new Map(), pages = new Map();
  let last = 0;
  socket.onmessage = ({ data }) => {
    const message = JSON.parse(data);
    if (!message.id) return pages.get(message.sessionId)?.hear(message);
    const { done, fail } = answers.get(message.id);
    answers.delete(message.id);
    if (message.error) fail(new Error(message.error.message));
    else done(message.result);
  };
  const call = (method, params = {}, sessionId) => new Promise((done, fail) => {
    answers.set(++last, { done, fail });
    socket.send(JSON.stringify({ id: last, method, params, sessionId }));
  });

  return {
    async open(url, options) {
      const { targetId } = await call('Target.createTarget', { url: 'about:blank' });
      const { sessionId } = await call('Target.attachToTarget', { targetId, flatten: true });
      const page = new Page((method, params) => call(method, params, sessionId), targetId);
      pages.set(sessionId, page);
      await page.start(url, options);
      return page;
    },
    async close() {
      const over = new Promise((done) => program.once('exit', done));
      call('Browser.close').catch(() => {});
      await Promise.race([over, wait(5000)]);
      program.kill();
      program.stderr.destroy();  // Chrome's helpers can live a little longer, and would keep the test waiting
      rmSync(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
    },
  };
}

// Where something is, as soon as it has stopped moving. A busy computer draws late, so one look back isn't enough.
export async function stillPlace(find) {
  for (let before = await find(), calm = 0; ;) {
    await wait(40);
    const now = await find();
    calm = Math.hypot(now.x - before.x, now.y - before.y) < 1 ? calm + 1 : 0;
    if (calm === 4) return now;
    before = now;
  }
}

class Page {
  errors = [];  // what a person would see in the browser's console

  constructor(call, target) {
    this.call = call;
    this.target = target;
  }

  hear({ method, params }) {
    if (method === 'Runtime.exceptionThrown') this.errors.push(params.exceptionDetails.exception?.description ?? params.exceptionDetails.text);
    if (method === 'Log.entryAdded' && params.entry.level !== 'verbose') this.errors.push(`${params.entry.text} ${params.entry.url ?? ''}`);
    if (method === 'Runtime.consoleAPICalled' && ['error', 'warning'].includes(params.type)) this.errors.push(params.args.map((part) => part.value ?? part.description).join(' '));
  }

  async start(url, { width = 1280, height = 800, scheme = 'light', reduce = false, scale = 1 } = {}) {
    for (const domain of ['Page', 'Runtime', 'Log', 'Network']) await this.call(`${domain}.enable`);
    await this.look({ width, height, scheme, reduce, scale });
    // Headless pages otherwise count as being in the background, where no element can show that it has the focus.
    await this.call('Emulation.setFocusEmulationEnabled', { enabled: true });
    await this.call('Page.navigate', { url });
    await this.until(() => document.readyState === 'complete');
  }

  async look({ width, height, scheme = 'light', reduce, scale = 1 }) {
    await this.call('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: scale, mobile: false });
    await this.call('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: scheme }, { name: 'prefers-reduced-motion', value: reduce ? 'reduce' : 'no-preference' }] });
  }

  // Runs a function in the page. It can't use anything from outside, except through its arguments. Elements can't
  // leave the page, so `true` stands for them.
  async run(action, ...values) {
    const { result, exceptionDetails } = await this.call('Runtime.evaluate', {
      expression: `(async () => { const result = await (${action})(${values.map((value) => JSON.stringify(value)).join(',')}); return result instanceof Node || result; })()`, awaitPromise: true, returnByValue: true, userGesture: true });
    if (exceptionDetails) throw new Error(exceptionDetails.exception?.description ?? exceptionDetails.text);
    return result.value;
  }

  // Waits until a function in the page returns something, and returns that.
  async until(condition, ...values) {
    for (const start = performance.now(); performance.now() - start < 15_000; await wait(20)) {
      const result = await this.run(condition, ...values).catch(() => null);
      if (result) return result;
    }
    const text = await this.run(() => document.body.innerText).catch(() => '(no page)');
    throw new Error(`Waited in vain for ${condition} ${JSON.stringify(values)}. The page says:\n${text}`);
  }

  async key(key, { shift = false, times = 1 } = {}) {
    const codes = { Backspace: 8, Tab: 9, Enter: 13, Escape: 27, ' ': 32, PageUp: 33, End: 35, Home: 36, ArrowUp: 38, ArrowDown: 40 };
    const base = { key, code: key === ' ' ? 'Space' : key, windowsVirtualKeyCode: codes[key] ?? 0, modifiers: shift ? 8 : 0 };
    const text = { Enter: '\r', ' ': ' ' }[key];
    for (let i = 0; i < times; ++i) {
      await this.call('Input.dispatchKeyEvent', { type: text ? 'keyDown' : 'rawKeyDown', ...base, text });
      await this.call('Input.dispatchKeyEvent', { type: 'keyUp', ...base });
    }
  }

  type = (text) => this.call('Input.insertText', { text });

  // Clicks in the middle of an element, with the real mouse. It is found by its name for screen readers or its text.
  // Things glide into their place, so this waits until the element stands still, as a person would.
  async click(name, { times = 1, inside = 'body', role = 'button, a, summary, input, textarea' } = {}) {
    const find = () => this.until((name, inside, role) => {
      const nameOf = (element) => element.getAttribute('aria-label') ?? (element.labels?.[0] ?? element).innerText.trim();
      const element = [...document.querySelectorAll(inside)].at(-1)?.querySelectorAll(role).values().filter((element) => element.checkVisibility() && nameOf(element) === name && !element.disabled).toArray().at(-1);
      if (!element) return null;
      // Only what can shift this element counts: something around it, or a column that makes room.
      const isGliding = document.getAnimations().some(({ playState, effect, transitionProperty }) => playState === 'running' && effect.getTiming().iterations !== Infinity &&
        (transitionProperty === 'width' || effect.target.contains(element)));
      if (isGliding) return null;
      element.scrollIntoView({ block: 'nearest' });
      const { left, top, width, height } = element.getBoundingClientRect();
      return { x: left + width / 2, y: top + height / 2 };
    }, name, inside, role);
    const { x, y } = await stillPlace(find);
    await this.point(x, y);
    for (let clickCount = 1; clickCount <= times; ++clickCount) {
      if (clickCount > 1) await wait(80);  // no hand is faster than that
      await this.call('Input.dispatchMouseEvent', { type: 'mousePressed', x, y, button: 'left', clickCount });
      await this.call('Input.dispatchMouseEvent', { type: 'mouseReleased', x, y, button: 'left', clickCount });
    }
  }

  point = (x, y) => this.call('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y });
  scroll = (x, y, down) => this.call('Input.dispatchMouseEvent', { type: 'mouseWheel', x, y, deltaX: 0, deltaY: down });

  async picture(path) {
    const { data } = await this.call('Page.captureScreenshot', { format: 'png' });
    writeFileSync(path, Buffer.from(data, 'base64'));
  }

  close = () => this.call('Target.closeTarget', { targetId: this.target });
}
