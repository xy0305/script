// ==UserScript==
// @name         黄金矿工引导线
// @namespace    gold-miner-guide
// @version      1.0
// @description  给黄金矿工的钩子加上瞄准引导线
// @match        https://assets.easygame.tw/site_media/games/6165/*
// @match        https://cn.pigame.cc/game/gold-miner-2-player*
// @match        https://easygame.tw/game/6165/*
// @allFrames    true
// @run-at       document-idle
// @grant        none
// ==/UserScript==

(function () {
  'use strict';
  if (window.__goldMinerGuide) return;
  window.__goldMinerGuide = true;

  function start() {
    const game = document.querySelector('canvas');
    if (!game) {
      setTimeout(start, 500);
      return;
    }
    if (document.getElementById('gold-guide-overlay')) return;

    const overlay = document.createElement('canvas');
    overlay.id = 'gold-guide-overlay';
    overlay.style.cssText = 'position:fixed;left:0;top:0;pointer-events:none;z-index:2147483647;';
    document.documentElement.appendChild(overlay);
    const octx = overlay.getContext('2d');

    const off = document.createElement('canvas');
    const ctx = off.getContext('2d', { willReadFrequently: true });

    const smooth = new Map();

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
        if (cnt > 8) cols.push([x, ymin, ymax]);
      }
      const groups = [];
      let cur = [];
      let prev = null;
      for (const rec of cols) {
        if (prev === null || rec[0] <= prev + 1) cur.push(rec);
        else {
          groups.push(cur);
          cur = [rec];
        }
        prev = rec[0];
      }
      if (cur.length) groups.push(cur);
      const merged = [];
      for (const g of groups) {
        if (merged.length && g[0][0] - merged[merged.length - 1][merged[merged.length - 1].length - 1][0] <= 12) {
          merged[merged.length - 1].push(...g);
        } else merged.push(g.slice());
      }
      const out = [];
      for (const g of merged) {
        const x0 = g[0][0];
        const x1 = g[g.length - 1][0];
        if (x1 - x0 < 40) continue;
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
      const yb = Math.min(h - 1, Math.floor(m.y1 + 8));
      const xa = Math.max(0, Math.floor(m.x0 + bw * 0.15));
      const xb = Math.min(w - 1, Math.floor(m.x1 - bw * 0.15));
      for (let y = ya; y <= yb; y++) {
        for (let x = xa; x <= xb; x++) {
          const i = (y * w + x) * 4;
          if (isDark(data[i], data[i + 1], data[i + 2])) {
            sx += x; sy += y; n++;
          }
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
          if (isMetal(data[i], data[i + 1], data[i + 2])) {
            sx += x; sy += y; n++;
          }
        }
      }
      if (n < 8) return null;
      return { x: sx / n, y: sy / n, n };
    }

    function placeOverlay() {
      const r = game.getBoundingClientRect();
      overlay.style.left = r.left + 'px';
      overlay.style.top = r.top + 'px';
      overlay.style.width = r.width + 'px';
      overlay.style.height = r.height + 'px';
      if (overlay.width !== game.width || overlay.height !== game.height) {
        overlay.width = game.width;
        overlay.height = game.height;
      }
    }

    function drawRay(px, py, ux, uy) {
      const w = overlay.width, h = overlay.height;
      let t = Math.max(w, h) * 2;
      const x2 = px + ux * t;
      const y2 = py + uy * t;
      octx.save();
      octx.lineCap = 'round';
      octx.strokeStyle = 'rgba(255, 40, 40, 0.95)';
      octx.lineWidth = Math.max(2, Math.round(w / 640));
      octx.setLineDash([Math.max(8, w / 90), Math.max(6, w / 120)]);
      octx.beginPath();
      octx.moveTo(px, py);
      octx.lineTo(x2, y2);
      octx.stroke();
      octx.restore();
    }

    function frame() {
      requestAnimationFrame(frame);
      if (!game.width || !game.height) return;
      placeOverlay();
      if (off.width !== game.width || off.height !== game.height) {
        off.width = game.width;
        off.height = game.height;
      }
      try {
        ctx.drawImage(game, 0, 0);
      } catch (e) {
        return;
      }
      const w = off.width, h = off.height;
      const readH = Math.min(h, Math.floor(h * 0.55));
      let img;
      try {
        img = ctx.getImageData(0, 0, w, readH);
      } catch (e) {
        return;
      }
      const data = img.data;
      octx.clearRect(0, 0, overlay.width, overlay.height);
      const miners = findMiners(data, w, readH);
      const seen = new Set();
      miners.forEach((m, idx) => {
        const pivot = spoolOf(data, w, readH, m);
        const claw = clawOf(data, w, readH, m, pivot);
        const key = idx + ':' + Math.round((m.x0 + m.x1) / 40);
        seen.add(key);
        let ang = null;
        if (claw) {
          const dx = claw.x - pivot.x;
          const dy = claw.y - pivot.y;
          if (dy > 4) ang = Math.atan2(dx, dy);
        }
        const prev = smooth.get(key);
        if (ang == null) {
          if (prev) ang = prev.ang;
          else return;
        } else if (prev) {
          ang = prev.ang * 0.35 + ang * 0.65;
        }
        smooth.set(key, { ang, pivot });
        const ux = Math.sin(ang);
        const uy = Math.cos(ang);
        drawRay(pivot.x, pivot.y, ux, uy);
      });
      for (const k of [...smooth.keys()]) if (!seen.has(k)) smooth.delete(k);
    }
    requestAnimationFrame(frame);
  }

  start();
})();
