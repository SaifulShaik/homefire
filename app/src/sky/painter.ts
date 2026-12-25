// Draws the sky and flies through it. This is plain canvas code and knows nothing about React.
import { colorsOfStars, type Link, type Place, type Point, randomFrom } from './world.ts';

export interface Constellation {
  id: string;
  color: number;
  place: Place;
  points: Point[];
  sizes: number[];  // of the stars, from 0 to 1
  isIdea: boolean;  // nobody has asked this yet
}

export interface Scene {
  constellations: Constellation[];
  links: Link[];
  open: string | null;   // the camera is close to this one
  near: string | null;   // the mouse is over this one
  busy: string | null;   // an answer is being written here
}

export interface Area { x: number; y: number; width: number; height: number }
interface View { x: number; y: number; zoom: number; centerX: number; centerY: number }
interface Body extends Constellation { target: Place; at: Place; side: number; size: number; sizeNow: number; middle: Point; half: Point; light: number; stars: number[] }
interface Meteor { from: Point; to: string; start: number; bend: number }

const names = ['sky-ink', 'star-0', 'star-1', 'star-2', 'star-3', 'star-4', 'link', 'ember'] as const;
type Color = (typeof names)[number];

const between = (low: number, value: number, high: number) => Math.min(high, Math.max(low, value));
const mix = (from: number, to: number, share: number) => from + (to - from) * share;
const easeOut = (time: number) => 1 - (1 - time) ** 4;

// Smooth noise: random values on a grid, and soft steps between them.
function noiseFrom(seed: string) {
  const random = randomFrom(seed), grid = Float32Array.from({ length: 4096 }, random);
  const at = (x: number, y: number) => grid[((y & 63) << 6) | (x & 63)]!;
  const soft = (t: number) => t * t * (3 - 2 * t);
  const single = (x: number, y: number) => {
    const left = Math.floor(x), top = Math.floor(y), dx = soft(x - left), dy = soft(y - top);
    return mix(mix(at(left, top), at(left + 1, top), dx), mix(at(left, top + 1), at(left + 1, top + 1), dx), dy);
  };
  return (x: number, y: number) => single(x, y) * 0.55 + single(x * 2.1, y * 2.1) * 0.28 + single(x * 4.3, y * 4.3) * 0.17;
}

export class SkyPainter {
  private readonly canvas: HTMLCanvasElement;
  private readonly context: CanvasRenderingContext2D;
  private readonly isCalm: () => boolean;  // for somebody who doesn't want motion
  private readonly labels: Map<string, HTMLElement>;  // the names, which are links in the page and not a part of the picture
  private bodies = new Map<string, Body>();
  private scene: Scene = { constellations: [], links: [], open: null, near: null, busy: null };
  private colors = {} as Record<Color, string>;
  private sprites: HTMLCanvasElement[] = [];
  private isDark = true;
  private band: HTMLCanvasElement | null = null;
  private width = 0;
  private height = 0;
  private focus: Area = { x: 0, y: 0, width: 1, height: 1 };
  private quiet: Area[] = [];
  private view: View | null = null;
  private flight: { from: View; to: View; start: number; length: number; dip: number; isLong: boolean } | null = null;
  private moved = { x: 0, y: 0, zoom: 1 };  // what somebody has dragged and zoomed
  private pointer = { x: 0, y: 0 };
  private lean = { x: 0, y: 0 };
  private meteors: Meteor[] = [];
  private pulses: { start: number }[] = [];
  private lastPulse = 0;
  private names: Area[] = [];  // where names are now
  private measured = new Map<string, { width: number; height: number }>();  // how large they are
  private frame = 0;
  private lastTime = 0;
  private lastChange = 0;  // when the mouse or something in the chats has moved
  // Far stars: where they are in a field a bit larger than the window, how much they move along, and how they look.
  private readonly far = (() => {
    const random = randomFrom('far stars');
    return Array.from({ length: 560 }, () => ({ x: random(), y: random(), depth: 0.03 + random() ** 3 * 0.5, size: 0.5 + random() ** 4 * 1.5, color: Math.floor(random() * colorsOfStars), speed: 0.4 + random() * 1.6, phase: random() * 7 }));
  })();

