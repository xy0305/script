// ==UserScript==
// @name         黄金矿工引导线
// @namespace    gold-miner-guide
// @version      1.1
// @description  给黄金矿工(双人版)的钩子加上红色瞄准引导线
// @match        https://*.easygame.tw/*
// @match        https://cn.pigame.cc/game/gold-miner-2-player*
// @run-at       document-start
// @grant        none
// ==/UserScript==

(function () {
  'use strict';
  const W = window;
  if (W.__goldMinerGuide) return;
  W.__goldMinerGuide = '1.1';

  // ---------------------------------------------------------------------
  // 1. 让 WebGL 画布保留绘制缓冲 (Unity 默认 preserveDrawingBuffer:false,
  //    一帧合成后缓冲就被清空, 脚本读到的是全透明 => 没有引导线)
  // ---------------------------------------------------------------------
  const GL_TYPES = { webgl: 1, webgl2: 1, 'experimental-webgl': 1 };
  const glCanvases = new Set();
  function hookGetContext(proto) {
    if (!proto || !proto.getContext || proto.getContext.__gmHooked) return;
    const orig = proto.getContext;
    const hooked = function (type, attrs) {
      if (GL_TYPES[type]) {
        attrs = Object.assign({}, attrs || {}, { preserveDrawingBuffer: true });
        try { glCanvases.add(this); } catch (e) {}
      }
      return orig.call(this, type, attrs);
    };
    hooked.__gmHooked = true;
    proto.getContext = hooked;
  }
  hookGetContext(W.HTMLCanvasElement && W.HTMLCanvasElement.prototype);
  hookGetContext(W.OffscreenCanvas && W.OffscreenCanvas.prototype);

  // ---------------------------------------------------------------------
  // 2. 在每个 requestAnimationFrame 回调"之后"抓帧. 这样即使脚本是游戏启动后
  //    才注入 (控制台粘贴, 或 preserveDrawingBuffer 没生效), 也能在游戏渲染完、
  //    浏览器清空缓冲之前读到画面.
  // ---------------------------------------------------------------------
  const rawRAF = W.requestAnimationFrame.bind(W);
  let afterFrame = function () {};
  W.requestAnimationFrame = function (cb) {
    return rawRAF(function (t) {
      try {
        return cb.apply(this, arguments);
      } finally {
        try { afterFrame(t); } catch (e) {}
      }
    });
  };

  const NORM_W = 640; // 统一缩放到固定宽度再检测, 与屏幕分辨率/DPR 无关

  let game = null;
  let overlay = null;
  let octx = null;
  const off = document.createElement('canvas');
  const ctx = off.getContext('2d', { willReadFrequently: true });
  const smooth = new Map();
  let lastDoneT = -1;
  let lastFoundAt = 0;

  function isVisibleCanvas(c) {
    if (!c || c === overlay || c === off || !c.isConnected) return false;
    const r = c.getBoundingClientRect();
    return r.width > 100 && r.height > 100 && c.width > 100 && c.height > 100;
  }
  function pickGameCanvas() {
    if (game && isVisibleCanvas(game)) {
      // 画布还在, 仍需防止出现更大的新画布
      if (!glCanvases.size || glCanvases.has(game)) return game;
    }
    let best = null, bestArea = 0;
    const consider = (c) => {
      if (!isVisibleCanvas(c)) return;
      const r = c.getBoundingClientRect();
      const a = r.width * r.height * (glCanvases.has(c) ? 4 : 1);
      if (a > bestArea) { bestArea = a; best = c; }
    };
    glCanvases.forEach(consider);
    document.querySelectorAll('canvas').forEach(consider);
    return best;
  }

  function ensureOverlay() {
    if (!overlay) {
      overlay = document.createElement('canvas');
      overlay.id = 'gold-guide-overlay';
      overlay.style.cssText =
        'position:fixed;left:0;top:0;pointer-events:none;z-index:2147483647;background:transparent;';
      octx = overlay.getContext('2d');
    }
    const host = document.fullscreenElement || document.documentElement;
    if (host && overlay.parentNode !== host) host.appendChild(overlay);
  }

  function isBlue(r, g, b) {
    return b > 110 && b > r + 35 && b > g + 15 && r < 90;
  }
  function isMetal(r, g, b) {
    const mx = Math.max(r, g, b);
    const mn = Math.min(r, g, b);
    if (mx - mn <= 32 && mx >= 22 && mx <= 170) return true;
    if (mx < 55 && mx - mn <= 30) return true;
    return false;
  }
  function isDark(r, g, b) {
    return r < 45 && g < 45 && b < 45;
  }

  // 以下阈值全部按 640 宽的归一化图像标定
  function findMiners(data, w, h) {
    const cols = [];
    const yMax = Math.min(h, Math.floor(h * 0.45));
    for (let x = 0; x < w; x++) {
      let cnt = 0, ymin = h, ymax = 0;
      for (let y = 0; y < yMax; y++) {
        const i = (y * w + x) * 4;
        if (isBlue(data[i], data[i + 1], data[i + 2])) {
          cnt++;
          if (y < ymin) ymin = y;
          if (y > ymax) ymax = y;
        }
      }
      if (cnt > 4) cols.push([x, ymin, ymax]);
    }
    const groups = [];
    let cur = [];
    let prev = null;
    for (const rec of cols) {
      if (prev === null || rec[0] <= prev + 1) cur.push(rec);
      else { groups.push(cur); cur = [rec]; }
      prev = rec[0];
    }
    if (cur.length) groups.push(cur);
    const merged = [];
    for (const g of groups) {
      if (merged.length && g[0][0] - merged[merged.length - 1][merged[merged.length - 1].length - 1][0] <= 6) {
        merged[merged.length - 1].push(...g);
      } else merged.push(g.slice());
    }
    const out = [];
    for (const g of merged) {
      const x0 = g[0][0];
      const x1 = g[g.length - 1][0];
      if (x1 - x0 < 20) continue;
      let y0 = h, y1 = 0;
      for (const r of g) {
        if (r[1] < y0) y0 = r[1];
        if (r[2] > y1) y1 = r[2];
      }
      out.push({ x0, x1, y0, y1 });
    }
    return out;
  }

  function spoolOf(data, w, h, m) {
    const bw = m.x1 - m.x0 + 1;
    const bh = m.y1 - m.y0 + 1;
    let sx = 0, sy = 0, n = 0;
    const ya = Math.max(0, Math.floor(m.y0 + bh * 0.40));
    const yb = Math.min(h - 1, Math.floor(m.y1 + 4));
    const xa = Math.max(0, Math.floor(m.x0 + bw * 0.15));
    const xb = Math.min(w - 1, Math.floor(m.x1 - bw * 0.15));
    for (let y = ya; y <= yb; y++) {
      for (let x = xa; x <= xb; x++) {
        const i = (y * w + x) * 4;
        if (isDark(data[i], data[i + 1], data[i + 2])) { sx += x; sy += y; n++; }
      }
    }
    if (!n) return { x: (m.x0 + m.x1) / 2, y: m.y1 - bh * 0.1 };
    return { x: sx / n, y: sy / n };
  }

  function clawOf(data, w, h, m, pivot) {
    const bw = m.x1 - m.x0 + 1;
    const bh = m.y1 - m.y0 + 1;
    const yA = Math.min(h - 1, Math.floor(m.y1 + bh * 0.16));
    const yB = Math.min(h - 1, Math.floor(m.y1 + bh * 0.55));
    const xA = Math.max(0, Math.floor(pivot.x - bw * 0.72));
    const xB = Math.min(w - 1, Math.floor(pivot.x + bw * 0.72));
    let sx = 0, sy = 0, n = 0;
    for (let y = yA; y <= yB; y++) {
      let row = 0;
      for (let x = xA; x <= xB; x++) {
        const i = (y * w + x) * 4;
        if (isMetal(data[i], data[i + 1], data[i + 2])) row++;
      }
      if (row > bw * 0.45) continue;
      for (let x = xA; x <= xB; x++) {
        const i = (y * w + x) * 4;
        if (isMetal(data[i], data[i + 1], data[i + 2])) { sx += x; sy += y; n++; }
      }
    }
    if (n < 3) return null;
    return { x: sx / n, y: sy / n, n };
  }

  function placeOverlay() {
    const r = game.getBoundingClientRect();
    const dpr = W.devicePixelRatio || 1;
    overlay.style.left = r.left + 'px';
    overlay.style.top = r.top + 'px';
    overlay.style.width = r.width + 'px';
    overlay.style.height = r.height + 'px';
    const pw = Math.max(1, Math.round(r.width * dpr));
    const ph = Math.max(1, Math.round(r.height * dpr));
    if (overlay.width !== pw || overlay.height !== ph) {
      overlay.width = pw;
      overlay.height = ph;
    }
  }

  function drawRay(px, py, ux, uy) {
    const w = overlay.width, h = overlay.height;
    const t = Math.max(w, h) * 2;
    octx.save();
    octx.lineCap = 'round';
    octx.strokeStyle = 'rgba(255, 40, 40, 0.95)';
    octx.lineWidth = Math.max(2, Math.round(w / 640));
    octx.setLineDash([Math.max(8, w / 90), Math.max(6, w / 120)]);
    octx.beginPath();
    octx.moveTo(px, py);
    octx.lineTo(px + ux * t, py + uy * t);
    octx.stroke();
    octx.restore();
  }

  // 返回 true 表示这一帧已成功识别 (找到了矿工)
  function process() {
    game = pickGameCanvas();
    if (!game) return false;
    ensureOverlay();
    placeOverlay();
    const offW = NORM_W;
    const offH = Math.max(1, Math.round(NORM_W * game.height / game.width));
    if (off.width !== offW || off.height !== offH) {
      off.width = offW;
      off.height = offH;
    }
    try {
      ctx.clearRect(0, 0, offW, offH);
      ctx.drawImage(game, 0, 0, offW, offH);
    } catch (e) {
      return false;
    }
    const readH = Math.min(offH, Math.floor(offH * 0.55));
    let data;
    try {
      data = ctx.getImageData(0, 0, offW, readH).data;
    } catch (e) {
      return false;
    }
    const miners = findMiners(data, offW, readH);
    if (!miners.length) return false;

    const sx = overlay.width / offW;
    const sy = overlay.height / offH;
    const rays = [];
    const seen = new Set();
    miners.forEach((m, idx) => {
      const pivot = spoolOf(data, offW, readH, m);
      const claw = clawOf(data, offW, readH, m, pivot);
      const key = idx + ':' + Math.round((m.x0 + m.x1) / 20);
      seen.add(key);
      let ang = null;
      if (claw) {
        const dx = claw.x - pivot.x;
        const dy = claw.y - pivot.y;
        if (dy > 2) ang = Math.atan2(dx, dy);
      }
      const prev = smooth.get(key);
      if (ang == null) {
        if (prev) ang = prev.ang;
        else return;
      } else if (prev) {
        ang = prev.ang * 0.35 + ang * 0.65;
      }
      smooth.set(key, { ang, pivot });
      rays.push([pivot.x * sx, pivot.y * sy, Math.sin(ang), Math.cos(ang)]);
    });
    for (const k of [...smooth.keys()]) if (!seen.has(k)) smooth.delete(k);
    if (!rays.length) return false;
    octx.clearRect(0, 0, overlay.width, overlay.height);
    rays.forEach((r) => drawRay(r[0], r[1], r[2], r[3]));
    return true;
  }

  afterFrame = function (t) {
    if (t === lastDoneT) return; // 本帧已经成功处理过
    if (process()) {
      lastDoneT = t;
      lastFoundAt = performance.now();
    } else if (overlay && octx && performance.now() - lastFoundAt > 700) {
      // 超过 0.7 秒没有识别到矿工 (菜单/过场), 清掉旧的线
      octx.clearRect(0, 0, overlay.width, overlay.height);
      smooth.clear();
    }
  };

  // 保证即使游戏自己不再请求动画帧, 也会有心跳
  (function heartbeat() {
    W.requestAnimationFrame(heartbeat);
  })();
  W.addEventListener('resize', () => { if (game && overlay) placeOverlay(); });
  document.addEventListener('fullscreenchange', () => { if (overlay) ensureOverlay(); });
})();
