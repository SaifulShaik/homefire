// The sky behind the app: a map of all chats that can be used with the mouse.
import assert from 'node:assert/strict';
import { appTest, startApp } from './support/app.js';
import { stillPlace, wait } from './support/browser.js';
import { until } from './support/engine.js';

const app = startApp();

// The names in the sky that can be read right now, and where they are.
const namesInSky = (page = app.page) => page.run(() => [...document.querySelectorAll('canvas + div > *')].filter((name) => name.checkVisibility({ visibilityProperty: true }) && Number(getComputedStyle(name.lastElementChild).opacity) > 0.5).map((name) => {
  const { x, y, width, height } = name.lastElementChild.getBoundingClientRect(), stars = name.getBoundingClientRect();
  return { stars: { x: stars.x + stars.width / 2, y: stars.y + stars.height / 2 }, text: name.innerText.trim().replace(/\s+/g, ' '), x: x + width / 2, y: y + height / 2, left: x, right: x + width, top: y, bottom: y + height, color: getComputedStyle(name.lastElementChild).color };
}));
const inSky = (text, page) => until(async () => (await namesInSky(page)).find((name) => name.text.startsWith(text)), `${text} in the sky`);
const click = async (name) => {
  const { x, y } = await stillPlace(() => inSky(name));
  await app.page.point(x, y);
  for (const type of ['mousePressed', 'mouseReleased']) await app.page.call('Input.dispatchMouseEvent', { type, x, y, button: 'left', clickCount: 1 });
};
const pictureOfSky = (page) => page.run(() => document.querySelector('canvas').toDataURL());

appTest('without chats, the sky has ideas that fill in the question', async () => {
  await click('Why is the sky blue?');
  await app.page.until(() => document.querySelector('textarea').value === 'Why is the sky blue?' && document.activeElement.matches('textarea'));
  assert.equal(await app.page.run(() => document.querySelectorAll('article').length), 0, 'nothing is sent without asking');
  await app.page.key('Enter');
  await app.isDone(1);
  await app.startChat();
  await inSky('Why is the sky blue?');
  assert.equal((await namesInSky()).length, 1, 'the ideas are gone, and the chat is there');
  app.noErrors();
});

appTest('chats about the same thing are linked, and one leads to the other', async () => {
  for (const [title, question] of [['Fire mountains', 'How do volcanoes work?'], ['A trip to Iceland', 'Which volcano can I see in Iceland?'], ['Bread', 'How long do I knead a dough?']]) {
    await fetch(`${app.engine.url}/api/chats`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ title, messages: [{ role: 'user', content: question }, { role: 'assistant', content: 'Good question.' }] }) });
  }
  await app.page.call('Page.reload');
  await app.isReady();
  await until(async () => (await namesInSky()).length === 4, 'all four names');
  for (let look = 0; look < 5; ++look) {
    await wait(200);
    const names = await namesInSky();
    for (const [i, one] of names.entries()) for (const other of names.slice(i + 1)) assert.ok(one.right <= other.left || other.right <= one.left || one.bottom <= other.top || other.bottom <= one.top, `${one.text} and ${other.text} do not cover each other`);
  }
  await click('Fire mountains');
  await app.page.until(() => document.querySelector('article h2')?.innerText === 'How do volcanoes work?');
  await click('A trip to Iceland also about volcano');
  await app.page.until(() => document.querySelector('article h2')?.innerText === 'Which volcano can I see in Iceland?');
  await inSky('Fire mountains also about volcano');
  assert.equal((await namesInSky()).length, 1, 'only what belongs to the open chat has a name');
  app.noErrors();
});

appTest('the list and the sky show each other what is under the mouse', async () => {
  await app.startChat();
  const { color } = await inSky('Bread');
  const { x, y } = await app.page.run(() => { const { x, y, width, height } = [...document.querySelectorAll('#chats [aria-label="Saved chats"] a')].find(({ title }) => title === 'Bread').getBoundingClientRect(); return { x: x + width / 2, y: y + height / 2 }; });
  await app.page.point(x, y);
  await until(async () => (await inSky('Bread')).color !== color, 'the name to light up');
  await app.page.point(700, 20);
  await until(async () => (await inSky('Bread')).color === color, 'the name to calm down');
});

appTest('the sky can be dragged and brought closer, and comes back', async () => {
  await wait(1200);  // for the camera to arrive
  const before = await inSky('Bread'), mouse = (type, x, y) => app.page.call('Input.dispatchMouseEvent', { type, x, y, button: 'left', buttons: 1, clickCount: 1 });
  // Starts on a name, which is a link. Letting go of it must not open the chat.
  await mouse('mousePressed', before.x, before.y);
  for (let i = 1; i <= 5; ++i) await mouse('mouseMoved', before.x + i * 12, before.y + i * 6);
  await mouse('mouseReleased', before.x + 60, before.y + 30);
  const after = await inSky('Bread');
  // What is far away moves less than the mouse.
  const [right, down] = [after.stars.x - before.stars.x, after.stars.y - before.stars.y];
  assert.ok(right > 35 && right < 75 && down > 12 && down < 45, `moved by ${right}, ${down}`);
  await wait(200);
  assert.equal(await app.page.run(() => document.querySelectorAll('article').length), 0);
  await app.page.scroll(700, 300, -200);
  await app.page.click('Show the whole sky');
  await wait(700);
  const back = await inSky('Bread');
  // The sky leans towards the mouse a little, and that is somewhere else now.
  assert.ok(Math.hypot(back.stars.x - before.stars.x, back.stars.y - before.stars.y) < 16, `${back.stars.x - before.stars.x}, ${back.stars.y - before.stars.y}`);
  assert.ok(!(await app.page.run(() => document.body.innerText.includes('Show the whole sky'))));
  app.noErrors();
});

appTest('on a phone, no name lies behind a chat', async () => {
  const page = await app.browser.open(app.engine.url, { width: 390, height: 844 });
  await page.until(() => document.querySelector('header [role=status]')?.innerText === 'Ready');
  await inSky('Bread', page);
  await page.run(() => { location.hash = document.querySelector('#chats [aria-label="Saved chats"] a[title="Fire mountains"]').hash; });
  await page.until(() => document.querySelector('article'));
  await wait(1300);
  assert.deepEqual(await namesInSky(page), []);
  assert.deepEqual(page.errors, []);
  await page.close();
});

appTest('the sky moves, but holds still for somebody who does not want that', async () => {
  for (const reduce of [false, true]) {
    const page = await app.browser.open(app.engine.url, { reduce });
    await page.until(() => document.querySelector('header [role=status]')?.innerText === 'Ready');
    await inSky('Bread', page);
    await wait(300);
    const early = await pictureOfSky(page);
    assert.ok(early.length > 20000, 'something is drawn');
    await wait(400);
    assert.equal((await pictureOfSky(page)) === early, reduce);
    await page.close();
  }
});