  // A dark spot without any edge.
  private readonly shade = (() => {
    const size = 96, spot = new ImageData(size, size);
    const fade = (at: number) => { const far = between(0, (Math.abs(at / (size / 2) - 1) - 0.3) / 0.7, 1); return 1 - far * far * (3 - 2 * far); };
    for (let y = 0, i = 3; y < size; ++y) for (let x = 0; x < size; ++x, i += 4) spot.data[i] = 255 * 0.76 * fade(x + 0.5) * fade(y + 0.5);
    const shade = Object.assign(document.createElement('canvas'), { width: size, height: size });
    shade.getContext('2d')!.putImageData(spot, 0, 0);
    return shade;
  })();

  constructor(canvas: HTMLCanvasElement, labels: Map<string, HTMLElement>, isCalm: () => boolean) {
    this.labels = labels;
    this.canvas = canvas;
    this.context = canvas.getContext('2d')!;
    this.isCalm = isCalm;
    this.recolor();
  }

  // Reads the colors from the styles again, for day or night.
  recolor() {
    const probe = document.body.appendChild(document.createElement('i'));
    for (const name of names) {
      probe.style.color = `var(--color-${name})`;
      this.colors[name] = getComputedStyle(probe).color;
    }
    probe.remove();
    this.isDark = getComputedStyle(document.documentElement).colorScheme === 'dark';
    this.sprites = Array.from({ length: colorsOfStars }, (_, i) => this.spriteOf(this.colors[`star-${i}` as Color])).concat(this.spriteOf(this.colors.ember));
    this.band = null;
    this.wake();
  }

