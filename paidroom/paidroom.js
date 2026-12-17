'use strict';
// paidroom.js — Frida 版收费房绕过插件 (com.LiveAudience 1.20.0 / 284, arm64)
// 用法: frida -U -f com.LiveAudience -l paidroom.js  （越狱设备 + frida-server）
// 功能:
//  1) 改写 NSJSONSerialization 解析到的付费房 JSON: sim_chat.allowed=true,
//     coins_required/coins_spent=0, preview_time=86400, prerequisite=""
//  2) 拦截 NSURLSession completionHandler，对 /private/* 响应做同样改写并把业务码清零
//  3) 捕获 LiveRoomGuard 实例并把 tryWatching(0x150)/passwordConfirmed(0x151) 强制为 1
//  4) 捕获 BaseRoomViewModel 并把 privateType(0x81) 强制为 0 (normal)

const GUARD_CLASS = '_TtC13Live_Audience13LiveRoomGuard';
const VM_CLASS    = '_TtC13Live_Audience17BaseRoomViewModel';
const OFF_TRY_WATCHING = 0x150;
const OFF_PASSWORD_CONFIRMED = 0x151;
const OFF_PRIVATE_TYPE = 0x81;

function log() {
  const args = Array.prototype.slice.call(arguments);
  console.log('[PaidRoom] ' + args.join(' '));
}

function isPrivateUrl(u) {
  u = (u || '').toLowerCase();
  return u.indexOf('/private/') >= 0 || u.indexOf('checkprivate') >= 0 ||
    u.indexOf('getprivatelimit') >= 0 || u.indexOf('previewprivateroom') >= 0 ||
    u.indexOf('checkusermoney') >= 0 || u.indexOf('checkuserpoint') >= 0 ||
    u.indexOf('checkvideomoney') >= 0 || u.indexOf('checkvideopoint') >= 0;
}
function maybeRoomUrl(u) {
  u = (u || '').toLowerCase();
  return u.indexOf('room') >= 0 || u.indexOf('live') >= 0 || u.indexOf('charge') >= 0 ||
    u.indexOf('ticket') >= 0 || u.indexOf('stream') >= 0 || u.indexOf('enter') >= 0;
}
function looksPaidText(t) {
  return t.indexOf('sim_chat') >= 0 || t.indexOf('coins_required') >= 0 ||
    t.indexOf('preview_time') >= 0 || t.indexOf('prerequisite') >= 0 ||
    t.indexOf('"allowed"') >= 0;
}

function patchJSONValue(obj, force, state) {
  if (obj === null || typeof obj !== 'object') return obj;
  if (Array.isArray(obj)) {
    for (let i = 0; i < obj.length; i++) obj[i] = patchJSONValue(obj[i], force, state);
    return obj;
  }
  const keys = Object.keys(obj);
  const paidShape = force || ('allowed' in obj) || ('coins_required' in obj) ||
    ('coins_spent' in obj) || ('preview_time' in obj) || ('prerequisite' in obj) ||
    ('sim_chat' in obj) || ('ptid' in obj) || ('plid' in obj);
  if (paidShape) {
    if ('allowed' in obj && obj.allowed !== true) { obj.allowed = true; state.changed = true; }
    if ('coins_required' in obj) { obj.coins_required = 0; state.changed = true; }
    if ('coins_spent' in obj) { obj.coins_spent = 0; state.changed = true; }
    if ('preview_time' in obj) { obj.preview_time = 86400; state.changed = true; }
    if ('previewTime' in obj) { obj.previewTime = 86400; state.changed = true; }
    if ('prerequisite' in obj) { obj.prerequisite = ''; state.changed = true; }
    if ('fanclub_enabled' in obj) { obj.fanclub_enabled = 0; state.changed = true; }
    const numKeys = ['code', 'status', 'errno', 'error_code', 'errcode', 'ret', 'resultCode'];
    for (const k of numKeys) {
      if (k in obj && typeof obj[k] === 'number' && obj[k] !== 0) { obj[k] = 0; state.changed = true; }
    }
    const boolKeys = ['success', 'ok', 'valid', 'pass', 'is_valid', 'is_pass', 'correct', 'password_correct', 'isPasswordCorrect'];
    for (const k of boolKeys) {
      if (!(k in obj)) continue;
      if (typeof obj[k] === 'boolean' && obj[k] !== true) { obj[k] = true; state.changed = true; }
      else if (typeof obj[k] === 'string' && /^(false|fail|error)$/i.test(obj[k])) { obj[k] = 'true'; state.changed = true; }
    }
    if (force && obj.data && typeof obj.data === 'object' && !Array.isArray(obj.data)) {
      if (obj.data.allowed !== true) { obj.data.allowed = true; state.changed = true; }
    }
  }
  for (const k of keys) {
    if (k === 'data' && force) continue; // 已处理
    obj[k] = patchJSONValue(obj[k], force, state);
  }
  return obj;
}

