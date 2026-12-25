// `homefire serve --open`, with a stand-in for the program that opens the browser.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { chmodSync, existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';
import { homefire, until } from './support/engine.js';

test('--open opens the app in the browser', async () => {
  const folder = mkdtempSync(join(tmpdir(), 'homefire-open-')), note = join(folder, 'opened');
  for (const name of ['open', 'xdg-open']) {
    writeFileSync(join(folder, name), `#!/bin/sh\nprintf %s "$*" > "$HOME/opened"\n`);
    chmodSync(join(folder, name), 0o755);
  }
  const program = spawn(homefire, ['serve', '--open', '--port', '0'], { env: { HOME: folder, PATH: `${folder}:/usr/bin:/bin` }, stdio: 'ignore' });
  try {
    const address = await until(() => existsSync(note) && readFileSync(note, 'utf8'), 'the browser to open');
    assert.match(address, /^http:\/\/127\.0\.0\.1:\d+\/?$/);
    const page = await fetch(address);
    assert.match(await page.text(), /<title>Homefire<\/title>/);
    assert.match(page.headers.get('content-security-policy'), /script-src 'self'/);
  } finally {
    const over = new Promise((done) => program.once('exit', done));
    program.kill();
    await over;
    rmSync(folder, { recursive: true, force: true });
  }
});