  private withAlpha = (color: string, alpha: number) => color.replace(/^rgba?\(([^,)]+,[^,)]+,[^,)]+).*$/, `rgba($1, ${alpha})`);

  // A star with its light around it. By day it is a dot of ink with a pale ring, as in a printed atlas.
  private spriteOf(color: string) {
    const sprite = Object.assign(document.createElement('canvas'), { width: 96, height: 96 }), context = sprite.getContext('2d')!;
    const light = context.createRadialGradient(48, 48, 0, 48, 48, 48);
    const stops: [number, string][] = this.isDark
      ? [[0, '#ffffff'], [0.1, '#ffffff'], [0.17, color], [0.24, this.withAlpha(color, 0.42)], [0.5, this.withAlpha(color, 0.1)], [1, this.withAlpha(color, 0)]]
      : [[0, color], [0.17, color], [0.21, this.withAlpha(color, 0.16)], [0.5, this.withAlpha(color, 0.06)], [1, this.withAlpha(color, 0)]];
    for (const [stop, value] of stops) light.addColorStop(stop, value);
    context.fillStyle = light;
    context.fillRect(0, 0, 96, 96);
    return sprite;
  }

  // The Milky Way: thousands of faint stars along a band, with darker lanes in it. Painted once.
  private paintBand() {
    const width = Math.ceil(this.width * 1.25), height = Math.ceil(this.height * 1.25);
    const band = Object.assign(document.createElement('canvas'), { width, height }), context = band.getContext('2d')!;
    const random = randomFrom('milky way'), clouds = noiseFrom('clouds'), dust = noiseFrom('dust');
    const angle = -0.52, cos = Math.cos(angle), sin = Math.sin(angle), length = Math.hypot(width, height), breadth = Math.min(width, height) * 0.27;
    // How much light there is, from 0 to 1. `off` is the distance from the middle of the band.
    const lightAt = (x: number, y: number) => {
      const dx = x - width * 0.56, dy = y - height * 0.44, bend = (dust(x / 420, y / 420) - 0.5) * 1.1;
      const along = (dx * cos + dy * sin) / breadth, off = (dy * cos - dx * sin) / breadth + bend;
      const cloud = clouds(along * 1.5 + bend, off * 2.6 + 7), lane = between(0, (dust(along * 1.3 + 9, off * 3.4 + bend * 2) - 0.47) * 6, 1) * Math.exp(-((off * 1.9) ** 2));
      return (Math.exp(-(off ** 2) * 1.5) * 0.62 + Math.exp(-((off * 2.6) ** 2)) * 0.5) * between(0, (cloud - 0.2) * 1.8, 1) * (1 - lane * 0.88);
    };
    const strength = this.isDark ? 1 : 0.5;
    // Its glow is so faint that even steps of color would show. A little chance in every pixel hides them.
    const coarse = 3, mist = new ImageData(Math.ceil(width / coarse), Math.ceil(height / coarse));
    const tints = (['star-0', 'star-4'] as const).map((name) => this.colors[name].match(/[\d.]+/g)!.map(Number));
    for (let y = 0, i = 0; y < mist.height; ++y) {
      for (let x = 0; x < mist.width; ++x, i += 4) {
        const light = lightAt(x * coarse, y * coarse), warm = between(0, (dust(x / 150, y / 150 + 31) - 0.42) * 3, 1);
        for (let part = 0; part < 3; ++part) mist.data[i + part] = mix(tints[0]![part]!, tints[1]![part]!, warm);
        mist.data[i + 3] = light * 84 * strength + random() * 1.6;
      }
    }
    const small = Object.assign(document.createElement('canvas'), { width: mist.width, height: mist.height });
    small.getContext('2d')!.putImageData(mist, 0, 0);
    context.imageSmoothingQuality = 'high';
    context.drawImage(small, 0, 0, width, height);
    const count = Math.round((width * height) / 60);
    for (let i = 0; i < count; ++i) {
      const along = (random() - 0.5) * length, off = (random() + random() + random() - 1.5) * breadth * 1.5;
      const x = width * 0.56 + along * cos - off * sin, y = height * 0.44 + along * sin + off * cos;
      if (random() > lightAt(x, y) * 1.3) continue;
      const size = 0.5 + random() ** 6 * 1.2;
      context.fillStyle = this.withAlpha(this.colors[`star-${Math.floor(random() * colorsOfStars)}` as Color], (0.16 + random() * 0.5) * strength);
      context.fillRect(x, y, size, size);
    }
    return band;
  }

  resize(width: number, height: number) {
    if (width === this.width && height === this.height) return;
    const scale = Math.min(2, devicePixelRatio || 1);
    [this.width, this.height] = [width, height];
    Object.assign(this.canvas, { width: Math.round(width * scale), height: Math.round(height * scale) });
    this.context.setTransform(scale, 0, 0, scale, 0, 0);
    this.lastTime = 0;  // the canvas is empty now, so it can't wait
    this.band = null;
    this.measured.clear();
    this.aim(false);
  }

  // `focus` is where there is room for the constellations. `quiet` is where people read, so the sky is dark there.
  setAreas(focus: Area, quiet: Area[]) {
    const isSame = JSON.stringify([focus, quiet]) === JSON.stringify([this.focus, this.quiet]);
    if (isSame) return;
    [this.focus, this.quiet] = [focus, quiet];
    this.aim(false);
  }

  setScene(scene: Scene) {
    const isElsewhere = scene.open !== this.scene.open;
    const isGrowing = scene.constellations.length !== this.scene.constellations.length;
    this.scene = scene;
    this.lastChange = performance.now();
    this.measured.clear();
    const bodies = new Map<string, Body>();
    for (const constellation of scene.constellations) {
      const { points, place, id } = constellation;
      const xs = points.map(({ x }) => x), ys = points.map(({ y }) => y);
      const [left, right, top, bottom] = [Math.min(...xs), Math.max(...xs), Math.min(...ys), Math.max(...ys)];
      const reach = Math.max(0.5, Math.hypot(right - left, bottom - top) / 2);
      const size = (0.17 + 0.035 * Math.sqrt(points.length)) / reach;  // a long chat is larger, but not by much
      const before = this.bodies.get(id);
      bodies.set(id, {
        ...constellation, size, middle: { x: (left + right) / 2, y: (top + bottom) / 2 }, half: { x: (right - left) / 2, y: (bottom - top) / 2 },
        target: place, at: before?.at ?? { ...place }, side: before?.side ?? 0, sizeNow: before?.sizeNow ?? size, light: before?.light ?? 0,
        stars: points.map((_, i) => before?.stars[i] ?? 0),
      });
    }
    this.bodies = bodies;
    this.gather();
    if (isElsewhere) this.moved = { x: 0, y: 0, zoom: 1 };
    if (isElsewhere || isGrowing || !this.view) this.aim(isElsewhere);
    else this.aim(false);
  }

  // The chats that are linked with the open one come close to it, and the others make room.
  private gather() {
    const open = this.scene.open && this.bodies.get(this.scene.open);
    if (!open) return;
    const { x, y, z } = open.place;
    const others = [...this.bodies.values()].filter((body) => body !== open);
    const linked = others.filter(({ id }) => this.scene.links.some(({ from, to }) => (from === id && to === open.id) || (to === id && from === open.id)));
    linked.sort((a, b) => a.place.y - b.place.y);
    const isAbove = linked.length > 1 || (linked[0]?.place.y ?? 0) < y;
    const seats = linked.length === 3 ? [[0.1, -1], [-0.45, 0.95], [0.45, 1.05]] : linked.length === 2 ? [[0.16, -1], [-0.16, 1]] : [[0.2, isAbove ? -1 : 1]];
    linked.forEach((body, i) => { body.target = { x: x + seats[i]![0]!, y: y + seats[i]![1]!, z }; });
    for (const body of others) {
      if (linked.includes(body)) continue;
      const [dx, dy] = [body.place.x - x, body.place.y - y], distance = Math.hypot(dx, dy) || 1, away = Math.max(distance, 2.1) / distance;
      body.target = { x: x + dx * away, y: y + dy * away, z: body.place.z };
    }
  }

  // Where the camera should be: close to the open chat, or far enough away to see all of them.
  private goal(): View {
    const { focus, moved } = this, center = { centerX: focus.x + focus.width / 2, centerY: focus.y + focus.height / 2 };
    const open = this.scene.open && this.bodies.get(this.scene.open);
    if (open) {
      const ys = [...this.bodies.values()].filter(({ target }) => Math.hypot(target.x - open.place.x, target.y - open.place.y) < 1.5).map(({ target }) => target.y);
      return { x: open.place.x, y: (Math.min(...ys) + Math.max(...ys)) / 2 + (ys.length > 1 ? 0.12 : 0), zoom: between(150, Math.min(focus.width / 1.9, focus.height / 2.75), 330), ...center };
    }
    const places = [...this.bodies.values()].map(({ place }) => place);
    if (places.length === 0) return { x: 0, y: 0, zoom: 200, ...center };
    const xs = places.map(({ x }) => x), ys = places.map(({ y }) => y);
    const [left, right, top, bottom] = [Math.min(...xs), Math.max(...xs), Math.min(...ys), Math.max(...ys)];
    const zoom = between(46, Math.min((focus.width - Math.min(220, focus.width * 0.38)) / (right - left || 1), (focus.height - 150) / (bottom - top || 1)), 230);
    return { x: (left + right) / 2 - moved.x, y: (top + bottom) / 2 + 24 / zoom - moved.y, zoom: zoom * moved.zoom, ...center };
  }

  private aim(isFar: boolean) {
    if (this.width === 0) return;
    const to = this.goal();
    if (!this.view || this.isCalm()) {
      // The first look comes in from far away.
      this.view = this.view || this.isCalm() ? to : { ...to, zoom: to.zoom * 0.62 };
      this.flight = this.isCalm() ? null : { from: this.view, to, start: performance.now(), length: 1500, dip: 0, isLong: true };
      return this.wake();
    }
    const from = { ...this.view }, way = Math.hypot(to.x - from.x, to.y - from.y) * Math.min(to.zoom, from.zoom);
    if (way < 0.5 && Math.abs(to.zoom - from.zoom) < 0.5 && Math.hypot(to.centerX - from.centerX, to.centerY - from.centerY) < 0.5) return;
    // A long way goes over the top: back a little, across, and in again.
    this.flight = { from, to, start: performance.now(), length: isFar ? 1150 : 500, dip: isFar ? Math.min(0.42, way / 2200) : 0, isLong: isFar };
    this.wake();
  }

  drag(x: number, y: number) {
    if (!this.view) return;
    this.moved.x += x / this.view.zoom;
    this.moved.y += y / this.view.zoom;
    this.view = this.goal();
    this.flight = null;
    this.wake();
  }

  zoomBy(factor: number) {
    this.moved.zoom = between(0.5, this.moved.zoom * factor, 5);
    this.view = this.goal();
    this.flight = null;
    this.wake();
  }

  showAll() {
    this.moved = { x: 0, y: 0, zoom: 1 };
    this.aim(false);
  }

  look(x: number, y: number) {
    this.pointer = { x: x / this.width - 0.5, y: y / this.height - 0.5 };
    this.lastChange = performance.now();
  }

  // Sends a question up from the prompt box. It ends as the newest star of its chat.
  launch(from: Point, to: string) {
    if (this.isCalm()) return;
    this.meteors.push({ from, to, start: performance.now(), bend: from.x > this.width / 2 ? -1 : 1 });
    this.wake();
  }

  // A few more words of the answer have arrived.
  pulse() {
    const now = performance.now();
    if (this.isCalm() || now - this.lastPulse < 110) return;
    this.lastPulse = now;
    this.pulses.push({ start: now });
    this.wake();
  }

  wake() {
    if (!this.frame) this.frame = requestAnimationFrame(this.draw);
  }

  stop() {
    cancelAnimationFrame(this.frame);
    this.frame = 0;
  }

  private scaleAt(z: number) {
    const near = 900;
    return near / (near / this.view!.zoom + z);
  }

  private project({ x, y, z }: Place): Point & { scale: number } {
    const view = this.view!, scale = this.scaleAt(z);
    return { x: view.centerX + (x - view.x) * scale + this.lean.x * scale, y: view.centerY + (y - view.y) * scale + this.lean.y * scale, scale };
  }

  private star(sprite: number, x: number, y: number, radius: number, alpha: number) {
    const size = radius * 11;
    this.context.globalAlpha = alpha;
    this.context.drawImage(this.sprites[sprite]!, x - size / 2, y - size / 2, size, size);
  }

  private line(from: Point, to: Point, color: string, alpha: number, width: number, dash: number[] = []) {
    const { context } = this;
    context.globalAlpha = alpha;
    context.strokeStyle = color;
    context.lineWidth = width;
    context.setLineDash(dash);
    context.beginPath();
    context.moveTo(from.x, from.y);
    context.lineTo(to.x, to.y);
    context.stroke();
  }

  private draw = (now: number) => {
    this.frame = 0;
    if (!this.view) return;
    const isCalm = this.isCalm();
    // Only what flies needs every frame. Twinkling is slow, and this leaves the computer to the model.
    const isFlying = this.flight !== null || this.meteors.length > 0;
    const pause = isFlying ? 0 : now - this.lastChange < 700 ? 28 : 60;
    if (now - this.lastTime < pause) return this.wake();
    const passed = Math.min(0.1, (now - this.lastTime) / 1000 || 0), time = isCalm ? 0 : now / 1000;
    this.lastTime = now;
    const towards = (from: number, to: number, speed: number) => (isCalm ? to : to + (from - to) * Math.exp(-passed * speed));

    if (this.flight) {
      const { from, to, start, length, dip } = this.flight, share = between(0, (now - start) / length, 1), eased = easeOut(share);
      const zoom = Math.exp(mix(Math.log(from.zoom), Math.log(to.zoom), eased)) * (1 - dip * Math.sin(Math.PI * Math.sqrt(share)));
      this.view = { x: mix(from.x, to.x, eased), y: mix(from.y, to.y, eased), zoom, centerX: mix(from.centerX, to.centerX, eased), centerY: mix(from.centerY, to.centerY, eased) };
      if (share === 1) this.flight = null;
    }
    // The view leans towards the mouse a little and sways on its own, which shows how deep the sky is.
    const sway = isCalm ? 0 : 0.012;
    this.lean.x = towards(this.lean.x, isCalm ? 0 : -this.pointer.x * 0.07 + Math.sin(time * 0.21) * sway, 3);
    this.lean.y = towards(this.lean.y, isCalm ? 0 : -this.pointer.y * 0.07 + Math.cos(time * 0.17) * sway, 3);

    const { context, view, scene } = this;
    context.globalAlpha = 1;
    context.clearRect(0, 0, this.width, this.height);
    this.drawFar(time);

    const shown = new Set(scene.links.filter(({ from, to }) => from === scene.open || to === scene.open).flatMap(({ from, to }) => [from, to]));
    for (const body of this.bodies.values()) {
      const { at, target } = body;
      body.at = { x: towards(at.x, target.x, 3.5), y: towards(at.y, target.y, 3.5), z: towards(at.z, target.z, 3.5) };
      body.sizeNow = towards(body.sizeNow, body.size, 4);
      const isLit = body.id === scene.open || body.id === scene.near || body.id === scene.busy;
      body.light = towards(body.light, scene.open ? (isLit ? 1 : shown.has(body.id) ? 0.62 : 0.2) : isLit ? 1 : 0.9, 5);
      body.sizes.forEach((size, i) => { body.stars[i] = towards(body.stars[i]!, 0.35 + size * 0.65, 4); });
    }
    this.placeNames();
    // Behind a name, the sky is a little emptier.
    context.globalCompositeOperation = 'destination-out';
    context.globalAlpha = 1;
    for (const { x, y, width, height } of this.names) context.drawImage(this.shade, x - 34, y - 26, width + 68, height + 52);
    context.globalCompositeOperation = 'source-over';
    context.save();
    // A link that would run through a name has a gap there.
    context.beginPath();
    context.rect(0, 0, this.width, this.height);
    for (const { x, y, width, height } of this.names) context.roundRect(x, y, width, height, 8);
    context.clip('evenodd');
    this.drawLinks(time);
    context.restore();
    for (const body of this.bodies.values()) this.drawConstellation(body, time, now);
    this.drawMeteors(now);
    this.hush();
    context.globalAlpha = 1;
    if (!isCalm || view !== this.view) this.wake();
  };

  private drawFar(time: number) {
    const { context, width, height } = this, view = this.view!;
    this.band ??= this.paintBand();
    const nearness = between(0, Math.log(view.zoom / 60) / Math.log(5), 1);
    context.globalAlpha = 1;
    context.drawImage(this.band, -width * 0.125 - between(-1, view.x / 14, 1) * width * 0.1 + this.lean.x * 40, -height * 0.125 - between(-1, view.y / 14, 1) * height * 0.1 + this.lean.y * 40);
    for (const { x, y, depth, size, color, speed, phase } of this.far) {
      const fieldX = width * 1.3, fieldY = height * 1.3, along = 150 * depth;
      const wrap = (value: number, field: number) => (((value % field) + field) % field) - field / 2;
      const zoom = 1 + nearness * depth * 1.3;
      const atX = width / 2 + wrap(x * fieldX - (view.x - this.lean.x) * along, fieldX) * zoom, atY = height / 2 + wrap(y * fieldY - (view.y - this.lean.y) * along, fieldY) * zoom;
      if (atX < -9 || atY < -9 || atX > width + 9 || atY > height + 9) continue;
      this.star(color, atX, atY, size * (0.75 + depth), (this.isDark ? 0.62 : 0.3) * (0.72 + 0.28 * Math.sin(time * speed + phase)) * (0.5 + depth));
    }
  }

  private drawLinks(time: number) {
    const { scene } = this;
    for (const [i, { from, to }] of scene.links.entries()) {
      const one = this.bodies.get(from), other = this.bodies.get(to);
      if (!one || !other) continue;
      const a = this.project(one.at), b = this.project(other.at);
      const isLit = [scene.open, scene.near].some((id) => id === from || id === to);
      const alpha = Math.min(one.light, other.light) * (isLit ? 0.85 : 0.42);
      // The lines end a little before the stars, so that every constellation stays one figure.
      const length = Math.hypot(b.x - a.x, b.y - a.y) || 1, gap = (body: Body, scale: number) => (0.2 + 0.035 * Math.sqrt(body.points.length)) * scale + 6;
      const start = gap(one, a.scale) / length, end = 1 - gap(other, b.scale) / length;
      if (start >= end) continue;
      const at = (share: number) => ({ x: mix(a.x, b.x, share), y: mix(a.y, b.y, share) });
      this.line(at(start), at(end), this.colors.link, alpha, isLit ? 1.4 : 1, one.isIdea ? [2, 7] : []);
      if (this.isCalm()) continue;
      // Now and then a light runs along a link.
      const share = (time * (isLit ? 0.32 : 0.11) + i * 0.618) % 1.6;
      if (share < 1) {
        const { x, y } = at(mix(start, end, share));
        this.star(1, x, y, isLit ? 1.5 : 1.1, Math.sin(Math.PI * share) * Math.min(1, alpha * 1.8));
      }
    }
  }

  private pointsOf(body: Body) {
    const { x, y, scale } = this.project(body.at);
    return body.points.map((point) => ({ x: x + (point.x - body.middle.x) * body.sizeNow * scale, y: y + (point.y - body.middle.y) * body.sizeNow * scale }));
  }

  private drawConstellation(body: Body, time: number, now: number) {
    const points = this.pointsOf(body), isOpen = body.id === this.scene.open, isBusy = body.id === this.scene.busy;
    const isLit = isOpen || body.id === this.scene.near;
    const scale = Math.sqrt(this.scaleAt(body.at.z) / 150);
    const color = isLit ? this.colors.ember : this.colors['sky-ink'];
    for (let i = 1; i < points.length; ++i) {
      const isNewest = isBusy && i === points.length - 1;
      this.line(points[i - 1]!, points[i]!, color, body.light * (isLit ? 0.85 : 0.5), isLit ? 1.6 : 1.2, isNewest && body.sizes[i] === 0 ? [3, 6] : body.isIdea ? [2, 5] : []);
    }
    points.forEach(({ x, y }, i) => {
      const twinkle = 0.86 + 0.14 * Math.sin(time * 1.3 + i * 2.1 + body.color);
      const isBeingWritten = isBusy && i === points.length - 1;
      const breath = isBeingWritten && !this.isCalm() ? 1.15 + 0.3 * Math.sin(time * 6) : 1;
      this.star(isLit && i % 2 === 0 ? colorsOfStars : body.color, x, y, (body.isIdea ? 1.7 : 1.3 + body.stars[i]! * 3) * scale * breath, body.light * twinkle);
    });
    // What the model writes runs along the last line into its star.
    if (!isBusy) return;
    const [from, to] = [points.at(-2), points.at(-1)];
    this.pulses = this.pulses.filter(({ start }) => now - start < 620);
    if (from && to) for (const { start } of this.pulses) {
      const share = easeOut((now - start) / 620);
      this.star(colorsOfStars, mix(from.x, to.x, share), mix(from.y, to.y, share), 1.7, 1 - share * 0.6);
    }
  }

  private drawMeteors(now: number) {
    const length = 1050;
    this.meteors = this.meteors.filter(({ start }) => now - start < length + 260);
    for (const { from, to, start, bend } of this.meteors) {
      const body = this.bodies.get(to), end = body && this.pointsOf(body).findLast((_, i) => i % 2 === 0);
      if (!end) continue;
      const share = (now - start) / length;
      const at = (part: number) => {
        const eased = 1 - (1 - between(0, part, 1)) ** 2.6, arc = Math.sin(Math.PI * eased) * 70 * bend;
        return { x: mix(from.x, end.x, eased) + arc, y: mix(from.y, end.y, eased) };
      };
      for (let i = 90; i >= 0; --i) {
        const part = share - i * 0.0032;
        if (part < 0 || part > 1) continue;
        const { x, y } = at(part);
        this.star(colorsOfStars, x, y, 3.2 * (1 - i / 94), i === 0 ? 1 : 0.4 * (1 - i / 91) ** 1.8);
      }
      // It arrives with a flash.
      if (share > 0.9) this.star(colorsOfStars, end.x, end.y, 3 + (share - 0.9) * 26, between(0, 1.24 - share, 0.3) * 2.6);
    }
  }

  // Takes the sky away again where people read.
  private hush() {
    const { context, height } = this, soft = 150;
    context.globalCompositeOperation = 'destination-out';
    context.globalAlpha = 1;
    for (const { x, width } of this.quiet) {
      const left = x - soft, right = x + width + soft, fade = context.createLinearGradient(left, 0, right, 0), edge = soft / (right - left);
      // It begins and ends slowly, because the eye sees a line wherever an even fade suddenly starts.
      for (let step = 0; step <= 8; step++) {
        const share = step / 8, color = `rgba(0, 0, 0, ${0.94 * share * share * (3 - 2 * share)})`;
        fade.addColorStop(edge * share, color);
        fade.addColorStop(1 - edge * share, color);
      }
      context.fillStyle = fade;
      context.fillRect(left, 0, right - left, height);
    }
    context.globalCompositeOperation = 'source-over';
  }

  // Puts every name under its constellation, or on another side of it if there is something else already. A name
  // that has no room at all stays hidden until the mouse is over its constellation.
  private placeNames() {
    const { scene, focus } = this, isOver = (a: Area, b: Area, space: number) => a.x < b.x + b.width + space && b.x < a.x + a.width + space && a.y < b.y + b.height + space && b.y < a.y + a.height + space;
    // How far a constellation reaches to the side and down, with the glow of its stars.
    const spots = [...this.bodies.values()].map((body) => {
      const { x, y, scale } = this.project(body.at), size = body.sizeNow * scale;
      return { body, x, y, right: body.half.x * size + 12, down: body.half.y * size + 12 };
    });
    const figures = spots.map(({ body, x, y, right, down }) => ({ id: body.id, x: x - right, y: y - down, width: right * 2, height: down * 2 }));
    this.names = [];
    // They wait until the camera has nearly arrived, and only then look for their side.
    const isFlying = this.flight?.isLong && performance.now() - this.flight.start < this.flight.length * 0.6;
    spots.sort((a, b) => Number(b.body.id === scene.near) - Number(a.body.id === scene.near));
    for (const { body, x, y, right, down } of spots) {
      const label = this.labels.get(body.id), text = label?.lastElementChild as HTMLElement | undefined;
      if (!label || !text) continue;
      const { width, height } = this.measured.get(body.id) ?? { width: text.offsetWidth, height: text.offsetHeight };
      this.measured.set(body.id, { width, height });
      const reach = Math.max(22, right, down);
      const sides = [[-width / 2, down], [-width / 2, -down - height], [right, -height / 2], [-right - width, -height / 2]] as const;
      const boxAt = (side: number) => ({ x: x + sides[side]![0], y: y + sides[side]![1], width, height });
      const isFree = (side: number) => {
        // The sky sways all the time. A name only leaves its side when it really has to.
        const box = boxAt(side), space = side === body.side ? 0 : 8;
        return box.x > focus.x - 4 && box.x + width < focus.x + focus.width + 4 && box.y > focus.y - 4 && box.y + height < focus.y + focus.height + 4
          && this.names.every((other) => !isOver(box, other, space)) && figures.every((figure) => figure.id === body.id || !isOver(box, figure, space - 2));
      };
      if (isFlying) body.side = 0;
      const side = [body.side, 0, 1, 2, 3].find(isFree);
      const isInside = x > focus.x - 4 && x < focus.x + focus.width + 4 && y > focus.y - 4 && y < focus.y + focus.height + 4 && !this.quiet.some((area) => x + reach > area.x && x - reach < area.x + area.width);
      const isShown = isInside && !isFlying && (side !== undefined || body.id === scene.near);
      if (side !== undefined) body.side = side;
      const box = boxAt(body.side);
      if (isShown) this.names.push(box);
      label.style.transform = `translate(${x - reach}px, ${y - reach}px)`;
      label.style.setProperty('--reach', `${reach}px`);
      label.style.visibility = isInside ? 'visible' : 'hidden';
      text.style.transform = `translate(${box.x - x + reach}px, ${box.y - y + reach}px)`;
      text.style.opacity = isShown ? '1' : '0';
    }
  }
}
