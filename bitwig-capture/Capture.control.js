// Capture 0.4.1 for Bitwig Studio
// Listens to the notes of the selected track (without a MIDI port, so it runs alongside
// other controller scripts) and writes them to a new launcher clip at the press of a button.
loadAPI(17);
host.defineController("TT-Tools", "Capture", "0.4.1", "ac021384-5a58-4764-93a3-3eb8f94fade1", "TT-Tools");
host.defineMidiPorts(0, 0);

var SLOTS = 64;          // number of scenes searched for a free slot
var STEP = 1 / 128;      // beats per grid step
var MAX_BARS = 64;       // "Earlier" goes back this far at most
var GRID = 2048;         // grid steps in the clip
var MAX_NOTES = 4000;    // buffer size
var JUMP = 0.1;          // beats from which a position report counts as a jump

var track, clip, slot, slots, transport, tempo, sigNum, sigDen;
var barsSetting, offsetSetting, resultSetting;

var PORT = 47611;        // UDP port on which the Capture plugin reports its notes

var sources = {};        // plugin id -> {notes: [{p, v, ms, end, playing, beat, bpm, rx, track}], held}
var links = {};          // track -> plugin id -> how well its notes match those of the track
var recentPlugin = [];   // latest note starts from plugins {id, p, t} ...
var recentTrack = [];    // ... and from the selected track {p, t}
var notes = [];          // the track's notes as reported by Bitwig {p, v, t0, t1, seg}
var held = {};           // pitch -> sounding note
var seg = null;          // section with constant tempo and continuous position
var trackKey = null;
var busy = false;        // a clip is being written or a test is running
var test = null;
var captured = null;     // the last captured clip: {key, slot, section, bars, length, count}

function now() { return Date.now(); }

function init() {
   transport = host.createTransport();
   tempo = transport.tempo().value();
   tempo.markInterested();
   sigNum = transport.timeSignature().numerator();
   sigDen = transport.timeSignature().denominator();
   sigNum.markInterested();
   sigDen.markInterested();

   track = host.createCursorTrack("capture", "Capture", 0, SLOTS, true);
   track.position().markInterested();
   track.name().markInterested();
   track.canHoldNoteData().markInterested();
   slots = track.clipLauncherSlotBank();
   for (var i = 0; i < SLOTS; i++) slots.getItemAt(i).hasContent().markInterested();

   clip = track.createLauncherCursorClip(GRID, 128);
   clip.exists().markInterested();
   slot = clip.clipLauncherSlot();
   slot.sceneIndex().markInterested();

   newSegment(false);
   transport.isPlaying().addValueObserver(function (on) { newSegment(on); });
   tempo.addRawValueObserver(function () { newSegment(seg.playing); });
   transport.playPosition().addValueObserver(onPosition);
   track.position().addValueObserver(onTrack);
   track.name().addValueObserver(onTrack);
   track.playingNotes().addValueObserver(onNotes);

   offsetSetting = host.getPreferences().getNumberSetting("Offset", "Capture", -200, 200, 0.1, "ms", 0);
   offsetSetting.markInterested();

   var ui = host.getDocumentState();
   barsSetting = ui.getEnumSetting("Bars", "Capture", ["1", "2", "4", "8"], "4");
   barsSetting.markInterested();
   ui.getSignalSetting("Capture notes", "Capture", "Capture").addSignalObserver(capture);
   ui.getSignalSetting("Add what came before", "Capture", "Earlier").addSignalObserver(function () { resize(1); });
   ui.getSignalSetting("Shorten at the front", "Capture", "Less").addSignalObserver(function () { resize(-1); });
   ui.getSignalSetting("Clear buffer", "Capture", "Clear").addSignalObserver(function () {
      clearBuffer();
      sources = {};
      report("Buffer cleared");
   });
   ui.getSignalSetting("Measure accuracy", "Timing", "Timing test").addSignalObserver(startTest);
   resultSetting = ui.getStringSetting("Result", "Timing", 200, "not measured yet");

   if (!host.addDatagramPacketObserver("Capture", PORT, onPacket))
      report("Capture: port " + PORT + " is in use, the plugin cannot be heard");

   println("Capture 0.4.1 ready");
}

function flush() {}
function exit() {}

function report(text) {
   println(text);
   host.showPopupNotification(text);
}