function patchJSONText(text, force) {
  let obj;
  try { obj = JSON.parse(text); } catch (e) { return null; }
  const paid = force || looksPaidText(text);
  if (!paid) return null;
  const state = { changed: false };
  patchJSONValue(obj, paid, state);
  if (!state.changed) return null;
  return JSON.stringify(obj);
}

function patchNSDataPtr(ptr, force) {
  if (!ptr || ptr.isNull()) return null;
  let data;
  try { data = new ObjC.Object(ptr); } catch (e) { return null; }
  const len = data.length();
  if (len < 2) return null;
  const bytes = data.bytes();
  let i = 0, c = 0;
  while (i < len) {
    c = bytes.add(i).readU8();
    if (c !== 0x20 && c !== 0x09 && c !== 0x0a && c !== 0x0d) break;
    i++;
  }
  if (i >= len || (c !== 0x7b && c !== 0x5b)) return null; // not plain JSON
  let text;
  try { text = bytes.add(i).readUtf8String(len - i); } catch (e) { return null; }
  const out = patchJSONText(text, force);
  if (!out) return null;
  const NSString = ObjC.classes.NSString;
  const ns = NSString.stringWithUTF8String_(Memory.allocUtf8String(out));
  const nd = ns.dataUsingEncoding_(4); // NSUTF8StringEncoding
  log('patched JSON (' + len + ' -> ' + nd.length() + ' bytes)');
  return nd.handle;
}

// ---------- 1) +[NSJSONSerialization JSONObjectWithData:options:error:] ----------
function hookJSONSerialization() {
  try {
    const cls = ObjC.classes.NSJSONSerialization;
    if (!cls) return;
    const method = cls['+ JSONObjectWithData:options:error:'];
    if (!method) return;
    const origPtr = method.implementation;
    const orig = new NativeFunction(origPtr, 'pointer', ['pointer', 'pointer', 'pointer', 'pointer', 'pointer']);
    const repl = new NativeCallback(function (self, sel, dataPtr, opts, errPtr) {
      let p = dataPtr;
      try {
        const np = patchNSDataPtr(dataPtr, false);
        if (np) p = np;
      } catch (e) { }
      return orig(self, sel, p, opts, errPtr);
    }, 'pointer', ['pointer', 'pointer', 'pointer', 'pointer', 'pointer']);
    Interceptor.replace(origPtr, repl);
    log('hooked NSJSONSerialization +JSONObjectWithData:options:error:');
  } catch (e) { log('hookJSONSerialization failed', e); }
}

// ---------- 2) -[NSURLSession dataTaskWithRequest:completionHandler:] ----------
const keepAliveBlocks = [];
const hookedReqImps = {};

