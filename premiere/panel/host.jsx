// LuxMic Clean: Premiere side. Reads the selected audio clips and puts the
// cleaned clip back in sync. Originals are never changed or deleted.

function lux_q(s) {
  return '"' + String(s).replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/[\r\n\t]+/g, ' ') + '"';
}

function lux_same(a, b) {
  try {
    if (a.nodeId && b.nodeId) return a.nodeId == b.nodeId;
  } catch (e) {}
  return a.name == b.name && Math.abs(a.start.seconds - b.start.seconds) < 0.001 &&
    Math.abs(a.end.seconds - b.end.seconds) < 0.001;
}

// Selected audio clips, plus the audio linked to any selected video clip.
// Video clips with no linked audio are listed separately.
function lux_selection() {
  try {
    var seq = app.project.activeSequence;
    if (!seq) return '{"items":[],"videos":[]}';
    var selVideo = [];
    for (var v = 0; v < seq.videoTracks.numTracks; v++) {
      var vt = seq.videoTracks[v];
      for (var w = 0; w < vt.clips.numItems; w++) {
        var vc = vt.clips[w];
        var vs = false;
        try { vs = vc.isSelected(); } catch (e0) {}
        if (vs) selVideo.push(vc);
      }
    }
    var videoHasAudio = [];
    for (var z = 0; z < selVideo.length; z++) videoHasAudio.push(false);
    var parts = [];
    for (var t = 0; t < seq.audioTracks.numTracks; t++) {
      var tr = seq.audioTracks[t];
      for (var k = 0; k < tr.clips.numItems; k++) {
        var c = tr.clips[k];
        var sel = false;
        try { sel = c.isSelected(); } catch (e) {}
        for (var y = 0; y < selVideo.length; y++) {
          try {
            var linked = selVideo[y].getLinkedItems();
            for (var li = 0; li < linked.numItems; li++) {
              if (linked[li].mediaType == 'Audio' && lux_same(linked[li], c)) {
                sel = true; videoHasAudio[y] = true;
              }
            }
          } catch (e1) {}
        }
        if (!sel) continue;
        var p = '';
        try { p = c.projectItem.getMediaPath(); } catch (e2) {}
        var inSec = c.inPoint.seconds;
        var srcDur = c.outPoint.seconds - c.inPoint.seconds;
        var dur = c.end.seconds - c.start.seconds;
        var speed = Math.abs(srcDur - dur) > 0.05;
        parts.push('{"t":' + t + ',"k":' + k + ',"name":' + lux_q(c.name) + ',"path":' + lux_q(p) +
          ',"inSec":' + inSec + ',"dur":' + dur + ',"startSec":' + c.start.seconds +
          ',"endSec":' + c.end.seconds + ',"speed":' + (speed ? 'true' : 'false') + '}');
      }
    }
    var vids = [];
    for (var q = 0; q < selVideo.length; q++) {
      if (videoHasAudio[q]) continue;
      var vp = '';
      try { vp = selVideo[q].projectItem.getMediaPath(); } catch (e3) {}
      vids.push('{"name":' + lux_q(selVideo[q].name) + ',"path":' + lux_q(vp) + '}');
    }
    return '{"items":[' + parts.join(',') + '],"videos":[' + vids.join(',') + ']}';
  } catch (e) {
    return '{"error":' + lux_q('Premiere error: ' + e) + '}';
  }
}

function lux_norm(p) {
  return String(p).replace(/\//g, '\\').toLowerCase();
}

function lux_find(bin, wanted) {
  for (var i = 0; i < bin.children.numItems; i++) {
    var ch = bin.children[i];
    var found = null;
    if (ch.type == 2) {
      found = lux_find(ch, wanted);
      if (found) return found;
    } else {
      var mp = '';
      try { mp = ch.getMediaPath(); } catch (e) {}
      if (mp && lux_norm(mp) == wanted) return ch;
    }
  }
  return null;
}

function lux_place(a) {
  try {
    var seq = app.project.activeSequence;
    if (!seq) return '{"error":"Open a sequence first"}';
    app.project.importFiles([a.out], true, app.project.rootItem, false);
    var wanted = lux_norm(a.out);
    var pi = null;
    for (var n = 0; n < 30 && !pi; n++) {
      pi = lux_find(app.project.rootItem, wanted);
      if (!pi) $.sleep(200);
    }
    if (!pi) return '{"error":"Could not import the cleaned file"}';

    // First audio track that is empty over the clip's span.
    var target = -1;
    var count = seq.audioTracks.numTracks;
    for (var j = 0; j < count && target < 0; j++) {
      if (j == a.t) continue;
      var tr = seq.audioTracks[j];
      var free = true;
      for (var m = 0; m < tr.clips.numItems; m++) {
        var c = tr.clips[m];
        if (c.start.seconds < a.endSec - 0.001 && c.end.seconds > a.startSec + 0.001) { free = false; break; }
      }
      if (free) target = j;
    }
    if (target < 0) {
      return '{"placed":false,"note":"No free audio track. Cleaned clip is in the project bin"}';
    }
    seq.audioTracks[target].overwriteClip(pi, a.startSec);

    // Check it landed where it should.
    var ok = false;
    var tt = seq.audioTracks[target];
    for (var q = 0; q < tt.clips.numItems; q++) {
      if (Math.abs(tt.clips[q].start.seconds - a.startSec) < 0.01) { ok = true; break; }
    }
    if (!ok) return '{"placed":false,"note":"Could not confirm timeline placement. Cleaned clip is in the project bin"}';

    // Silence the original without removing it.
    try { seq.audioTracks[a.t].clips[a.k].disabled = true; } catch (e3) {}
    return '{"placed":true,"track":' + (target + 1) + '}';
  } catch (e) {
    return '{"error":' + lux_q('Premiere error: ' + e) + '}';
  }
}