function clearBuffer() {
   notes = [];
   held = {};
}

function onTrack() {
   var key = track.position().get() + "|" + track.name().get();
   if (key !== trackKey) {
      trackKey = key;
      clearBuffer();
   }
}

// ---------- Time base ----------

function newSegment(playing) {
   seg = { playing: playing, bpm: tempo.getRaw(), samples: [], shift: 0, odd: [] };
}

function median(list) {
   var s = list.slice().sort(function (a, b) { return a - b; });
   var m = s.length >> 1;
   return s.length % 2 ? s[m] : (s[m - 1] + s[m]) / 2;
}

function barBeats() { return sigNum.get() * 4 / sigDen.get(); }

// Distance to the nearest multiple of m
function wrap(x, m) { return x - Math.round(x / m) * m; }

function onPosition(pos) {
   if (!seg.playing) return;
   var a = pos - now() * seg.bpm / 60000 - seg.shift;
   if (seg.samples.length >= 5) {
      var r = a - median(seg.samples);
      if (Math.abs(r) > JUMP) {
         // Only three matching outliers make a jump, a single one is just late.
         if (seg.odd.length && Math.abs(r - seg.odd[0]) > JUMP) seg.odd = [];
         seg.odd.push(r);
         if (seg.odd.length < 3) return;
         var d = median(seg.odd);
         var bar = barBeats();
         if (Math.abs(wrap(d, bar)) < JUMP) {
            seg.shift += Math.round(d / bar) * bar;   // loop by whole bars: the grid stays the same
            seg.odd = [];
         } else {
            newSegment(true);
         }
         return;
      }
      seg.odd = [];
   }
   seg.samples.push(a);
   if (seg.samples.length > 64) seg.samples.shift();
}

// Time in beats; while the transport is playing, relative to its bar grid
function beatAt(t, s) {
   var anchor = s.playing && s.samples.length ? median(s.samples) : 0;
   return t * s.bpm / 60000 + anchor;
}

// ---------- Notes from the Capture plugin (exact) ----------

function onPacket(data) {
   var text = "", i;
   for (i = 0; i < data.length; i++) text += String.fromCharCode(data[i]);
   var f = text.split(" ");
   if (f[0] !== "CAP1" || f.length !== 9) return;
   var id = f[1], p = Number(f[3]), ms = Number(f[5]) / 1000;
   var src = sources[id] || (sources[id] = { notes: [], held: {} });
   if (src.held[p]) {
      src.held[p].end = ms;
      delete src.held[p];
   }
   if (f[2] !== "1") return;
   var n = { p: p, v: Number(f[4]), ms: ms, end: null, playing: f[6] === "1",
             beat: Number(f[7]) / 1e6, bpm: Number(f[8]) / 1e4, rx: now(), track: trackKey };
   src.held[p] = n;
   if (test) {
      (test.plugin[id] = test.plugin[id] || []).push(n);
   } else {
      src.notes.push(n);
      if (src.notes.length > MAX_NOTES) src.notes.shift();
   }
   recentPlugin = recent(recentPlugin);
   recentPlugin.push({ id: id, p: p, t: n.rx });
   recentTrack = recent(recentTrack);
   for (i = 0; i < recentTrack.length; i++) if (recentTrack[i].p === p) link(id);
}

// The plugin does not know its track. But Bitwig reports, roughly timed, what the selected
// track plays: the plugin that reports the same notes at the same time hears this track. It
// can sit on the track itself or on a central track that always listens to the keyboard.
function recent(list) {
   var t = now();
   return list.filter(function (n) { return t - n.t < 200; });
}

function link(id) {
   var l = links[trackKey] || (links[trackKey] = {});
   for (var k in l) l[k] *= 0.9;
   l[id] = (l[id] || 0) + 1;
}

function linkedPlugin() {
   var l = links[trackKey], best = null;
   for (var k in l) if (best === null || l[k] > l[best]) best = k;
   return best;
}

// ---------- Notes as reported by Bitwig (coarse) ----------

