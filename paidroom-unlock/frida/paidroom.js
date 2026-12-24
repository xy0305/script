// PaidRoomUnlock — Frida 版（免编译）
// 用法（先由 tools/aot_offsets.py 生成 frida/offsets.js）：
//   frida -U -f com.star.live911 -l frida/offsets.js -l frida/paidroom.js --no-pause
// 或注入 FridaGadget 后：
//   frida -U -n JYZB -l frida/offsets.js -l frida/paidroom.js
'use strict';

(function () {
    var TAG = '[PaidRoomUnlock] ';
    function log(m) { console.log(TAG + m); }

    var cfg = (typeof globalThis !== 'undefined' && globalThis.OFFSETS) ? globalThis.OFFSETS : null;
    if (!cfg || !cfg.patches || !cfg.patches.length) {
        log('缺少 offsets：先运行 python3 tools/aot_offsets.py 生成 frida/offsets.js，并用 -l 一起加载');
        return;
    }

    var CODES = {
        'false': [0x00, 0x00, 0x80, 0x52, 0xC0, 0x03, 0x5F, 0xD6], // mov w0,#0 ; ret
        'true':  [0x20, 0x00, 0x80, 0x52, 0xC0, 0x03, 0x5F, 0xD6], // mov w0,#1 ; ret
        'nop':   [0xC0, 0x03, 0x5F, 0xD6, 0x1F, 0x20, 0x03, 0xD5]  // ret ; nop
    };

    function findApp() {
        var m = Process.findModuleByName('App');
        if (m) return m;
        var mods = Process.enumerateModules();
        for (var i = 0; i < mods.length; i++) {
            if (/App\.framework\/App$/.test(mods[i].path)) return mods[i];
        }
        return null;
    }

    var patched = {};
    function patchAll(mod) {
        for (var i = 0; i < cfg.patches.length; i++) {
            var p = cfg.patches[i];
            if (!p || !p.rva || patched[p.name]) continue;
            var bytes = CODES[p.kind] || CODES['false'];
            var addr = mod.base.add(p.rva);
            try {
                Memory.patchCode(addr, bytes.length, function (code) {
                    var w = new Uint8Array(code);
                    for (var j = 0; j < bytes.length; j++) w[j] = bytes[j];
                });
                patched[p.name] = true;
                log('patched ' + p.name + ' (' + p.kind + ') @ ' + addr + ' rva=' + p.rva.toString(16));
            } catch (e) {
                log('patch failed ' + p.name + ' @ ' + addr + ': ' + e);
            }
        }
    }

    var elapsed = 0;
    var timer = setInterval(function () {
        elapsed += 500;
        var mod = findApp();
        if (mod) patchAll(mod);
        if (elapsed > 30000 && Object.keys(patched).length > 0) {
            clearInterval(timer);
            log('done: ' + Object.keys(patched).length + '/' + cfg.patches.length + ' targets patched');
        }
        if (elapsed > 60000) clearInterval(timer);
    }, 500);
})();
