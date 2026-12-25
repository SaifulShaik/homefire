import { wait } from './browser.js';

// Measures in the page. These functions run in the browser, so they can't use anything from outside.

function readTexts() {
  // A canvas turns every way of writing a color into red, green, blue and opacity.
  const canvas = Object.assign(document.createElement('canvas'), { width: 1, height: 1 }).getContext('2d', { willReadFrequently: true });
  const parse = (color) => {
    canvas.clearRect(0, 0, 1, 1);
    canvas.fillStyle = color;
    canvas.fillRect(0, 0, 1, 1);
    const [r, g, b, a] = canvas.getImageData(0, 0, 1, 1).data;
    return [r, g, b, a / 255];
  };
  const found = [], inFront = document.querySelector('dialog') ?? document.body;
  const add = (element, color, text, rects) => {
    if (!inFront.contains(element) || element.closest('[inert], .sr-only, noscript, script') || !element.checkVisibility({ visibilityProperty: true })) return;
    let opacity = 1, [left, top, right, bottom] = [0, 0, innerWidth, innerHeight];
    for (let around = element; around; around = around.parentElement) {
      const style = getComputedStyle(around), box = around.getBoundingClientRect();
      opacity *= Number(style.opacity);
      // Some lists fade out at their lower end, over this many pixels. What is in there waits to be scrolled up.
      const fade = style.maskImage === 'none' ? 0 : 32;
      if (style.overflow !== 'visible') [left, top, right, bottom] = [Math.max(left, box.left), Math.max(top, box.top), Math.min(right, box.right), Math.min(bottom, box.bottom - fade)];
    }
    const visible = [...rects].map((rect) => [Math.max(left, rect.left), Math.max(top, rect.top), Math.min(right, rect.right), Math.min(bottom, rect.bottom)]).filter(([left, top, right, bottom]) => right - left > 3 && bottom - top > 6);
    // Something may float above it, such as the button that leads to the end of a chat.
    const cover = visible[0] && document.elementFromPoint((visible[0][0] + visible[0][2]) / 2, (visible[0][1] + visible[0][3]) / 2)?.closest('button');
    if (opacity < 0.1 || visible.length === 0 || (cover && !cover.contains(element))) return;
    const { fontSize, fontWeight } = getComputedStyle(element), size = parseFloat(fontSize), [r, g, b, a] = parse(color);
    found.push({ text: text.trim().slice(0, 30), need: size >= 24 || (size >= 18.66 && Number(fontWeight) >= 700) ? 3 : 4.5, color: [r, g, b, a * opacity], rects: visible });
  };
  const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  while (walker.nextNode()) {
    const { textContent: text, parentElement: element } = walker.currentNode, range = document.createRange();
    range.selectNodeContents(walker.currentNode);
    if (text.trim()) add(element, getComputedStyle(element).color, text, range.getClientRects());
  }
  for (const field of document.querySelectorAll('input:placeholder-shown, textarea:placeholder-shown')) add(field, getComputedStyle(field, '::placeholder').color, field.placeholder, [field.getBoundingClientRect()]);
  return found;
}

async function hideTexts(isHidden) {
  const sheet = new CSSStyleSheet();
  if (isHidden) sheet.replaceSync('*, ::before, ::after, ::placeholder { color: transparent !important; caret-color: transparent !important; text-decoration-color: transparent !important; transition: none !important; }');
  document.adoptedStyleSheets = [sheet];
  await new Promise((done) => requestAnimationFrame(() => requestAnimationFrame(done)));
}

async function compareTexts(texts, picture) {
  const bitmap = await createImageBitmap(new Blob([Uint8Array.from(atob(picture), (letter) => letter.charCodeAt(0))], { type: 'image/png' }));
  const context = Object.assign(document.createElement('canvas'), { width: bitmap.width, height: bitmap.height }).getContext('2d', { willReadFrequently: true });
  context.drawImage(bitmap, 0, 0);
  const scale = bitmap.width / innerWidth;
  const linear = Array.from({ length: 256 }, (_, value) => (value / 255 <= 0.04045 ? value / 255 / 12.92 : ((value / 255 + 0.055) / 1.055) ** 2.4));
  const lightness = (r, g, b) => 0.2126 * linear[Math.round(r)] + 0.7152 * linear[Math.round(g)] + 0.0722 * linear[Math.round(b)];
  return texts.map(({ text, need, color: [r, g, b, a], rects }) => {
    const ratios = [];
    for (const [left, top, right, bottom] of rects) {
      const { data } = context.getImageData(Math.round(left * scale), Math.round(top * scale), Math.round((right - left) * scale), Math.round((bottom - top) * scale));
      for (let i = 0; i < data.length; i += 4) {
        const under = lightness(data[i], data[i + 1], data[i + 2]);
        const over = lightness(r * a + data[i] * (1 - a), g * a + data[i + 1] * (1 - a), b * a + data[i + 2] * (1 - a));
        ratios.push((Math.max(under, over) + 0.05) / (Math.min(under, over) + 0.05));
      }
    }
    ratios.sort((one, other) => one - other);
    return { text, need, contrast: ratios[Math.floor(ratios.length * 0.02)] };
  });
}

// The contrast of every visible text with what is really behind it: takes a picture without the letters, and compares.
// The sky is a picture too, so the styles alone wouldn't tell. WCAG AA asks for 4.5, and for 3 if the text is large.
// Two of a hundred points may have less, because a tiny star behind a letter doesn't make it harder to read.
export async function contrastsIn(page) {
  // A chat scrolls to its end when it opens. Letters and picture have to be from the same moment.
  let texts = await page.run(readTexts);
  for (let before = null; JSON.stringify(texts) !== JSON.stringify(before);) {
    await wait(80);
    [before, texts] = [texts, await page.run(readTexts)];
  }
  await page.run(hideTexts, true);
  const { data } = await page.call('Page.captureScreenshot', { format: 'png' });
  await page.run(hideTexts, false);
  return page.run(compareTexts, texts, data);
}

// What has the focus, and whether that can be seen.
export function describeFocus() {
  const element = document.activeElement;
  const isMarked = (element) => element && (getComputedStyle(element).outlineStyle !== 'none' && parseFloat(getComputedStyle(element).outlineWidth) >= 3 || (element.matches('label') && getComputedStyle(element).boxShadow.includes('inset')));
  return { name: element.getAttribute('aria-label') ?? element.innerText.trim().split('\n')[0], isPage: element === document.body, isVisible: isMarked(element) || isMarked(element.parentElement) };
}

export function smallTargets(least) {
  return [...document.querySelectorAll('button, a, input, textarea')].filter((element) => element.checkVisibility() && !element.closest('main p')).map((element) => {
    const { width, height } = (element.matches('input') ? element.parentElement : element).getBoundingClientRect();
    return `${element.getAttribute('aria-label') ?? element.innerText.trim()} ${Math.round(width)} × ${Math.round(height)}`;
  }).filter((text) => text.match(/(\d+) × (\d+)$/).slice(1).some((size) => size < least));
}