function onNotes(list) {
   var t = now();
   var on = {}, p, i;
   for (i = 0; i < list.length; i++) on[list[i].pitch()] = list[i].velocity();

   for (p in held) {
      // A different velocity at the same pitch means the key was struck again
      if (on[p] === undefined || on[p] !== held[p].v) {
         held[p].t1 = t;
         delete held[p];
      }
   }
   for (p in on) {
      if (held[p]) continue;
      var n = { p: Number(p), v: on[p], t0: t, t1: null, seg: seg };
      held[p] = n;
      recentTrack = recent(recentTrack);
      recentTrack.push({ p: n.p, t: t });
      recentPlugin = recent(recentPlugin);
      for (i = 0; i < recentPlugin.length; i++) if (recentPlugin[i].p === n.p) link(recentPlugin[i].id);
      if (test) {
         test.events.push(n);
      } else if (!busy) {
         notes.push(n);
         if (notes.length > MAX_NOTES) notes.shift();
      }
   }
}

// ---------- Capturing ----------

// Both return the last section as {playing, list: [{b, e, p, v}]} in beats, or null
function trackSection() {
   if (!notes.length) return null;
   var s = notes[notes.length - 1].seg;
   var off = s.playing ? offsetSetting.getRaw() * s.bpm / 60000 : 0;
   var list = [];
   for (var i = 0; i < notes.length; i++) {
      var n = notes[i];
      if (n.seg !== s) continue;
      var b = beatAt(n.t0, s) - off;
      list.push({ b: b, e: b + ((n.t1 === null ? now() : n.t1) - n.t0) * s.bpm / 60000, p: n.p, v: n.v });
   }
   return { playing: s.playing, list: list };
}

function pluginSection() {
   var src = sources[linkedPlugin()], key = trackKey;
   if (!src) return null;
   // A central plugin hears every track, so only the notes played while this one was selected count
   var end = src.notes.length - 1;
   while (end >= 0 && src.notes[end].track !== key) end--;
   if (end < 0) return null;
   var last = src.notes[end];
   // With the transport stopped no clip can play. If the track sounded without the plugin
   // noticing, the plugin was removed or switched off.
   var latest = notes[notes.length - 1];
   if (latest && !latest.seg.playing && latest.t0 - src.notes[src.notes.length - 1].rx > 500) return null;
   var perMs = last.bpm / 60000, bar = barBeats();
   var anchor = last.playing ? last.beat - last.ms * perMs : 0;
   var list = [];
   for (var i = end; i >= 0; i--) {
      var n = src.notes[i];
      if (n.playing !== last.playing || Math.abs(n.bpm - last.bpm) > 0.001) break;
      // A loop by whole bars keeps the grid, any other jump begins a new section
      if (n.playing && Math.abs(wrap(n.beat - n.ms * perMs - anchor, bar)) > 0.02) break;
      if (n.track !== key) continue;
      var off = n.end === null ? n.ms + now() - n.rx : n.end;
      list.unshift({ b: n.ms * perMs + anchor, e: off * perMs + anchor, p: n.p, v: n.v });
   }
   return { playing: last.playing, list: list };
}

// Returns {length, notes: [{b, d, p, v}]} in beats from the clip start
function buildClip(s, bars) {
   var list = s.list, bar = barBeats(), i, n;
   var last = list[list.length - 1];
   var start, end;
   if (s.playing) {
      end = (Math.floor(last.b / bar) + 1) * bar;
      start = Math.max(end - bars * bar, Math.floor((list[0].b + JUMP) / bar) * bar);
   } else {
      // Played freely: the clip starts with the first note of the window
      for (i = 0; list[i].b <= last.b - bars * bar; i++);
      start = list[i].b;
      // A last note that only just rings into the next bar does not add one
      end = start + Math.min(bars, Math.max(Math.floor((last.b - start) / bar) + 1, Math.ceil((last.e - start) / bar - 0.05))) * bar;
   }
   var out = [];
   for (i = 0; i < list.length; i++) {
      n = list[i];
      if (n.b < start - JUMP || n.b >= end) continue;
      var from = Math.max(0, n.b - start);
      out.push({ b: from, d: Math.min(n.e, end) - start - from, p: n.p, v: n.v });
   }
   return { length: end - start, notes: out };
}

function capture() {
   if (busy) return;
   var exact = pluginSection();
   var section = exact || trackSection();
   if (!section) {
      report("Capture: no notes in the buffer");
      return;
   }
   var data = buildClip(section, Number(barsSetting.get()));
   writeClip(data, STEP, "Capture", function (target) {
      busy = false;
      captured = { key: trackKey, slot: target, section: section };
      remember(data);
      report("Capture: " + size(data) + (exact ? "" : " (without plugin, timing is approximate)"));
   });
}

