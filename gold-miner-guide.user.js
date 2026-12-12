// ==UserScript==
// @name         黄金矿工引导线
// @namespace    gold-miner-guide
// @version      1.2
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
  W.__goldMinerGuide = '1.2';

  // 调试/统计 (可选): window.__goldMinerGuideStats
  const stats = { frames: 0, ms: 0, maxMs: 0, lastMs: 0, rays: [] };
  W.__goldMinerGuideStats = stats;

  // ---------------------------------------------------------------------
  // 1. 让 WebGL 画布保留绘制缓冲, 并记录"本帧游戏有没有绘制"
  // ---------------------------------------------------------------------
  const GL_TYPES = { webgl: 1, webgl2: 1, 'experimental-webgl': 1 };
  const glCanvases = new Set();
  const hookedProtos = new Set();
  let glHooked = false;   // 是否已经挂上了 draw 调用钩子
  let glDirty = false;    // 自上次处理以来, 游戏是否绘制过
  let microQueued = false;

  function hookDrawProto(gl) {
    const proto = gl && Object.getPrototypeOf(gl);
    if (!proto || hookedProtos.has(proto)) return;
    hookedProtos.add(proto);
    ['drawElements', 'drawArrays', 'drawElementsInstanced', 'drawArraysInstanced'].forEach((name) => {
      const orig = proto[name];
      if (typeof orig !== 'function') return;
      proto[name] = function () {
        glDirty = true;
        if (!microQueued) { microQueued = true; queueMicrotask(flushMicro); }
        return orig.apply(this, arguments);
      };
    });
    glHooked = true;
  }

  function hookGetContext(proto) {
    if (!proto || !proto.getContext || proto.getContext.__gmHooked) return;
    const orig = proto.getContext;
    const hooked = function (type, attrs) {
      if (GL_TYPES[type]) {
        attrs = Object.assign({}, attrs || {}, { preserveDrawingBuffer: true });
        try { glCanvases.add(this); } catch (e) {}
      }
      const c = orig.call(this, type, attrs);
      if (GL_TYPES[type] && c) { try { hookDrawProto(c); } catch (e) {} }
      return c;
    };
    hooked.__gmHooked = true;
    proto.getContext = hooked;
  }
  hookGetContext(W.HTMLCanvasElement && W.HTMLCanvasElement.prototype);
  hookGetContext(W.OffscreenCanvas && W.OffscreenCanvas.prototype);

  // 事后注入: 画布可能已经创建, 直接从现有画布拿到上下文并挂 draw 钩子
  function hookExistingCanvases() {
    if (glHooked) return;
    try {
      document.querySelectorAll('canvas').forEach((cv) => {
        if (glHooked || cv.id === 'gold-guide-overlay') return;
        let gl = null;
        try { gl = cv.getContext('webgl2') || cv.getContext('webgl'); } catch (e) {}
        if (gl) { glCanvases.add(cv); hookDrawProto(gl); }
      });
    } catch (e) {}
  }

  // ---------------------------------------------------------------------
  // 2. 包装 requestAnimationFrame: 在每个回调之后检查是否需要处理
  // ---------------------------------------------------------------------
  const rawRAF = W.requestAnimationFrame.bind(W);
  let lastGameRafAt = 0;
  W.requestAnimationFrame = function (cb) {
    return rawRAF(function (t) {
      lastGameRafAt = performance.now();
      try {
        return cb.apply(this, arguments);
      } finally {
        try { afterCallback(); } catch (e) {}
      }
    });
  };

  const NORM_W = 640; // 统一缩放到固定宽度再检测, 与屏幕分辨率/DPR 无关
  const CROP = 0.45;  // 只拷贝顶部这部分高度 (矿工和摆动的钩子都在这里)

  let game = null;
  let overlay = null;
  let octx = null;
  const off = document.createElement('canvas');
  const ctx = off.getContext('2d', { willReadFrequently: true });
  const lastAng = new Map();
  let lastFoundAt = 0;

  // 缓存的矿工位置 (关卡内不动)
  let cache = null; // { gw, gh, list: [{m, pivot, key}] }
  let sinceRefresh = 0;

  function isVisibleCanvas(c) {
    if (!c || c === overlay || c === off || !c.isConnected) return false;
    const r = c.getBoundingClientRect();
    return r.width > 100 && r.height > 100 && c.width > 100 && c.height > 100;
  }
  function pickGameCanvas() {
    if (game && isVisibleCanvas(game)) {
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
  function findMiners(data, w, h, fullH) {
    const cols = [];
    const yMax = Math.min(h, Math.floor((fullH || h) * 0.45));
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
      // 同一个矿工的蓝色背景可能被中间的绞盘/身体分成两段 (间隙可达 ~12px),
      // 而两个矿工之间的间隙更大; 合并时限制合并后的总宽度, 避免把两个矿工并成一个
      const last = merged.length ? merged[merged.length - 1] : null;
      if (last && g[0][0] - last[last.length - 1][0] <= 10 && g[g.length - 1][0] - last[0][0] <= 100) {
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

  // 缓存有效性快速检查: 矿工蓝色背景是否还在
  function minerStillThere(data, w, h, m) {
    let blue = 0, total = 0;
    const step = 2;
    for (let y = Math.max(0, m.y0); y <= Math.min(h - 1, m.y1); y += step) {
      for (let x = m.x0; x <= m.x1; x += step) {
        const i = (y * w + x) * 4;
        total++;
        if (isBlue(data[i], data[i + 1], data[i + 2])) blue++;
      }
    }
    return total > 0 && blue / total > 0.25;
  }

  // 地面分隔横条: 位于 m.y1 下方, 颜色很深, 横向贯穿
  function isDivider(r, g, b) {
    return r < 70 && g < 55 && b < 50;
  }

  function clawOf(data, w, h, m, pivot, prevPivot, nextPivot) {
    const bw = m.x1 - m.x0 + 1;
    const bh = m.y1 - m.y0 + 1;
    // 动态跳过 m.y1 下方的横条: 找到横条后一直跳到横条结束
    let yA = Math.min(h - 1, m.y1 + 1);
    const limit = Math.min(h - 1, Math.floor(m.y1 + bh * 0.30));
    const dxa = Math.max(0, m.x0), dxb = Math.min(w - 1, m.x1);
    let seenDivider = false;
    for (let y = yA; y <= limit; y++) {
      let d = 0, tot = 0;
      for (let x = dxa; x <= dxb; x++) {
        const i = (y * w + x) * 4;
        tot++;
        if (isDivider(data[i], data[i + 1], data[i + 2])) d++;
      }
      if (tot && d / tot > 0.5) { seenDivider = true; yA = y + 1; }
      else if (seenDivider) { yA = y; break; }
      else if (y - (m.y1 + 1) >= 2) { break; }
    }
    if (!seenDivider) yA = Math.min(h - 1, Math.floor(m.y1 + bh * 0.12));
    const yB = Math.min(h - 1, Math.floor(m.y1 + bh * 0.62));
    let xA = Math.max(0, Math.floor(pivot.x - bw * 0.70));
    let xB = Math.min(w - 1, Math.floor(pivot.x + bw * 0.70));
    // 不越过与相邻矿工的中点, 避免把邻居的钩子算进来
    if (prevPivot) xA = Math.max(xA, Math.floor((prevPivot.x + pivot.x) / 2) + 2);
    if (nextPivot) xB = Math.min(xB, Math.floor((pivot.x + nextPivot.x) / 2) - 2);
    let sx = 0, sy = 0, n = 0;
    for (let y = yA; y <= yB; y++) {
      let row = 0;
      for (let x = xA; x <= xB; x++) {
        const i = (y * w + x) * 4;
        if (isMetal(data[i], data[i + 1], data[i + 2])) row++;
      }
      if (row > bw * 0.45) continue; // 横向的地面边框线
      for (let x = xA; x <= xB; x++) {
        const i = (y * w + x) * 4;
        if (isMetal(data[i], data[i + 1], data[i + 2])) { sx += x; sy += y; n++; }
      }
    }
    if (n < 3) return null;
    return { x: sx / n, y: sy / n, n };
  }


  let lastRect = '';
  function placeOverlay() {
    const r = game.getBoundingClientRect();
    const dpr = W.devicePixelRatio || 1;
    const sig = r.left + ',' + r.top + ',' + r.width + ',' + r.height + ',' + dpr;
    if (sig === lastRect && overlay.isConnected) return;
    lastRect = sig;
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

  const COLOR_P1 = 'rgba(255, 45, 45, 0.95)';   // 左边矿工: 亮红
  const COLOR_P2 = 'rgba(0, 225, 255, 0.95)';   // 右边矿工: 亮青
  function drawRay(px, py, ux, uy, color) {
    const w = overlay.width, h = overlay.height;
    const t = Math.max(w, h) * 2;
    octx.save();
    octx.lineCap = 'round';
    octx.strokeStyle = color || COLOR_P1;
    octx.lineWidth = Math.max(2, Math.round(w / 640));
    octx.setLineDash([Math.max(8, w / 90), Math.max(6, w / 120)]);
    octx.beginPath();
    octx.moveTo(px, py);
    octx.lineTo(px + ux * t, py + uy * t);
    octx.stroke();
    octx.restore();
  }

  function clearLines() {
    if (overlay && octx) octx.clearRect(0, 0, overlay.width, overlay.height);
    lastAng.clear();
    cache = null;
  }

  // 返回 true 表示这一帧已成功识别 (找到了矿工)
  function process() {
    const t0 = performance.now();
    game = pickGameCanvas();
    if (!game) return false;
    ensureOverlay();
    placeOverlay();
    const offW = NORM_W;
    const offH = Math.max(1, Math.round(NORM_W * game.height / game.width));
    const cropH = Math.max(1, Math.min(offH, Math.round(offH * CROP)));
    if (off.width !== offW || off.height !== cropH) {
      off.width = offW;
      off.height = cropH;
      cache = null;
    }
    try {
      // 只拷贝顶部 CROP 部分
      ctx.drawImage(game, 0, 0, game.width, Math.round(game.height * CROP), 0, 0, offW, cropH);
    } catch (e) {
      return false;
    }
    let data;
    try {
      data = ctx.getImageData(0, 0, offW, cropH).data;
    } catch (e) {
      return false;
    }
    const readH = cropH;

    // 判断是否需要重新检测矿工
    let refresh = !cache || cache.gw !== game.width || cache.gh !== game.height || sinceRefresh >= 25;
    if (!refresh) {
      for (const e of cache.list) {
        if (!minerStillThere(data, offW, readH, e.m)) { refresh = true; break; }
      }
    }
    if (refresh) {
      sinceRefresh = 0;
      const miners = findMiners(data, offW, readH, offH);
      if (!miners.length) { cache = null; return false; }
      cache = {
        gw: game.width, gh: game.height,
        list: miners.map((m, idx) => ({
          m, pivot: spoolOf(data, offW, readH, m),
          key: idx + ':' + Math.round((m.x0 + m.x1) / 20),
        })),
      };
    } else {
      sinceRefresh++;
    }

    const sx = overlay.width / offW;
    const sy = overlay.height / offH;
    const rays = [];
    const seen = new Set();
    const L = cache.list;
    for (let ci = 0; ci < L.length; ci++) {
      const e = L[ci];
      const claw = clawOf(data, offW, readH, e.m, e.pivot, ci > 0 ? L[ci - 1].pivot : null, ci < L.length - 1 ? L[ci + 1].pivot : null);
      seen.add(e.key);
      let ang = null;
      if (claw) {
        const dx = claw.x - e.pivot.x;
        const dy = claw.y - e.pivot.y;
        if (dy > 2) ang = Math.atan2(dx, dy);
      }
      // 不做平滑: 直接用当前帧检测到的角度; 只有本帧没检测到钩子时才沿用上一帧
      if (ang == null) {
        if (lastAng.has(e.key)) ang = lastAng.get(e.key);
        else continue;
      }
      lastAng.set(e.key, ang);
      rays.push([e.pivot.x * sx, e.pivot.y * sy, Math.sin(ang), Math.cos(ang), e.m.x0, cache.list.length]);
    }
    for (const k of [...lastAng.keys()]) if (!seen.has(k)) lastAng.delete(k);
    if (!rays.length) return false;
    octx.clearRect(0, 0, overlay.width, overlay.height);
    // 按横坐标区分左右矿工: 两人时左边亮红、右边亮青; 单人亮红
    const order = rays.map((r, i) => i).sort((a, b) => rays[a][4] - rays[b][4]);
    rays.forEach((r, i) => {
      const color = r[5] > 1 && order.indexOf(i) > 0 ? COLOR_P2 : COLOR_P1;
      drawRay(r[0], r[1], r[2], r[3], color);
    });

    const dt = performance.now() - t0;
    stats.frames++; stats.ms += dt; stats.lastMs = dt; if (dt > stats.maxMs) stats.maxMs = dt;
    stats.rays = rays.map((r) => [Math.round(r[0]), Math.round(r[1]), +(Math.atan2(r[2], r[3]) * 180 / Math.PI).toFixed(2)]);
    return true;
  }

  function runProcess() {
    let ok = false;
    try { ok = process(); } catch (e) { ok = false; }
    if (ok) {
      lastFoundAt = performance.now();
    } else if (overlay && octx && performance.now() - lastFoundAt > 300) {
      // 超过 0.3 秒没有识别到矿工 (菜单/商店/过场), 清掉旧的线
      clearLines();
    }
  }

  function flushMicro() {
    microQueued = false;
    if (glDirty) {
      glDirty = false;
      runProcess();
    }
  }

  function afterCallback() {
    if (glHooked) {
      // 只有游戏在本回调里绘制过才处理 => 处理的一定是刚画好的当前帧
      if (glDirty) { glDirty = false; runProcess(); }
    } else {
      runProcess();
    }
  }

  // 心跳: 用原始 rAF, 不经过包装; 仅在游戏自己长时间没有 rAF 时兜底
  (function heartbeat() {
    rawRAF(heartbeat);
    const now = performance.now();
    if (now - lastGameRafAt > 150) {
      if (!glHooked) hookExistingCanvases();
      if (glHooked) { if (glDirty) { glDirty = false; runProcess(); } }
      else runProcess();
    } else if (!glHooked) {
      hookExistingCanvases();
    }
  })();
  W.addEventListener('resize', () => { lastRect = ''; if (game && overlay) placeOverlay(); });
  document.addEventListener('fullscreenchange', () => { lastRect = ''; if (overlay) ensureOverlay(); });
})();