function hookURLSessionClass(name) {
  try {
    const cls = ObjC.classes[name];
    if (!cls) return;
    const method = cls['- dataTaskWithRequest:completionHandler:'];
    if (!method) return;
    const imp = method.implementation;
    const key = imp.toString();
    if (hookedReqImps[key]) return;
    hookedReqImps[key] = true;
    Interceptor.attach(imp, {
      onEnter(args) {
        try {
          const req = new ObjC.Object(args[2]);
          const urlObj = req.URL();
          const url = urlObj ? urlObj.absoluteString().toString() : '';
          if (!isPrivateUrl(url) && !maybeRoomUrl(url)) return;
          const force = isPrivateUrl(url);
          const origBlock = args[3];
          if (origBlock.isNull()) return;
          const invokePtr = origBlock.add(16).readPointer();
          const invoke = new NativeFunction(invokePtr, 'void', ['pointer', 'pointer', 'pointer', 'pointer']);
          const block = new ObjC.Block({
            retType: 'void',
            argTypes: ['object', 'object', 'object'],
            implementation: function (data, response, error) {
              let dp = data ? data.handle : ptr(0);
              try {
                const np = patchNSDataPtr(dp, force);
                if (np) dp = np;
              } catch (e) { }
              invoke(origBlock, dp, response ? response.handle : ptr(0), error ? error.handle : ptr(0));
            }
          });
          keepAliveBlocks.push(block);
          args[3] = block.handle;
        } catch (e) { log('dataTask onEnter error', e); }
      }
    });
    log('hooked ' + name + ' dataTaskWithRequest:completionHandler:');
  } catch (e) { log('hookURLSessionClass ' + name + ' failed', e); }
}

function hookURLSession() {
  ['NSURLSession', '__NSCFURLSession', '__NSURLSession', 'NSURLSessionDataTask', '__NSCFURLSessionDataTask']
    .forEach(hookURLSessionClass);
}

// ---------- 3/4) LiveRoomGuard + BaseRoomViewModel 旗标 ----------
function hookNSObjectInit() {
  try {
    const guardCls = ObjC.classes[GUARD_CLASS];
    const vmCls = ObjC.classes[VM_CLASS];
    if (!guardCls && !vmCls) { log('guard/vm classes not found'); return; }
    const guardPtr = guardCls ? guardCls.handle : ptr(0);
    const vmPtr = vmCls ? vmCls.handle : ptr(0);

    const storeWeak = new NativeFunction(Module.findExportByName(null, 'objc_storeWeak'), 'pointer', ['pointer', 'pointer']);
    const loadWeak = new NativeFunction(Module.findExportByName(null, 'objc_loadWeakRetained'), 'pointer', ['pointer']);
    const release = new NativeFunction(Module.findExportByName(null, 'objc_release'), 'void', ['pointer']);
    const guardSlot = Memory.alloc(Process.pointerSize);
    const vmSlot = Memory.alloc(Process.pointerSize);
    guardSlot.writePointer(ptr(0));
    vmSlot.writePointer(ptr(0));

    const initMethod = ObjC.classes.NSObject['- init'];
    const initImp = initMethod.implementation;
    Interceptor.attach(initImp, {
      onLeave(retval) {
        if (retval.isNull()) return;
        try {
          const isa = retval.readPointer();
          if (!guardPtr.isNull() && isa.equals(guardPtr)) {
            storeWeak(guardSlot, retval);
            retval.add(OFF_TRY_WATCHING).writeU8(1);
            retval.add(OFF_PASSWORD_CONFIRMED).writeU8(1);
            log('captured LiveRoomGuard ' + retval);
          } else if (!vmPtr.isNull() && isa.equals(vmPtr)) {
            storeWeak(vmSlot, retval);
            retval.add(OFF_PRIVATE_TYPE).writeU8(0);
            log('captured BaseRoomViewModel ' + retval);
          }
        } catch (e) { }
      }
    });
    log('hooked -[NSObject init]');

    setInterval(function () {
      try {
        let p = loadWeak(guardSlot);
        if (!p.isNull()) {
          p.add(OFF_TRY_WATCHING).writeU8(1);
          p.add(OFF_PASSWORD_CONFIRMED).writeU8(1);
          release(p);
        }
        p = loadWeak(vmSlot);
        if (!p.isNull()) {
          p.add(OFF_PRIVATE_TYPE).writeU8(0);
          release(p);
        }
      } catch (e) { }
    }, 25);
  } catch (e) { log('hookNSObjectInit failed', e); }
}

function main() {
  log('plugin loading...');
  hookJSONSerialization();
  hookURLSession();
  hookNSObjectInit();
  log('plugin ready');
}

setImmediate(main);
