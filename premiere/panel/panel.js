(function () {
  var cp = require('child_process');
  var fs = require('fs');
  var path = require('path');
  var os = require('os');
  var cep = window.__adobe_cep__;

  var go = document.getElementById('go');
  var fill = document.getElementById('fill');
  var msg = document.getElementById('msg');
  var pct = document.getElementById('pct');
  var running = false, cancelled = false, child = null;

  function extDir() {
    var p = cep.getSystemPath('extension');
    p = decodeURIComponent(p.replace(/^file:\/+/, ''));
    return path.normalize(p);
  }
  function setBar(v) { v = Math.max(0, Math.min(100, v)); fill.style.width = v + '%'; pct.textContent = Math.round(v) + '%'; }
  function say(t, err) { msg.textContent = t || ''; msg.className = err ? 'err' : ''; }
  function jsx(code) {
    return new Promise(function (resolve) { cep.evalScript(code, function (r) { resolve(r); }); });
  }
  function parse(r) {
    try { return JSON.parse(r); } catch (e) { return { error: 'Premiere did not answer' }; }
  }
  function setRunning(on) {
    running = on; cancelled = false;
    go.textContent = on ? 'Cancel' : 'Clean audio';
    go.className = on ? 'cancel' : '';
  }

  // Counts the audio streams in the source file. LuxMic only cleans files with
  // exactly one, so it can never clean a different track than the clip uses.
  function audioStreams(file) {
    return new Promise(function (resolve) {
      var ff = path.join(extDir(), 'bin', 'ffmpeg.exe');
      var text = '';
      var c;
      try { c = cp.spawn(ff, ['-hide_banner', '-i', file], { windowsHide: true }); }
      catch (e) { resolve(-1); return; }
      c.stderr.on('data', function (d) { text += d.toString(); });
      c.on('error', function () { resolve(-1); });
      c.on('close', function () {
        var m = text.match(/Stream #\d+:\d+[^\n]*: Audio/g);
        resolve(m ? m.length : (text.indexOf('Stream #') >= 0 ? 0 : -1));
      });
    });
  }

  function clean(item, stream, onProgress) {
    return new Promise(function (resolve, reject) {
      var dir = extDir();
      var exe = path.join(dir, 'bin', 'luxmic-clean.exe');
      var outDir = path.join(os.homedir(), 'Documents', 'LuxMic Clean');
      fs.mkdirSync(outDir, { recursive: true });
      var base = path.basename(item.path, path.extname(item.path)).replace(/[^\w\-. ]+/g, '_');
      var out = path.join(outDir, base + '_clean_' + Date.now() + '.wav');
      var args = ['--model', path.join(dir, 'bin', 'dpdfnet8_48khz_hr.onnx'),
        '--ffmpeg', path.join(dir, 'bin', 'ffmpeg.exe'),
        '--in', item.path, '--out', out,
        '--start', String(item.inSec), '--dur', String(item.dur), '--stream', String(stream)];
      if (!fs.existsSync(exe)) { reject(new Error('Helper missing, run install.bat again')); return; }
      var buf = '', err = '', last = '';
      child = cp.spawn(exe, args, { windowsHide: true });
      child.stdout.on('data', function (d) {
        buf += d.toString();
        var lines = buf.split(/\r?\n/); buf = lines.pop();
        lines.forEach(function (l) {
          var m = /^PROGRESS (\d+)/.exec(l);
          if (m) onProgress(parseInt(m[1], 10));
          else if (l.indexOf('ERROR ') === 0) last = l.substring(6);
        });
      });
      child.stderr.on('data', function (d) { err += d.toString(); });
      child.on('error', function (e) { reject(e); });
      child.on('close', function (code) {
        child = null;
        if (cancelled) { reject(new Error('Cancelled')); return; }
        if (code === 0 && fs.existsSync(out)) resolve(out);
        else reject(new Error(last || err.trim() || ('Helper failed (' + code + ')')));
      });
    });
  }

  var cache = {}; // media path -> number of audio tracks
  function streamsOf(file) {
    if (!file) return Promise.resolve(-1);
    if (cache[file] !== undefined) return Promise.resolve(cache[file]);
    return audioStreams(file).then(function (n) { if (n >= 0) cache[file] = n; return n; });
  }

  var current = { items: [] }, lastKey = '', polling = false;
  var trackSel = document.getElementById('track');

  async function refresh() {
    if (running || polling) return;
    polling = true;
    try {
      var raw = await jsx('lux_selection()');
      if (running) return;
      if (raw === lastKey) return;
      lastKey = raw;
      var sel = parse(raw);
      current = { items: [] };
      go.disabled = true;
      trackSel.style.display = 'none';
      setBar(0); pct.textContent = '';
      if (sel.error) { say(sel.error, true); return; }
      if (sel.items.length) {
        var most = 1;
        for (var i = 0; i < sel.items.length; i++) {
          var n = await streamsOf(sel.items[i].path);
          sel.items[i].streams = n;
          if (n > most) most = n;
        }
        if (raw !== lastKey || running) return;
        current = sel;
        trackSel.innerHTML = '';
        if (most > 1) {
          for (var k = 1; k <= most; k++) {
            var o = document.createElement('option');
            o.value = String(k - 1); o.textContent = 'Audio track ' + k;
            trackSel.appendChild(o);
          }
          trackSel.style.display = 'block';
        }
        go.disabled = false;
        say(most > 1 ? 'This file has ' + most + ' audio tracks' : '');
      } else if (sel.videos.length) {
        var n2 = await streamsOf(sel.videos[0].path);
        if (raw !== lastKey || running) return;
        if (n2 === 0) say('This clip has no audio');
        else say('Audio is unlinked. Select the audio clip');
      } else {
        say('Select an audio clip');
      }
    } finally {
      polling = false;
    }
  }

  async function run() {
    setRunning(true); setBar(0); say('Starting');
    try {
      var items = current.items;
      if (!items.length) { say('Select an audio clip', true); return; }
      var stream = trackSel.style.display === 'none' ? 0 : parseInt(trackSel.value, 10) || 0;
      var notes = [];
      for (var i = 0; i < items.length; i++) {
        var it = items[i];
        if (cancelled) throw new Error('Cancelled');
        if (!it.path) { notes.push('"' + it.name + '" has no media file'); continue; }
        if (it.speed) { notes.push('"' + it.name + '" has a speed change, skipped'); continue; }
        if (it.streams < 1) { notes.push('"' + it.name + '": could not read the audio, skipped'); continue; }
        var use = Math.min(stream, it.streams - 1);
        say(items.length > 1 ? 'Cleaning ' + (i + 1) + ' of ' + items.length : 'Cleaning');
        var out = await clean(it, use, function (p) { setBar((i * 100 + p) / items.length); });
        setBar(((i + 1) * 100) / items.length - 1);
        say('Adding to timeline');
        var res = parse(await jsx('lux_place(' + JSON.stringify({ t: it.t, k: it.k, out: out, startSec: it.startSec, endSec: it.endSec }) + ')'));
        if (res.error) notes.push(res.error);
        else if (!res.placed) notes.push(res.note || 'Added to project bin only');
      }
      setBar(100);
      if (notes.length) say(notes.join('. '), true);
      else say('Done');
    } catch (e) {
      setBar(0);
      say(e.message === 'Cancelled' ? 'Cancelled' : e.message, e.message !== 'Cancelled');
    } finally {
      setRunning(false);
      go.disabled = false;
    }
  }

  setInterval(refresh, 800);
  refresh();

  go.addEventListener('click', function () {
    if (!running) { run(); return; }
    cancelled = true;
    if (child) { try { child.kill(); } catch (e) {} }
  });
})();
