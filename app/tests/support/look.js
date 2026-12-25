// Measures in the page. These functions run in the browser, so they can't use anything from outside.

// The contrast of every visible text with what is behind it. WCAG AA asks for 4.5, and for 3 if the text is large.
export function measureContrast() {
  // A canvas turns every way of writing a color into red, green, blue and opacity.
  const canvas = Object.assign(document.createElement('canvas'), { width: 1, height: 1 }).getContext('2d', { willReadFrequently: true });
  const parse = (color) => {
    canvas.clearRect(0, 0, 1, 1);
    canvas.fillStyle = color;
    canvas.fillRect(0, 0, 1, 1);
    const [r, g, b, a] = canvas.getImageData(0, 0, 1, 1).data;
    return { r, g, b, a: a / 255 };
  };
  const over = (top, under) => Object.fromEntries(['r', 'g', 'b'].map((part) => [part, top[part] * top.a + under[part] * (1 - top.a)]).concat([['a', 1]]));
  const lightness = ({ r, g, b }) => [r, g, b].map((part) => (part / 255 <= 0.04045 ? part / 255 / 12.92 : ((part / 255 + 0.055) / 1.055) ** 2.4)).reduce((sum, part, i) => sum + part * [0.2126, 0.7152, 0.0722][i], 0);
  const ratio = (one, other) => {
    const [dark, light] = [lightness(one), lightness(other)].sort((a, b) => a - b);
    return (light + 0.05) / (dark + 0.05);
  };
  // Every color that can be behind an element. For a gradient or the boards of the house, that is more than one.
  const behind = (element) => {
    const layers = [];
    const finish = (base) => layers.reduceRight((under, top) => over(top, under), base);
    for (; element; element = element.parentElement) {
      const { backgroundColor, backgroundImage } = getComputedStyle(element);
      const color = parse(backgroundColor), others = element.matches('.stars') ? [] : [...backgroundImage.matchAll(/(?:rgba?|color|oklab|oklch)\([^)]+\)|#[0-9a-f]+/gi)].map(([text]) => parse(text)).filter(({ a }) => a > 0);
      if (color.a === 1) return [color, ...others.map((other) => over(other, color))].map(finish);
      if (others.length > 0) return others.map(finish);
      if (color.a > 0) layers.push(color);
    }
    return [finish({ r: 255, g: 255, b: 255, a: 1 })];
  };
  const found = [];
  const check = (element, color, text) => {
    const { fontSize, fontWeight } = getComputedStyle(element), size = parseFloat(fontSize);
    const need = size >= 24 || (size >= 18.66 && Number(fontWeight) >= 700) ? 3 : 4.5;
    found.push({ text: text.trim().slice(0, 30), need, contrast: Math.min(...behind(element).map((base) => ratio(over(parse(color), base), base))) });
  };
  const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  while (walker.nextNode()) {
    const element = walker.currentNode.parentElement;
    if (walker.currentNode.textContent.trim() && element.checkVisibility({ visibilityProperty: true }) && !element.closest('.sr-only, noscript, script')) check(element, getComputedStyle(element).color, walker.currentNode.textContent);
  }
  for (const field of document.querySelectorAll('input:placeholder-shown, textarea:placeholder-shown')) check(field, getComputedStyle(field, '::placeholder').color, field.placeholder);
  return found.sort((one, other) => one.contrast / one.need - other.contrast / other.need);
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