function size(data) {
   var bars = Math.round(data.length / barBeats());
   return bars + (bars === 1 ? " bar, " : " bars, ") + data.notes.length + (data.notes.length === 1 ? " note" : " notes");
}

function remember(data) {
   captured.bars = Math.round(data.length / barBeats());
   captured.length = data.length;
   captured.count = data.notes.length;
}

// Earlier / Less: write the captured clip again with more or fewer bars, the end stays
function resize(by) {
   if (busy) return;
   if (!captured) {
      report("Capture: nothing captured yet");
      return;
   }
   if (!isSelected(captured.key, captured.slot)) {
      report("Capture: please select the captured clip first");
      return;
   }
   var bars = captured.bars, data = null;
   // An empty bar in between changes nothing, so go on to the next one with notes
   do {
      bars += by;
      if (bars < 1 || bars > MAX_BARS) {
         report(by < 0 ? "Capture: one bar is the minimum" : "Capture: nothing earlier in the buffer");
         return;
      }
      data = buildClip(captured.section, bars);
   } while (by > 0 && data.length === captured.length && data.notes.length === captured.count);
   busy = true;
   clip.getLoopLength().set(data.length);
   fillClip(data, STEP, captured.key, captured.slot, captured.length, function () {
      busy = false;
      remember(data);
      report("Capture: " + size(data));
   });
}

function isSelected(key, target) {
   return trackKey === key && clip.exists().get() && slot.sceneIndex().get() === target &&
      slots.getItemAt(target).hasContent().get();
}

function writeClip(data, step, name, done) {
   if (!track.canHoldNoteData().get()) {
      report("Capture: please select an instrument track");
      return;
   }
   var target = 0;
   for (var i = 0; i < SLOTS; i++) if (slots.getItemAt(i).hasContent().get()) target = i + 1;
   if (target >= SLOTS) {
      report("Capture: no free slot in the first " + SLOTS + " scenes");
      return;
   }
   busy = true;
   var key = trackKey;
   track.createNewLauncherClip(target, Math.ceil(data.length));

   // Only write if the new, previously empty slot is really the selected one.
   var tries = 0;
   function wait() {
      if (isSelected(key, target)) {
         clip.setName(name);
         if (data.length !== Math.ceil(data.length)) clip.getLoopLength().set(data.length);
         fillClip(data, step, key, target, 0, function () { done(target); });
      } else if (++tries < 40) {
         host.scheduleTask(wait, 50);
      } else {
         busy = false;
         report("Capture: new clip not detected, nothing written");
      }
   }
   host.scheduleTask(wait, 100);
}

// Writes the notes page by page, GRID steps each; with an oldLength the clip is emptied before
function fillClip(data, step, key, target, oldLength, done) {
   var pages = [], next = {}, i;   // next: pitch -> step of the following note
   var count = Math.max(1, Math.ceil(data.length / step / GRID));
   for (i = 0; i < count; i++) pages.push([]);
   for (i = data.notes.length - 1; i >= 0; i--) {
      var n = data.notes[i];
      var x = Math.round(n.b / step);
      var len = Math.max(1, Math.round(n.d / step));
      if (next[n.p] !== undefined) len = Math.min(len, next[n.p] - x);
      if (len < 1 || x * step >= data.length) continue;
      next[n.p] = x;
      pages[Math.floor(x / GRID)].push({ x: x % GRID, p: n.p, v: Math.max(1, Math.min(127, Math.round(n.v))), d: len * step });
   }
   var page = 0;
   clip.setStepSize(step);
   clip.scrollToStep(0);
   host.scheduleTask(write, 100);

   function write() {
      if (!isSelected(key, target)) {
         busy = false;
         report("Capture: selection changed, the clip is incomplete");
         return;
      }
      if (oldLength && page === 0) clip.clearSteps();   // empties the whole clip, not only the visible page
      pages[page].forEach(function (n) { clip.setStep(n.x, n.p, n.v, n.d); });
      if (++page < pages.length) {
         clip.scrollToStep(page * GRID);
         host.scheduleTask(write, 50);
      } else {
         clip.scrollToStep(0);
         done();
      }
   }
}

