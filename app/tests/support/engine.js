// Starts the real engine with a tiny model and a data folder of its own. The app reaches it through a small server
// in between, which can slow it down or let it fail at just the right moment.
import { spawn } from 'node:child_process';
import { cpSync, existsSync, mkdirSync, mkdtempSync, rmSync } from 'node:fs';
import { createServer, request } from 'node:http';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

export const project = fileURLToPath(new URL('../../../', import.meta.url));
export const homefire = join(project, 'build/homefire');
export const tinyModel = join(project, 'engine/tests/data/tiny-grouped-tied');

export async function startEngine({ model = tinyModel, mirror } = {}) {
  if (!existsSync(homefire)) throw new Error('Build the engine first: cmake -S engine -B build -G Ninja && cmake --build build');
  const home = mkdtempSync(join(tmpdir(), 'homefire-test-'));
  let program = null, port = 0;
  const engine = {
    home,
    url: '',
    delay: 0,       // milliseconds between two pieces of an answer
    refuse: null,   // a function that says which requests fail, as if the disk were full
    requests: [],   // everything the app has asked for
    asked: [],      // what it has sent to the model
    leftEarly: 0,   // how many answers it didn't want to hear to their end
    answers: new Set(),  // the ones on their way

    // Makes the engine believe that this model is on the computer. It is a copy, because it can be deleted again.
    addModel(name, folder = tinyModel) {
      const models = join(home, process.platform === 'darwin' ? 'Library/Application Support/Homefire/models' : '.local/share/homefire/models');
      mkdirSync(models, { recursive: true });
      cpSync(folder, join(models, name), { recursive: true });
      return join(models, name);
    },
    async start() {
      program = spawn(homefire, ['serve', '--port', '0', '--bits', '32', ...(model ? ['--model', model] : []), ...(mirror ? ['--mirror', mirror] : [])], { env: { HOME: home, PATH: process.env.PATH }, stdio: ['ignore', 'pipe', 'inherit'] });
      port = await new Promise((done, fail) => {
        program.stdout.on('data', (data) => { const found = String(data).match(/127\.0\.0\.1:(\d+)/); if (found) done(Number(found[1])); });
        program.once('exit', (code) => fail(new Error(`The engine ended with ${code}.`)));
      });
    },
    // Like a crash: also cuts off the answers that are on their way.
    async stop() {
      if (!program) return;
      const over = new Promise((done) => program.once('exit', done));
      program.kill('SIGKILL');
      program = null;
      for (const answer of engine.answers) answer.destroy();
      await over;
    },
    async close() {
      await engine.stop();
      between.closeAllConnections();
      between.close();
      rmSync(home, { recursive: true, force: true });
    },
  };

  const between = createServer((incoming, outgoing) => {
    engine.requests.push(`${incoming.method} ${incoming.url}`);
    if (!program) return incoming.socket.destroy();
    if (incoming.url.startsWith('/v1/chat')) {
      const body = [];
      incoming.on('data', (chunk) => body.push(chunk)).on('end', () => engine.asked.push(JSON.parse(Buffer.concat(body))));
    }
    if (engine.refuse?.(incoming)) {
      incoming.resume();
      return outgoing.writeHead(500, { 'Content-Type': 'application/json' }).end(JSON.stringify({ error: { code: 'failed', message: 'The disk is full.' } }));
    }
    const headers = { ...incoming.headers, host: `127.0.0.1:${port}` };
    if (headers.origin === engine.url) headers.origin = `http://127.0.0.1:${port}`;
    const onward = request({ port, host: '127.0.0.1', method: incoming.method, path: incoming.url, headers }, async (answer) => {
      outgoing.writeHead(answer.statusCode, answer.headers);
      if (!incoming.url.startsWith('/v1/chat')) return answer.pipe(outgoing);
      engine.answers.add(outgoing);
      let left = false;
      outgoing.once('close', () => { left = !outgoing.writableFinished; });
      const chunks = [];
      for await (const chunk of answer) chunks.push(chunk);
      for (const piece of Buffer.concat(chunks).toString().split(/(?<=\n\n)/)) {
        if (engine.delay) await new Promise((done) => setTimeout(done, engine.delay));
        if (left) break;
        outgoing.write(piece);
      }
      engine.answers.delete(outgoing);
      if (left) ++engine.leftEarly;
      else outgoing.end();
    });
    onward.on('error', () => outgoing.destroy());
    incoming.pipe(onward);
  });
  await new Promise((done) => between.listen(0, '127.0.0.1', done));
  engine.url = `http://127.0.0.1:${between.address().port}`;
  await engine.start();
  return engine;
}

export async function until(condition, what = String(condition)) {
  for (const start = performance.now(); performance.now() - start < 8000; await new Promise((done) => setTimeout(done, 5))) {
    const result = await condition();
    if (result) return result;
  }
  throw new Error(`Waited in vain for ${what}`);
}
