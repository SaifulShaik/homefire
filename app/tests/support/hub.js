// Stands in for Hugging Face, so that downloads can be tested without the internet. It has the files of the real
// models if they are in the project's folder `models`, and otherwise only sends as many bytes as they would have.
import { once } from 'node:events';
import { createReadStream, existsSync } from 'node:fs';
import { createServer } from 'node:http';
import { basename, join } from 'node:path';
import { setTimeout as sleep } from 'node:timers/promises';
import { project } from './engine.js';

export const hasRealModel = existsSync(join(project, 'models/SmolLM2-135M-Instruct/model.safetensors'));

export async function startHub() {
  const hub = {
    url: '',
    pace: Infinity,   // megabytes per second for each file
    isGone: false,    // answers that there is no such file
    close() {
      server.closeAllConnections();
      server.close();
    },
  };
  const server = createServer(async (request, response) => {
    const [, model] = request.url.match(/^\/HuggingFaceTB\/([^/]+)\/resolve\//) ?? [], file = join(project, 'models', model ?? '', basename(request.url));
    if (hub.isGone || !model) return response.writeHead(404).end();
    const start = Number(request.headers.range?.match(/bytes=(\d+)-/)?.[1] ?? 0);
    response.writeHead(start ? 206 : 200, start ? { 'Content-Range': `bytes ${start}-` } : {});
    const closed = once(response, 'close');
    const send = async (chunk) => {
      if (Number.isFinite(hub.pace)) await sleep(chunk.length / 1e6 / hub.pace * 1000);
      if (!response.write(chunk) && !response.destroyed) await Promise.race([once(response, 'drain'), closed]);
      return !response.destroyed;
    };
    if (existsSync(file)) {
      for await (const chunk of createReadStream(file, { start, highWaterMark: Number.isFinite(hub.pace) ? 1 << 18 : 1 << 20 })) if (!(await send(chunk))) return;
    } else {
      // The engine hangs up by itself once it has more than the file should have.
      while (await send(Buffer.alloc(1 << 18)));
    }
    response.end();
  });
  await new Promise((done) => server.listen(0, '127.0.0.1', done));
  hub.url = `http://127.0.0.1:${server.address().port}`;
  return hub;
}
