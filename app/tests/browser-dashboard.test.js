// The page that shows the engine at work.
import assert from 'node:assert/strict';
import { mkdirSync } from 'node:fs';
import { appTest, startApp } from './support/app.js';
import { contrastsIn, smallTargets } from './support/look.js';

const app = startApp();
const pictures = process.env.PICTURES;
if (pictures) mkdirSync(pictures, { recursive: true });
const tile = (name) => app.page.run((name) => [...document.querySelectorAll('main dt')].find((dt) => dt.innerText === name).nextSibling.innerText, name);

appTest('shows eight answers at once, with the numbers of the engine', async () => {
  await app.page.click('Dashboard');
  await app.page.until(() => document.title === 'Dashboard · Homefire' && document.querySelector('main').innerText.includes('Live from the engine'));
  const blocks = await tile('Memory blocks');
  assert.match(blocks, /^\d+$/);
  app.engine.delay = 5;  // the tiny model would be done before anybody could look
  await app.page.click('Ask eight questions');
  await app.page.until(() => document.querySelector('main').innerText.includes('answers to go'));
  await app.page.until(() => [...document.querySelectorAll('main button')].some(({ innerText }) => innerText === 'Ask eight questions'));
  await app.page.until(() => document.querySelectorAll('main figure [role=img] span').length > 20);
  assert.equal(app.engine.asked.length, 8);

  // The numbers on the page are the ones the engine gives.
  const metrics = await (await fetch(`${app.engine.url}/metrics`)).json();
  const { used, kept, total } = metrics.cache_blocks;
  await app.page.until((used, about) => [...document.querySelectorAll('main dd')].some((dd) => dd.innerText === used && dd.nextSibling.innerText === about), String(used), `of ${total}, ${kept} kept for later`);
  assert.equal(await app.page.run(() => document.querySelectorAll('main li').length), 8);
  app.noErrors();
});

appTest('shows how likely each token was', async () => {
  await app.page.run(() => document.querySelector('main li button').click());
  await app.page.until(() => document.querySelector('main').innerText.includes('Least sure of:'));
  const pieces = await app.page.run(() => [...document.querySelectorAll('main [title]')].map(({ title }) => title));
  assert.ok(pieces.length > 1);
  for (const piece of pieces) assert.match(piece, /^(\d+%|over 99%|under 1%)$/);
  app.noErrors();
});

appTest('everybody can read and use it', async () => {
  for (const scheme of ['light', 'dark']) {
    if (await app.page.run(() => document.documentElement.dataset.theme) !== scheme) await app.page.click(`Switch to ${scheme}`);
    for (const width of [1280, 390]) {
      const { page } = app;
      await page.look({ scheme, width, height: 2000, reduce: true });
      if (pictures) await page.picture(`${pictures}/dashboard-${scheme}-${width}.png`);
      assert.deepEqual((await contrastsIn(page)).filter(({ contrast, need }) => contrast < need), [], `${scheme}, ${width}`);
      assert.deepEqual(await page.run(smallTargets, width < 700 ? 44 : 32), []);
      assert.ok(await page.run(() => { const main = document.querySelector('main'); return main.scrollWidth <= main.clientWidth; }), 'it is too wide');
    }
  }
  app.noErrors();
});

appTest('never shows old numbers, and connects again by itself', async () => {
  await app.engine.stop();
  await app.page.until(() => document.querySelector('main').innerText.includes('No connection to the engine'));
  assert.equal(await app.page.run(() => document.querySelectorAll('main dl, main canvas, main figure').length), 0);
  await app.engine.start();
  await app.page.until(() => document.querySelector('main').innerText.includes('Live from the engine'));
  app.page.errors.length = 0;  // the browser itself reports that the engine was gone
});
