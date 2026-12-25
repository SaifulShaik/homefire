// The way from no model at all to an answer, and changing between models.
import assert from 'node:assert/strict';
import { existsSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { after } from 'node:test';
import { appTest, startApp } from './support/app.js';
import { wait } from './support/browser.js';
import { until } from './support/engine.js';
import { hasRealModel, startHub } from './support/hub.js';
import { contrastsIn, smallTargets } from './support/look.js';

const hub = await startHub();
after(() => hub.close());
const app = startApp({ model: null, mirror: hub.url });

const small = 'SmolLM2 135M', medium = 'SmolLM2 360M';
const cardOf = (name, page = app.page) => page.run((name) => document.querySelector(`main li[aria-label="${name}"]`)?.innerText ?? '', name);
const says = (name, text) => until(async () => (await cardOf(name)).includes(text), `${name} to say "${text}"`);
const percent = () => app.page.run(() => Number(document.querySelector('[role=progressbar]')?.getAttribute('aria-valuenow') ?? -1));
const heading = () => app.page.run(() => document.querySelector('h1').innerText);

appTest('the first start explains what is missing, and suggests a model', async () => {
  await app.page.until(() => document.querySelectorAll('main li').length === 3);
  assert.equal(await heading(), 'First, Homefire needs a model');
  assert.equal(await app.status(), 'No model yet');
  assert.doesNotMatch(await app.page.run(() => document.querySelector('#chats').innerText), /ideas/, 'they only come with a model');
  const { models, computer_memory_bytes: memory } = await (await fetch(`${app.engine.url}/api/models`)).json();
  for (const { name, fits } of models) {
    const text = await cardOf(name.replace('-Instruct', '').replaceAll('-', ' '));
    assert.equal(text.includes('Fits this computer'), fits, name);
    assert.equal(text.includes('Too large for this computer'), !fits, name);
    assert.equal(text.includes('Download'), fits, `${name} can only be downloaded if it can be used`);
  }
  assert.ok((await app.page.run(() => document.querySelector('main').innerText)).includes(`This computer has ${Math.round(memory / 2 ** 30)} GB of memory`));
  // Somebody can write already, but nothing is sent.
  await app.page.type('What is the capital of France?');
  await app.page.key('Enter');
  assert.equal(await app.page.run(() => document.querySelector('textarea').value), 'What is the capital of France?');
  app.noErrors();
});

appTest('says why a download failed', async () => {
  hub.isGone = true;
  await app.page.click(`Download ${small}`);
  await says(small, "Can't download config.json");
  assert.ok(await app.page.run(() => document.querySelector('main li [role=alert]')));
  hub.isGone = false;
  app.noErrors();
});

appTest('shows how far a download is, pauses it, and goes on from there', async () => {
  hub.pace = 20;
  await app.page.click(`Download ${small}`);
  await until(async () => await percent() > 3, 'the first percents');
  assert.equal(await app.status(), 'Downloading a model');
  await says(small, 'per second');
  assert.match(await cardOf(small), /\d+ % of 271 MB\n\d+ MB per second\nabout \d+ s left/);
  assert.equal(await app.page.run((name) => document.querySelector(`[aria-label="Download ${name}"]`)?.disabled ?? true, medium), true, 'one at a time');
  // The page can be closed in the meantime.
  await app.page.call('Page.reload');
  await until(async () => await percent() > 5, 'the download after the reload');
  await app.page.click(`Pause ${small}`);
  await says(small, 'are here');
  const kept = Number((await cardOf(small)).match(/(\d+) MB of 271 MB are here/)[1]);
  assert.ok(kept > 10);
  await wait(500);
  assert.equal(Number((await cardOf(small)).match(/(\d+) MB of/)[1]), kept, 'it really has stopped');
  assert.equal(await app.page.run(() => document.activeElement.getAttribute('aria-label')), `Continue ${small}`, 'the keyboard is still there');
  await app.page.key('Enter');
  await until(async () => await percent() >= Math.floor(kept / 2.72), 'the same place again');
  app.noErrors();
});

for (const [scheme, width] of [['light', 1280], ['dark', 390]]) {
  appTest(`everybody can read and use it while it downloads: ${scheme}, ${width} px`, async () => {
    hub.pace = 3;
    const page = await app.browser.open(app.engine.url, { reduce: true, width, height: 844 });
    await page.until(() => document.querySelector('[role=progressbar]'));
    if (await page.run(() => document.documentElement.dataset.theme) !== scheme) await page.click(`Switch to ${scheme}`);
    // Numbers that change all the time would never stand still.
    await page.run(() => { window.fetch = () => new Promise(() => {}); });
    await wait(300);
    assert.deepEqual((await contrastsIn(page)).filter(({ contrast, need }) => contrast < need), []);
    assert.deepEqual(await page.run(smallTargets, width < 700 ? 44 : 32), []);
    assert.ok(await page.run(() => document.documentElement.scrollWidth <= innerWidth && document.querySelector('main').scrollWidth <= document.querySelector('main').clientWidth));
    assert.equal(await page.run(() => document.getAnimations().length), 0);
    assert.deepEqual(page.errors, []);
    await page.close();
  });
}

appTest('loads the first model by itself and answers with it', async (context) => {
  hub.pace = Infinity;
  if (hasRealModel) {
    await app.isReady();
  } else {
    await app.page.click(`Pause ${small}`);
    app.engine.addModel('SmolLM2-135M-Instruct');
    await app.isReady();
  }
  assert.equal(await heading(), 'What would you like to know?');
  assert.equal(await app.page.run(() => document.querySelector('header p').innerText), small);
  if (!hasRealModel) return context.diagnostic('the answer itself needs SmolLM2-135M-Instruct in models/');
  await app.page.click('Your message');
  await app.page.type('What is the capital of France?');
  await app.page.key('Enter');
  await app.isDone(1);
  assert.match(await app.page.run(() => document.querySelector('article h2 + div').innerText), /Paris/);
  app.noErrors();
});

appTest('changes to another model', async () => {
  app.engine.addModel('SmolLM2-360M-Instruct');
  await app.page.click(small);  // its name at the top
  await says(small, 'In use');
  await app.page.click(`Use ${medium}`);
  await says(medium, 'In use');
  assert.equal((await cardOf(small)).includes('In use'), false);
  await until(async () => await app.page.run(() => document.querySelector('header p').innerText) === medium, 'the new name at the top');
  // A new engine starts without a model, and the app loads the last one again.
  await app.engine.stop();
  await app.page.until(() => document.querySelector('main [role=alert]')?.innerText.includes("The engine isn't running"));
  assert.equal(await app.page.run(() => document.querySelectorAll('main li').length), 0, 'no old numbers');
  await app.engine.start();
  await says(medium, 'In use');
  app.page.errors.length = 0;  // the browser itself reports that the engine was gone
});

appTest('says why a model could not be loaded, and where to choose another one', async () => {
  const folder = app.engine.addModel('SmolLM2-135M-Instruct');
  writeFileSync(join(folder, 'config.json'), '{"model_type": "other"}');
  await app.page.click(`Use ${small}`);
  await app.page.until(() => document.querySelector('main [role=alert]')?.innerText);
  assert.equal(await app.status(), "Couldn't be loaded");
  await app.page.click('New chat');
  await app.page.click('Choose a model');
  await app.page.click(`Use ${medium}`);
  await says(medium, 'In use');
  assert.equal(await app.page.run(() => document.querySelector('main [role=alert]')), null);
  app.noErrors();
});

appTest('deletes a model only after asking', async () => {
  const folder = app.engine.addModel('SmolLM2-360M-Instruct');
  await app.page.click(`Delete ${small}`);
  await app.page.click('Keep it');
  await wait(100);
  await says(small, 'on the disk');
  await app.page.click(`Delete ${small}`);
  await app.page.click('Delete model');
  await says(small, 'to download');
  assert.equal(await app.page.run(() => document.activeElement.getAttribute('aria-label')), small, 'the keyboard is still there');
  // Without any model, the app is back at the beginning.
  await app.page.click(`Delete ${medium}`);
  await app.page.click('Delete model');
  await says(medium, 'to download');
  assert.equal(existsSync(join(folder, 'model.safetensors')), false);
  await app.page.until(() => document.querySelector('header [role=status]').innerText === 'No model yet');
  await app.page.click('New chat');
  await app.page.until(() => document.querySelector('h1').innerText === 'First, Homefire needs a model');
  app.noErrors();
});