// ---------- Timing test ----------
// Plays a clip with a known grid and compares the reported times.
// Bar 1: 16 ascending sixteenths, bar 2: 16 sixteenths on the same key.

var TEST_LEN = 8;        // Beats
var TEST_PASSES = 2;
var REPEAT_KEY = 72;

function testPattern() {
   var list = [];
   for (var i = 0; i < 32; i++) list.push({ b: i / 4, d: 0.125, p: i < 16 ? 48 + i : REPEAT_KEY, v: 100 });
   return list;
}

function startTest() {
   if (busy) return;
   writeClip({ length: TEST_LEN, notes: testPattern() }, 0.125, "Timing test", function () {
      var wasPlaying = seg.playing;
      test = { events: [], plugin: {}, begun: now() };
      clip.launch();
      report("Timing test running, please do not play");
      host.scheduleTask(function () { if (!seg.playing) transport.play(); }, 500);
      function poll() {
         var ev = test.events;
         var full = ev.length && now() - ev[0].t0 > TEST_LEN * TEST_PASSES * 60000 / ev[0].seg.bpm;
         if (!full && now() - test.begun < 60000) {
            host.scheduleTask(poll, 100);
            return;
         }
         track.stop();
         if (!wasPlaying) transport.stop();
         var exact = test.plugin[linkedPlugin()];
         test = null;
         busy = false;
         finishTest(ev, exact);
      }
      host.scheduleTask(poll, 100);
   });
}

function finishTest(ev, exact) {
   var s = ev.length ? ev[ev.length - 1].seg : null;   // the first note can arrive before the play report
   var coarse = s && analyse(ev.map(function (n) { return { p: n.p, t: n.t0 }; }), s.bpm);
   if (coarse) {
      // Offset against the transport position; the clip starts on a whole beat
      coarse.offset = s.samples.length >= 5 ? wrap(beatAt(coarse.start, s), 1) * 60000 / s.bpm : 0;
      offsetSetting.setRaw(Math.abs(coarse.offset) > 150 ? 0 : coarse.offset);
   }
   var fine = null;
   if (exact) {
      var last = exact[exact.length - 1];
      fine = analyse(exact.map(function (n) { return { p: n.p, t: n.ms }; }), last.bpm);
      if (fine) fine.offset = wrap(last.beat + (fine.start - last.ms) * last.bpm / 60000, 1) * 60000 / last.bpm;
   }
   var text = "Plugin: " + (exact ? describe(fine) : "not on this track") + " | Bitwig: " + describe(coarse);
   resultSetting.set(text);
   report(text);
}

function describe(r) {
   if (!r) return "too few notes";
   return "spread " + r.p95.toFixed(1) + " ms, max " + r.max.toFixed(1) + " ms, " + r.count + "/" +
      32 * TEST_PASSES + " notes, offset " + r.offset.toFixed(1) + " ms";
}

// ev: [{p, t}]; start is the time of beat 0 of the clip, corrected by the median deviation
function analyse(ev, bpm) {
   var first = null, i, n, k;
   for (i = 0; i < ev.length && !first; i++) if (ev[i].p >= 48 && ev[i].p < 64) first = ev[i];
   if (!first) return null;
   var perBeat = 60000 / bpm;
   var origin = first.t - (first.p - 48) / 4 * perBeat;
   var seen = {}, dev = [];
   for (i = 0; i < ev.length; i++) {
      n = ev[i];
      var b = (n.t - origin) / perBeat;
      if (n.p >= 48 && n.p < 64) {
         k = n.p - 48;
         k += 32 * Math.round((b - k / 4) / TEST_LEN);
      } else if (n.p === REPEAT_KEY) {
         k = Math.round(b * 4);
         if (((k % 32) + 32) % 32 < 16) continue;
      } else continue;
      if (k < 0 || k >= 32 * TEST_PASSES || seen[k]) continue;
      seen[k] = true;
      dev.push((b - k / 4) * perBeat);
   }
   if (dev.length < 16) return null;
   var mid = median(dev);
   var abs = dev.map(function (d) { return Math.abs(d - mid); });
   abs.sort(function (x, y) { return x - y; });
   return { p95: abs[Math.ceil(abs.length * 0.95) - 1], max: abs[abs.length - 1], count: dev.length, start: origin + mid };
}
