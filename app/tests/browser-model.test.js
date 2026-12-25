// The way from no model at all to an answer.
import assert from 'node:assert/strict';
import { existsSync, mkdirSync, symlinkSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { appTest, startApp } from './support/app.js';

const app = startApp({ model: null });
const models = fileURLToPath(new URL('../../models', import.meta.url));

appTest('says what to do without a model, and loads one as soon as it is there', async (context) => {
  await app.page.until(() => document.querySelector('[role=alert]')?.innerText.includes('There is no model on this computer yet'));
  assert.equal(await app.status(), 'No model yet');
  await app.page.type('What is the capital of France?');
  await app.page.key('Enter');
  assert.equal(await app.page.run(() => document.querySelector('textarea').value), 'What is the capital of France?', 'the question waits');

  if (!existsSync(join(models, 'SmolLM2-135M-Instruct'))) return context.skip('the rest needs SmolLM2-135M-Instruct in models/');
  const folder = process.platform === 'darwin' ? 'Library/Application Support/Homefire/models' : '.local/share/homefire/models';
  mkdirSync(join(app.engine.home, dirname(folder)), { recursive: true });
  symlinkSync(models, join(app.engine.home, folder));
  await app.isReady();
  assert.equal(await app.page.run(() => document.querySelector('header p').innerText), 'SmolLM2 135M');
  assert.equal(await app.page.run(() => document.querySelector('[role=alert]')), null);
  await app.page.key('Enter');
  await app.isDone(1);
  assert.match(await app.page.run(() => document.querySelector('article h2 + div').innerText), /[a-z]{3}/i);
  app.noErrors();
});
