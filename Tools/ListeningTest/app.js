/*
 * ZYGOTE EQ listening test: blind ABX and MUSHRA (ITU-R BS.1534-3 style) on loudness-matched stimuli.
 *
 * Plain ES2020 without modules or dependencies. index.html loads this file as a classic script, so the page also
 * works when it is opened straight from disk (file://), where ES modules and fetch() of local files are blocked.
 *
 *   1. constants
 *   2. pure functions: paths and file matching, manifest validation, WAV headers, loudness, randomness, statistics,
 *      summaries. They are exported through module.exports so that Node can test them.
 *   3. browser user interface: audio engine, waveform, rating sliders, screens, keyboard. It starts only when a DOM
 *      is present.
 */
(function (factory) {
  'use strict';
  const api = factory();
  if (typeof module === 'object' && module && module.exports) module.exports = api;
  if (typeof window !== 'undefined' && typeof document !== 'undefined') {
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', () => api.startApp(), { once: true });
    else api.startApp();
  }
})(function () {
  'use strict';

  /* =============================================== 1. Constants =============================================== */

  const APP_VERSION = '1.0.0';
  const RESULTS_FORMAT = 'zygote-eq-listening-test-results';
  const RESULTS_FORMAT_VERSION = 1;

  const HIDDEN_REFERENCE_ID = 'hidden_reference';
  const LOUDNESS_TOLERANCE_DB = 0.2;
  const ALPHA = 0.05;
  const MAX_REPETITIONS = 1000;
  const MUSHRA_MAX_SIGNALS = 12;     // ITU-R BS.1534-3 §5.3: at most 12 signals to grade in a trial
  const MUSHRA_MAX_SECONDS = 12;     // ITU-R BS.1534-3 §5.1: excerpts of about 10 s, preferably not over 12 s
  const POST_SCREEN_SCORE = 90;      // ITU-R BS.1534-3 §4.1.2
  const POST_SCREEN_FRACTION = 0.15; // ITU-R BS.1534-3 §4.1.2

  const FADE_S = 0.005;              // linear crossfade on a switch; fade-in/out on play, stop and seek
  const START_LEAD_S = 0.04;         // every source of a playback group starts at the same future time
  const SWITCH_LEAD_S = 0.01;        // every gain ramp of a switch starts at the same future time
  const MIN_REGION_S = 0.05;
  const PEAK_BINS = 2048;

  const QUALITY_SCALE = [
    { label: 'Excellent', min: 80, max: 100 },
    { label: 'Good', min: 60, max: 80 },
    { label: 'Fair', min: 40, max: 60 },
    { label: 'Poor', min: 20, max: 40 },
    { label: 'Bad', min: 0, max: 20 },
  ];

  /* ============================================ 2. Pure functions ============================================ */

  /* ---- small helpers ---- */

  function clamp(x, lo, hi) { return x < lo ? lo : x > hi ? hi : x; }
  function isPlainObject(v) { return v !== null && typeof v === 'object' && !Array.isArray(v); }
  function isNonEmptyString(v) { return typeof v === 'string' && v.trim() !== ''; }
  function finiteOrNull(x) { return Number.isFinite(x) ? x : null; }
  function round(x, digits) {
    if (!Number.isFinite(x)) return null;
    const f = Math.pow(10, digits);
    return Math.round(x * f) / f;
  }
  function errorText(e) { return (e && e.message) || String(e); }

  /** JSON rendering of a value for error messages, shortened. */
  function describe(v) {
    if (v === undefined) return 'nothing';
    let s;
    try { s = JSON.stringify(v); } catch (e) { s = String(v); }
    if (s === undefined) s = String(v);
    return s.length > 60 ? s.slice(0, 57) + '...' : s;
  }

  function qualityLabel(v) {
    for (const q of QUALITY_SCALE) if (v >= q.min) return q.label;
    return 'Bad';
  }

  /* ---- paths and file matching ---- */

  function basenameOf(p) { const s = String(p); const i = s.lastIndexOf('/'); return i >= 0 ? s.slice(i + 1) : s; }
  function dirnameOf(p) { const s = String(p); const i = s.lastIndexOf('/'); return i >= 0 ? s.slice(0, i) : ''; }

  /** True for "C:\x", "/x", "\\server\x" and URLs such as "file:///x": manifest paths must be relative. */
  function isAbsolutePath(p) {
    return /^(?:[A-Za-z]:[\\/]|[\\/]|[A-Za-z][A-Za-z0-9+.-]*:\/\/)/.test(String(p));
  }

  /** Forward slashes, no empty or "." segments, ".." resolved; `escapes` when ".." climbs above the root. */
  function normalizeRelPath(p) {
    const out = [];
    let escapes = false;
    for (const seg of String(p).replace(/\\/g, '/').split('/')) {
      if (seg === '' || seg === '.') continue;
      if (seg === '..') {
        if (out.length) out.pop();
        else escapes = true;
        continue;
      }
      out.push(seg);
    }
    return { path: out.join('/'), escapes };
  }

  /** Path of a selected file relative to the chosen folder (webkitRelativePath without its first segment). */
  function relativePathOfFile(file) {
    const rel = (file && file.webkitRelativePath) || '';
    if (rel) {
      const parts = String(rel).replace(/\\/g, '/').split('/').filter(Boolean);
      if (parts.length > 1) parts.shift();
      return parts.join('/');
    }
    return String((file && file.name) || '');
  }

  function addToMultiMap(map, key, value) {
    const list = map.get(key);
    if (list) list.push(value);
    else map.set(key, [value]);
  }

  /** Index of the selected files by relative path and by file name (both case-insensitive). */
  function buildFileIndex(files) {
    const entries = [];
    const byPath = new Map();
    const byName = new Map();
    let fromFolder = false;
    for (const file of files) {
      if (!file) continue;
      if (file.webkitRelativePath) fromFolder = true;
      const path = normalizeRelPath(relativePathOfFile(file)).path;
      if (!path) continue;
      const entry = { file, path, name: basenameOf(path) };
      entries.push(entry);
      addToMultiMap(byPath, path.toLowerCase(), entry);
      addToMultiMap(byName, entry.name.toLowerCase(), entry);
    }
    return { entries, byPath, byName, fromFolder };
  }

  /** Every manifest.json of the selection, the shallowest first. */
  function findManifests(index) {
    const depth = (p) => p.split('/').length;
    return index.entries
      .filter((e) => e.name.toLowerCase() === 'manifest.json')
      .sort((x, y) => depth(x.path) - depth(y.path) || (x.path < y.path ? -1 : x.path > y.path ? 1 : 0));
  }

  /**
   * Finds the file a manifest path points to: by its path relative to the folder of manifest.json first, then, if
   * that fails, by its file name when exactly one selected file has that name (the plain multi-file picker gives
   * names only).
   */
  function resolveFileRef(index, baseDir, ref) {
    if (!isNonEmptyString(ref)) return { error: 'empty file path' };
    if (isAbsolutePath(ref)) return { error: `"${ref}" is an absolute path; paths must be relative to the folder of manifest.json` };
    const joined = normalizeRelPath((baseDir ? baseDir + '/' : '') + ref);
    if (joined.escapes || !joined.path) return { error: `"${ref}" points outside the selected folder` };
    const exact = index.byPath.get(joined.path.toLowerCase());
    if (exact && exact.length) {
      return { entry: exact.find((e) => e.path === joined.path) || exact[0], path: joined.path, how: 'path' };
    }
    const name = basenameOf(joined.path);
    const same = index.byName.get(name.toLowerCase()) || [];
    if (same.length === 1) return { entry: same[0], path: joined.path, how: 'name' };
    if (same.length > 1) {
      return { error: `"${ref}" is not at "${joined.path}" and ${same.length} selected files are called "${name}"; select the whole test folder so that paths can be matched` };
    }
    return { error: `"${ref}" was not found among the selected files (expected at "${joined.path}")` };
  }

  /** The audio files of a trial, in a fixed order: A, B (ABX) or reference, then the stimuli (MUSHRA). */
  function trialFileRefs(type, trial) {
    if (type === 'abx') {
      return [
        { role: 'A', key: 'A', ref: trial.a, field: 'a', anchor: false },
        { role: 'B', key: 'B', ref: trial.b, field: 'b', anchor: false },
      ];
    }
    const refs = [{ role: 'reference', key: 'reference', ref: trial.reference, field: 'reference', anchor: false }];
    trial.stimuli.forEach((s, j) => refs.push({ role: 'stimulus', key: s.id, ref: s.file, field: `stimuli[${j}].file`, anchor: s.anchor }));
    return refs;
  }

  /** Resolves every file of a validated manifest. */
  function resolveManifestFiles(manifest, index, baseDir) {
    const errors = [];
    const warnings = [];
    let byName = 0;
    const trials = manifest.trials.map((trial, i) => {
      const refs = trialFileRefs(manifest.type, trial);
      const files = [];
      for (const r of refs) {
        const res = resolveFileRef(index, baseDir, r.ref);
        if (res.error) {
          errors.push(`trials[${i}].${r.field} (trial "${trial.name}"): ${res.error}`);
        } else {
          if (res.how === 'name') byName++;
          files.push({ role: r.role, key: r.key, anchor: r.anchor, ref: r.ref, path: res.entry.path, entry: res.entry, how: res.how });
        }
      }
      return { files, expected: refs.length };
    });
    if (byName && index.fromFolder) {
      warnings.push(`${byName} file reference(s) were found by file name only, not at their path relative to manifest.json`);
    }
    return { trials, errors, warnings, byName };
  }

  /* ---- manifest ---- */

  const TOP_KEYS = ['title', 'type', 'loudness', 'trials'];
  const ABX_KEYS = ['name', 'a', 'b', 'repetitions'];
  const MUSHRA_KEYS = ['name', 'reference', 'stimuli'];
  const STIMULUS_KEYS = ['id', 'file', 'anchor'];

  /**
   * Offset of the first syntax error of a JSON text (RFC 8259), or -1. Used only to point at the error, because the
   * messages of JSON.parse differ between browsers and some carry no position.
   */
  function jsonErrorOffset(s) {
    let i = 0;
    const n = s.length;
    const NUMBER = /-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?/y;
    const fail = () => { throw new RangeError(String(i)); };
    const ws = () => { while (i < n && (s[i] === ' ' || s[i] === '\t' || s[i] === '\n' || s[i] === '\r')) i++; };
    const word = (w) => { if (s.startsWith(w, i)) i += w.length; else fail(); };
    const string = () => {
      i++;
      while (i < n) {
        const c = s.charCodeAt(i);
        if (c === 0x22) { i++; return; }
        if (c < 0x20) fail();
        if (c === 0x5c) {
          const e = s[i + 1];
          if (e === 'u') {
            if (!/^[0-9a-fA-F]{4}$/.test(s.slice(i + 2, i + 6))) { i++; fail(); }
            i += 6;
          } else if (e !== undefined && '"\\/bfnrt'.includes(e)) {
            i += 2;
          } else {
            i++;
            fail();
          }
        } else {
          i++;
        }
      }
      fail();
    };
    const value = (depth) => {
      if (depth > 512) fail();
      ws();
      const c = s[i];
      if (c === '{') {
        i++;
        ws();
        if (s[i] === '}') { i++; return; }
        for (;;) {
          ws();
          if (s[i] !== '"') fail();
          string();
          ws();
          if (s[i] !== ':') fail();
          i++;
          value(depth + 1);
          ws();
          if (s[i] === ',') { i++; continue; }
          if (s[i] === '}') { i++; return; }
          fail();
        }
      }
      if (c === '[') {
        i++;
        ws();
        if (s[i] === ']') { i++; return; }
        for (;;) {
          value(depth + 1);
          ws();
          if (s[i] === ',') { i++; continue; }
          if (s[i] === ']') { i++; return; }
          fail();
        }
      }
      if (c === '"') { string(); return; }
      if (c === 't') { word('true'); return; }
      if (c === 'f') { word('false'); return; }
      if (c === 'n') { word('null'); return; }
      NUMBER.lastIndex = i;
      const m = NUMBER.exec(s);
      if (!m) fail();
      i += m[0].length;
    };
    try {
      value(0);
      ws();
      if (i < n) fail();
      return -1;
    } catch (e) {
      return e instanceof RangeError ? Number(e.message) : -1;
    }
  }

  /** JSON.parse that accepts a byte-order mark and reports line and column of a syntax error. */
  function parseManifestText(text) {
    let s = String(text);
    if (s.charCodeAt(0) === 0xfeff) s = s.slice(1);
    try {
      return { value: JSON.parse(s) };
    } catch (e) {
      const pos = jsonErrorOffset(s);
      if (pos < 0) return { error: `invalid JSON: ${errorText(e)}` };
      const before = s.slice(0, pos);
      const line = before.split('\n').length;
      const col = pos - before.lastIndexOf('\n');
      const near = s.slice(pos, pos + 24).split('\n')[0];
      const where = pos >= s.length ? 'the text ends too early' : `near ${JSON.stringify(near)}`;
      return { error: `invalid JSON at line ${line}, column ${col} (${where}): ${errorText(e)}` };
    }
  }

  /**
   * Validates a parsed manifest. Returns { errors, warnings, manifest }; manifest is a normalised copy (anchor
   * defaults to false), or null when there are errors.
   */
  function validateManifest(m) {
    const errors = [];
    const warnings = [];
    if (!isPlainObject(m)) {
      errors.push(`the manifest must be a JSON object with "title", "type", "loudness" and "trials" (found ${describe(m)})`);
      return { errors, warnings, manifest: null };
    }
    const unknownKeys = (obj, allowed, where) => {
      for (const k of Object.keys(obj)) {
        if (!allowed.includes(k)) warnings.push(`${where}unknown key "${k}" is ignored (expected: ${allowed.join(', ')})`);
      }
    };
    const checkPath = (v, where) => {
      if (!isNonEmptyString(v)) {
        errors.push(`${where} must be a non-empty relative file path (found ${describe(v)})`);
        return false;
      }
      if (isAbsolutePath(v)) {
        errors.push(`${where} is an absolute path (${describe(v)}); use a path relative to the folder of manifest.json`);
        return false;
      }
      if (!/\.wav$/i.test(v)) warnings.push(`${where} (${describe(v)}) does not end in .wav`);
      return true;
    };

    unknownKeys(m, TOP_KEYS, '');
    if (!isNonEmptyString(m.title)) errors.push(`"title" must be a non-empty string (found ${describe(m.title)})`);
    const type = m.type;
    const typeOk = type === 'abx' || type === 'mushra';
    if (!typeOk) errors.push(`"type" must be "abx" or "mushra" (found ${describe(type)})`);
    if (typeof m.loudness !== 'string') {
      errors.push(`"loudness" must be a string describing the loudness normalisation, e.g. "BS.1770 integrated -23 LUFS" (found ${describe(m.loudness)})`);
    } else if (m.loudness.trim() === '') {
      warnings.push('"loudness" is empty: describe how the stimuli were loudness-matched');
    }
    if (!Array.isArray(m.trials) || m.trials.length === 0) {
      errors.push(`"trials" must be a non-empty array (found ${describe(m.trials)})`);
      return { errors, warnings, manifest: null };
    }

    const out = { title: m.title, type, loudness: m.loudness, trials: [] };
    const names = new Map();
    m.trials.forEach((t, i) => {
      const at = `trials[${i}]`;
      if (!isPlainObject(t)) {
        errors.push(`${at} must be an object (found ${describe(t)})`);
        return;
      }
      if (!isNonEmptyString(t.name)) errors.push(`${at}.name must be a non-empty string (found ${describe(t.name)})`);
      else names.set(t.name, (names.get(t.name) || 0) + 1);
      if (!typeOk) return;

      if (type === 'abx') {
        unknownKeys(t, ABX_KEYS, `${at}: `);
        const okA = checkPath(t.a, `${at}.a`);
        const okB = checkPath(t.b, `${at}.b`);
        const r = t.repetitions;
        if (!(Number.isInteger(r) && r >= 1 && r <= MAX_REPETITIONS)) {
          errors.push(`${at}.repetitions must be an integer from 1 to ${MAX_REPETITIONS} (found ${describe(r)})`);
        } else if (binomialTailP(r, r) >= ALPHA) {
          warnings.push(`${at}.repetitions is ${r}: even ${r} correct answers out of ${r} give p = ${formatP(binomialTailP(r, r))}, which is not significant at 5 % (use 5 or more)`);
        }
        if (okA && okB && normalizeRelPath(t.a).path.toLowerCase() === normalizeRelPath(t.b).path.toLowerCase()) {
          warnings.push(`${at}: "a" and "b" are the same file, so this trial is a null control (expect about 50 % correct)`);
        }
        out.trials.push({ name: t.name, a: t.a, b: t.b, repetitions: r });
        return;
      }

      unknownKeys(t, MUSHRA_KEYS, `${at}: `);
      checkPath(t.reference, `${at}.reference`);
      if (!Array.isArray(t.stimuli) || t.stimuli.length === 0) {
        errors.push(`${at}.stimuli must be a non-empty array (found ${describe(t.stimuli)})`);
        return;
      }
      const ids = new Set();
      let anchors = 0;
      const stimuli = [];
      t.stimuli.forEach((s, j) => {
        const sat = `${at}.stimuli[${j}]`;
        if (!isPlainObject(s)) {
          errors.push(`${sat} must be an object (found ${describe(s)})`);
          return;
        }
        unknownKeys(s, STIMULUS_KEYS, `${sat}: `);
        if (!isNonEmptyString(s.id)) errors.push(`${sat}.id must be a non-empty string (found ${describe(s.id)})`);
        else if (s.id === HIDDEN_REFERENCE_ID) errors.push(`${sat}.id "${HIDDEN_REFERENCE_ID}" is reserved for the hidden reference that the app adds`);
        else if (ids.has(s.id)) errors.push(`${sat}.id "${s.id}" is used twice in this trial`);
        else ids.add(s.id);
        checkPath(s.file, `${sat}.file`);
        if (s.anchor !== undefined && typeof s.anchor !== 'boolean') errors.push(`${sat}.anchor must be true or false (found ${describe(s.anchor)})`);
        if (s.anchor === true) anchors++;
        stimuli.push({ id: s.id, file: s.file, anchor: s.anchor === true });
      });
      const signals = t.stimuli.length + 1;
      if (signals > MUSHRA_MAX_SIGNALS) {
        warnings.push(`${at}: ${signals} signals to grade (stimuli + hidden reference); ITU-R BS.1534-3 §5.3 recommends at most ${MUSHRA_MAX_SIGNALS}`);
      }
      if (signals > 9) warnings.push(`${at}: only stimuli 1-9 can be selected with the number keys; use the mouse for the others`);
      if (anchors === 0) {
        warnings.push(`${at}: no stimulus has "anchor": true; ITU-R BS.1534-3 §5.1 asks for hidden anchors (3.5 kHz and 7 kHz low-pass versions of the reference)`);
      }
      out.trials.push({ name: t.name, reference: t.reference, stimuli });
    });
    for (const [name, count] of names) {
      if (count > 1) warnings.push(`the trial name "${name}" is used ${count} times; unique names make the results easier to read`);
    }
    return { errors, warnings, manifest: errors.length ? null : out };
  }

  /* ---- WAV headers ---- */

  function fourCC(dv, off) {
    return String.fromCharCode(dv.getUint8(off), dv.getUint8(off + 1), dv.getUint8(off + 2), dv.getUint8(off + 3));
  }

  /**
   * Reads the format of a RIFF/WAVE file from (a prefix of) its bytes. `fileSize` is the size of the whole file;
   * when the prefix is too short the result is { incomplete: true }. Otherwise { error } or
   * { sampleRate, channels, bitsPerSample, codec, frames, duration, dataOffset, dataSize, warnings }.
   */
  function parseWavHeader(buffer, fileSize) {
    const dv = new DataView(buffer);
    const len = dv.byteLength;
    const total = typeof fileSize === 'number' && fileSize >= len ? fileSize : len;
    const partial = total > len;
    if (len < 12) return partial ? { incomplete: true } : { error: 'the file is too short to be a WAV file' };
    const riff = fourCC(dv, 0);
    if (riff === 'RF64' || riff === 'BW64') return { error: `${riff} WAV files are not supported; export a standard RIFF WAV (smaller than 4 GB)` };
    if (riff === 'RIFX') return { error: 'big-endian RIFX WAV files are not supported' };
    if (riff !== 'RIFF' || fourCC(dv, 8) !== 'WAVE') return { error: 'not a WAV file (no RIFF/WAVE header)' };

    let off = 12;
    let fmt = null;
    while (off + 8 <= len) {
      const id = fourCC(dv, off);
      const size = dv.getUint32(off + 4, true);
      const body = off + 8;
      if (id === 'fmt ') {
        if (size < 16) return { error: `invalid 'fmt ' chunk (${size} bytes)` };
        const need = Math.min(size, 40);
        if (body + need > len) return partial ? { incomplete: true } : { error: "truncated 'fmt ' chunk" };
        fmt = {
          tag: dv.getUint16(body, true),
          channels: dv.getUint16(body + 2, true),
          sampleRate: dv.getUint32(body + 4, true),
          blockAlign: dv.getUint16(body + 12, true),
          bits: dv.getUint16(body + 14, true),
          subTag: null,
        };
        if (fmt.tag === 0xfffe) {
          if (size < 40) return { error: 'WAVE_FORMAT_EXTENSIBLE header is too short' };
          fmt.subTag = dv.getUint16(body + 24, true);
        }
      } else if (id === 'data') {
        if (!fmt) return { error: "the 'data' chunk comes before the 'fmt ' chunk" };
        return describeWavFormat(fmt, body, size, total);
      }
      off = body + size + (size & 1);
    }
    if (partial) return { incomplete: true };
    return { error: fmt ? "no 'data' chunk" : "no 'fmt ' chunk" };
  }

  function describeWavFormat(fmt, dataOffset, chunkSize, total) {
    const warnings = [];
    const tag = fmt.tag === 0xfffe ? fmt.subTag : fmt.tag;
    let codec;
    if (tag === 1) codec = 'pcm';
    else if (tag === 3) codec = 'float';
    else return { error: `unsupported WAV encoding (format tag 0x${tag.toString(16).padStart(4, '0')}); use PCM or 32-bit float` };
    if (fmt.channels < 1) return { error: 'the WAV file declares 0 channels' };
    if (fmt.sampleRate < 3000 || fmt.sampleRate > 768000) return { error: `sample rate ${fmt.sampleRate} Hz is outside the range of the Web Audio API (3000-768000 Hz)` };
    const validBits = codec === 'pcm' ? [8, 16, 24, 32] : [32, 64];
    if (!validBits.includes(fmt.bits)) return { error: `${fmt.bits}-bit ${codec === 'pcm' ? 'PCM' : 'float'} WAV is not supported` };
    const expectedAlign = fmt.channels * (fmt.bits / 8);
    if (fmt.blockAlign !== expectedAlign) return { error: `inconsistent WAV header (block align ${fmt.blockAlign}, expected ${expectedAlign})` };
    if (!((codec === 'pcm' && (fmt.bits === 16 || fmt.bits === 24)) || (codec === 'float' && fmt.bits === 32))) {
      warnings.push(`${fmt.bits}-bit ${codec === 'pcm' ? 'PCM' : 'float'} may not decode in every browser; 16/24-bit PCM or 32-bit float are safest`);
    }
    const available = Math.max(0, total - dataOffset);
    let dataSize = chunkSize;
    if (chunkSize === 0 || chunkSize === 0xffffffff) {
      dataSize = available;
    } else if (chunkSize > available) {
      warnings.push('the data chunk is longer than the file (truncated file?)');
      dataSize = available;
    }
    const frames = Math.floor(dataSize / fmt.blockAlign);
    if (frames <= 0) return { error: 'the WAV file contains no audio' };
    return {
      sampleRate: fmt.sampleRate,
      channels: fmt.channels,
      bitsPerSample: fmt.bits,
      codec,
      frames,
      duration: frames / fmt.sampleRate,
      dataOffset,
      dataSize,
      warnings,
    };
  }

  /** Reads the header of a File/Blob: a prefix first, more of the file only when needed. */
  async function readWavHeader(blob) {
    const size = blob.size;
    let len = Math.min(size, 256 * 1024);
    try {
      for (;;) {
        const h = parseWavHeader(await blob.slice(0, len).arrayBuffer(), size);
        if (!h.incomplete) return h;
        if (len >= size) return { error: 'incomplete WAV header' };
        len = Math.min(size, len * 8);
      }
    } catch (e) {
      return { error: `the file cannot be read (${errorText(e)})` };
    }
  }

  /**
   * Checks the headers of every trial: unreadable files are errors; different sample rates, channel counts or
   * lengths within a trial are warnings. Returns per-trial { sampleRate, channels, duration } (null if unknown).
   */
  function checkTrialAudio(manifest, resolved, headers) {
    const errors = [];
    const warnings = [];
    const reported = new Set();
    const trials = resolved.trials.map((rt, i) => {
      const name = manifest.trials[i].name;
      const found = [];
      for (const f of rt.files) {
        const h = headers.get(f.path);
        if (!h) continue;
        if (h.error) {
          if (!reported.has(f.path)) errors.push(`${f.path}: ${h.error}`);
          reported.add(f.path);
          continue;
        }
        if (!reported.has(f.path)) for (const w of h.warnings || []) warnings.push(`${f.path}: ${w}`);
        reported.add(f.path);
        found.push(h);
      }
      if (found.length === 0 || found.length !== rt.expected) return null;
      const rates = [...new Set(found.map((h) => h.sampleRate))];
      const channels = [...new Set(found.map((h) => h.channels))];
      const durations = found.map((h) => h.duration);
      const minDur = Math.min(...durations);
      const maxDur = Math.max(...durations);
      if (rates.length > 1) {
        warnings.push(`trial "${name}": the files have different sample rates (${rates.join(', ')} Hz); the browser resamples them, which can itself be audible`);
      }
      if (channels.length > 1) warnings.push(`trial "${name}": the files have different channel counts (${channels.join(', ')})`);
      const framesDiffer = rates.length === 1 ? new Set(found.map((h) => h.frames)).size > 1 : maxDur - minDur > 0.001;
      if (framesDiffer) {
        warnings.push(`trial "${name}": the files differ in length by ${((maxDur - minDur) * 1000).toFixed(1)} ms; playback stops at the end of the shortest one (${minDur.toFixed(3)} s)`);
      }
      if (manifest.type === 'mushra' && maxDur > MUSHRA_MAX_SECONDS + 1e-6) {
        warnings.push(`trial "${name}": ${maxDur.toFixed(1)} s long; ITU-R BS.1534-3 §5.1 recommends excerpts of about 10 s, at most ${MUSHRA_MAX_SECONDS} s`);
      }
      return { sampleRate: found[0].sampleRate, channels: Math.max(...channels), duration: minDur };
    });
    return { errors, warnings, trials };
  }

  /* ---- loudness ---- */

  /** RMS over all channels and samples. */
  function rmsOfChannels(channels) {
    let sum = 0;
    let count = 0;
    for (const ch of channels) {
      for (let i = 0; i < ch.length; i++) {
        const v = ch[i];
        sum += v * v;
      }
      count += ch.length;
    }
    return count ? Math.sqrt(sum / count) : 0;
  }

  function toDb(x) { return x > 0 ? 20 * Math.log10(x) : -Infinity; }

  /**
   * Compares stimulus RMS levels (dBFS) with the reference. A stimulus differing by more than `toleranceDb`, or a
   * silent file, sets `warning`.
   */
  function loudnessCheck(referenceDb, items, toleranceDb) {
    const tol = toleranceDb === undefined ? LOUDNESS_TOLERANCE_DB : toleranceDb;
    let maxAbs = 0;
    const offenders = [];
    const rows = items.map((it) => {
      const diff = Number.isFinite(it.rmsDb) && Number.isFinite(referenceDb) ? it.rmsDb - referenceDb : null;
      if (diff === null) offenders.push(it.key);
      else {
        maxAbs = Math.max(maxAbs, Math.abs(diff));
        if (Math.abs(diff) > tol) offenders.push(it.key);
      }
      return { key: it.key, rms_dbfs: round(it.rmsDb, 3), diff_db: round(diff, 3) };
    });
    if (!Number.isFinite(referenceDb)) for (const it of items) if (!offenders.includes(it.key)) offenders.push(it.key);
    return {
      method: 'RMS over all channels and samples',
      tolerance_db: tol,
      reference_rms_dbfs: round(referenceDb, 3),
      items: rows,
      max_abs_diff_db: round(maxAbs, 3),
      offenders,
      warning: offenders.length > 0,
    };
  }

  /** Min/max per bin over all channels, for the waveform overview: [min0, max0, min1, max1, ...]. */
  function computePeaks(channels, frames, bins) {
    const out = new Float32Array(bins * 2);
    for (let b = 0; b < bins; b++) {
      const s = Math.floor((b * frames) / bins);
      const e = Math.max(s + 1, Math.floor(((b + 1) * frames) / bins));
      let lo = 0;
      let hi = 0;
      for (const ch of channels) {
        const end = Math.min(e, ch.length);
        for (let i = s; i < end; i++) {
          const v = ch[i];
          if (v < lo) lo = v;
          else if (v > hi) hi = v;
        }
      }
      out[2 * b] = lo;
      out[2 * b + 1] = hi;
    }
    return out;
  }

  /* ---- randomness (crypto.getRandomValues only) ---- */

  function cryptoSource() {
    const c = typeof globalThis !== 'undefined' ? globalThis.crypto : undefined;
    if (!c || typeof c.getRandomValues !== 'function') throw new Error('crypto.getRandomValues is not available in this browser');
    return c;
  }

  function randomUint32() { return cryptoSource().getRandomValues(new Uint32Array(1))[0]; }

  /** Uniform integer in [0, n), without modulo bias (rejection sampling). */
  function randomInt(n) {
    if (!Number.isInteger(n) || n <= 0 || n > 0x100000000) throw new RangeError(`randomInt: invalid range ${n}`);
    const limit = Math.floor(0x100000000 / n) * n;
    let r;
    do { r = randomUint32(); } while (r >= limit);
    return r % n;
  }

  /** Fisher-Yates shuffle into a new array. */
  function shuffle(items) {
    const a = items.slice();
    for (let i = a.length - 1; i > 0; i--) {
      const j = randomInt(i + 1);
      const t = a[i];
      a[i] = a[j];
      a[j] = t;
    }
    return a;
  }

  function randomAorB() { return randomInt(2) === 0 ? 'A' : 'B'; }

  /* ---- statistics ---- */

  const LANCZOS = [
    0.99999999999980993, 676.5203681218851, -1259.1392167224028, 771.32342877765313, -176.61502916214059,
    12.507343278686905, -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7,
  ];

  /** ln Γ(x) (Lanczos, g = 7). */
  function lgamma(x) {
    if (x < 0.5) return Math.log(Math.PI / Math.abs(Math.sin(Math.PI * x))) - lgamma(1 - x);
    x -= 1;
    let a = LANCZOS[0];
    const t = x + 7.5;
    for (let i = 1; i < 9; i++) a += LANCZOS[i] / (x + i);
    return 0.5 * Math.log(2 * Math.PI) + (x + 0.5) * Math.log(t) - t + Math.log(a);
  }

  /** Continued fraction of the incomplete beta function (modified Lentz). */
  function betaContinuedFraction(a, b, x) {
    const FPMIN = 1e-300;
    const qab = a + b;
    const qap = a + 1;
    const qam = a - 1;
    let c = 1;
    let d = 1 - (qab * x) / qap;
    if (Math.abs(d) < FPMIN) d = FPMIN;
    d = 1 / d;
    let h = d;
    for (let m = 1; m <= 1000; m++) {
      const m2 = 2 * m;
      let aa = (m * (b - m) * x) / ((qam + m2) * (a + m2));
      d = 1 + aa * d;
      if (Math.abs(d) < FPMIN) d = FPMIN;
      c = 1 + aa / c;
      if (Math.abs(c) < FPMIN) c = FPMIN;
      d = 1 / d;
      h *= d * c;
      aa = (-(a + m) * (qab + m) * x) / ((a + m2) * (qap + m2));
      d = 1 + aa * d;
      if (Math.abs(d) < FPMIN) d = FPMIN;
      c = 1 + aa / c;
      if (Math.abs(c) < FPMIN) c = FPMIN;
      d = 1 / d;
      const del = d * c;
      h *= del;
      if (Math.abs(del - 1) < 1e-15) break;
    }
    return h;
  }

  /** Regularised incomplete beta function I_x(a, b). */
  function regularizedBeta(x, a, b) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    const front = Math.exp(lgamma(a + b) - lgamma(a) - lgamma(b) + a * Math.log(x) + b * Math.log(1 - x));
    if (x < (a + 1) / (a + b + 2)) return (front * betaContinuedFraction(a, b, x)) / a;
    return 1 - (front * betaContinuedFraction(b, a, 1 - x)) / b;
  }

  /** CDF of Student's t distribution with `df` degrees of freedom. */
  function studentTCdf(t, df) {
    if (Number.isNaN(t) || !(df > 0)) return NaN;
    if (!Number.isFinite(t)) return t > 0 ? 1 : 0;
    const tail = 0.5 * regularizedBeta(df / (df + t * t), df / 2, 0.5);
    return t >= 0 ? 1 - tail : tail;
  }

  /**
   * Quantile of Student's t distribution: closed forms for 1 and 2 degrees of freedom, bisection on the CDF
   * otherwise (df above 1000 is treated as 1000, which changes t(0.975) by less than 0.2 %).
   */
  function studentTQuantile(p, df) {
    if (!(p >= 0 && p <= 1) || !(df > 0)) return NaN;
    if (p === 0) return -Infinity;
    if (p === 1) return Infinity;
    if (p === 0.5) return 0;
    if (p < 0.5) return -studentTQuantile(1 - p, df);
    if (df === 1) return Math.tan(Math.PI * (p - 0.5));
    if (df === 2) return (2 * p - 1) / Math.sqrt(2 * p * (1 - p));
    const v = Math.min(df, 1000);
    let lo = 0;
    let hi = 2;
    while (studentTCdf(hi, v) < p && hi < 1e8) hi *= 2;
    for (let i = 0; i < 200 && hi - lo > 1e-12 * hi; i++) {
      const mid = 0.5 * (lo + hi);
      if (studentTCdf(mid, v) < p) lo = mid;
      else hi = mid;
    }
    return 0.5 * (lo + hi);
  }

  /** One-sided exact binomial test: P(K >= k | n, 0.5). */
  function binomialTailP(k, n) {
    if (!Number.isInteger(n) || n < 0 || !Number.isInteger(k)) return NaN;
    if (k <= 0) return 1;
    if (k > n) return 0;
    const logFact = new Float64Array(n + 1);
    for (let i = 2; i <= n; i++) logFact[i] = logFact[i - 1] + Math.log(i);
    const logs = [];
    let maxLog = -Infinity;
    for (let i = k; i <= n; i++) {
      const l = logFact[n] - logFact[i] - logFact[n - i] - n * Math.LN2;
      logs.push(l);
      if (l > maxLog) maxLog = l;
    }
    let sum = 0;
    for (const l of logs) sum += Math.exp(l - maxLog);
    return Math.min(1, Math.exp(maxLog) * sum);
  }

  /** Smallest number of correct answers out of n with p < alpha, or null if none. */
  function minCorrectForSignificance(n, alpha) {
    const a = alpha === undefined ? ALPHA : alpha;
    for (let k = 0; k <= n; k++) if (binomialTailP(k, n) < a) return k;
    return null;
  }

  /** Mean, sample standard deviation and t-based confidence interval (n - 1 degrees of freedom). */
  function meanConfidenceInterval(values, level) {
    const conf = level === undefined ? 0.95 : level;
    const n = values.length;
    if (n === 0) return { n: 0, mean: null, sd: null, sem: null, t: null, half: null, low: null, high: null };
    const mean = values.reduce((s, x) => s + x, 0) / n;
    if (n < 2) return { n, mean, sd: null, sem: null, t: null, half: null, low: null, high: null };
    const variance = values.reduce((s, x) => s + (x - mean) * (x - mean), 0) / (n - 1);
    const sd = Math.sqrt(variance);
    const sem = sd / Math.sqrt(n);
    const t = studentTQuantile(1 - (1 - conf) / 2, n - 1);
    const half = t * sem;
    return { n, mean, sd, sem, t, half, low: mean - half, high: mean + half };
  }

  /* ---- summaries ---- */

  function abxTrialStats(answers) {
    const n = answers.length;
    const k = answers.filter((a) => a.correct).length;
    const p = binomialTailP(k, n);
    return {
      correct: k,
      rounds: n,
      p_value: n > 0 ? p : null,
      significant_5pct: n > 0 && p < ALPHA,
      min_correct_for_5pct: n > 0 ? minCorrectForSignificance(n, ALPHA) : null,
    };
  }

  function summarizeAbx(records) {
    const done = records.filter((r) => !r.skipped);
    return {
      test: 'one-sided exact binomial test; H0: the listener guesses, P(correct) = 0.5; p = P(K >= k | n, 0.5)',
      alpha: ALPHA,
      trials: done.map((r) => ({
        name: r.name,
        manifest_index: r.manifest_index,
        position: r.position,
        complete: r.complete,
        correct: r.correct,
        rounds: r.rounds,
        repetitions: r.repetitions,
        p_value: r.p_value,
        significant_5pct: r.significant_5pct,
        min_correct_for_5pct: r.min_correct_for_5pct,
        loudness_warning: !!(r.loudness && r.loudness.warning),
      })),
      skipped: records.filter((r) => r.skipped).map((r) => r.name),
    };
  }

  /**
   * ITU-R BS.1534-3 §4.1.2: the assessor is flagged when the hidden reference is rated below 90 in more than 15 % of
   * the trials. The mid-range-anchor criterion is reported for information (the manifest does not say which anchor
   * is the mid-range one, so the highest-rated anchor of each trial is used).
   */
  function mushraPostScreening(records) {
    let items = 0;
    let below = 0;
    let anchorItems = 0;
    let anchorAbove = 0;
    for (const r of records) {
      const ref = r.conditions.find((c) => c.hidden_reference);
      if (ref && typeof ref.rating === 'number') {
        items++;
        if (ref.rating < POST_SCREEN_SCORE) below++;
      }
      const anchors = r.conditions.filter((c) => c.anchor && typeof c.rating === 'number');
      if (anchors.length) {
        anchorItems++;
        if (Math.max(...anchors.map((c) => c.rating)) > POST_SCREEN_SCORE) anchorAbove++;
      }
    }
    const fraction = items ? below / items : 0;
    const anchorFraction = anchorItems ? anchorAbove / anchorItems : 0;
    return {
      rule: 'ITU-R BS.1534-3 §4.1.2: exclude the assessor if the hidden reference is rated below 90 for more than 15 % of the test items',
      hidden_reference_below_90: below,
      items,
      fraction,
      threshold_fraction: POST_SCREEN_FRACTION,
      flagged: items > 0 && fraction > POST_SCREEN_FRACTION,
      anchor_check: {
        rule: 'ITU-R BS.1534-3 §4.1.2 (mid-range anchor rated above 90 for more than 15 % of the test items); informative only, using the highest-rated anchor of each trial',
        anchor_above_90: anchorAbove,
        items: anchorItems,
        fraction: anchorFraction,
        flagged: anchorItems > 0 && anchorFraction > POST_SCREEN_FRACTION,
      },
    };
  }

  function summarizeMushra(records) {
    const done = records.filter((r) => !r.skipped && r.complete);
    const groups = new Map();
    for (const r of done) {
      for (const c of r.conditions) {
        let g = groups.get(c.id);
        if (!g) {
          g = { id: c.id, hidden_reference: !!c.hidden_reference, anchor: false, values: [] };
          groups.set(c.id, g);
        }
        if (c.anchor) g.anchor = true;
        if (typeof c.rating === 'number') g.values.push(c.rating);
      }
    }
    const stimuli = [...groups.values()].map((g) => {
      const ci = meanConfidenceInterval(g.values, 0.95);
      return {
        id: g.id,
        hidden_reference: g.hidden_reference,
        anchor: g.anchor,
        n: ci.n,
        mean: ci.mean,
        sd: ci.sd,
        ci95_low: ci.low,
        ci95_high: ci.high,
        ci95_half_width: ci.half,
        t_quantile: ci.t,
        ratings: g.values,
      };
    });
    return {
      ci_method: 'mean ± t(0.975, n - 1) · s / √n over the trials of this session (one listener); no CI when n < 2',
      stimuli,
      post_screening: mushraPostScreening(done),
      incomplete_trials: records.filter((r) => !r.skipped && !r.complete).map((r) => r.name),
      skipped: records.filter((r) => r.skipped).map((r) => r.name),
    };
  }

  /** The complete results document (see README.md). */
  function buildResultsDocument(session, env) {
    const m = session.manifest;
    const start = session.startIso ? Date.parse(session.startIso) : NaN;
    const end = session.endIso ? Date.parse(session.endIso) : NaN;
    return {
      format: RESULTS_FORMAT,
      format_version: RESULTS_FORMAT_VERSION,
      app: { name: 'ZYGOTE EQ listening test', version: APP_VERSION },
      test: { title: m.title, type: m.type, loudness: m.loudness, manifest: session.manifestPath, trials_in_manifest: m.trials.length },
      listener: session.listener,
      session: {
        start: session.startIso,
        end: session.endIso,
        duration_s: Number.isFinite(start) && Number.isFinite(end) ? round((end - start) / 1000, 1) : null,
        timezone_offset_minutes: env && Number.isFinite(env.timezoneOffsetMinutes) ? env.timezoneOffsetMinutes : null,
        completed: !session.endedEarly,
        ended_early: !!session.endedEarly,
      },
      environment: (env && env.environment) || null,
      randomisation: {
        source: 'crypto.getRandomValues (rejection sampling, Fisher-Yates shuffle)',
        trial_order_randomised: !!session.randomOrder,
        trial_order: session.order.map((idx, pos) => ({ position: pos + 1, manifest_index: idx, name: m.trials[idx].name })),
      },
      trials: session.records,
      summary: m.type === 'abx' ? summarizeAbx(session.records) : summarizeMushra(session.records),
    };
  }

  /* ---- formatting ---- */

  function formatP(p) {
    if (!Number.isFinite(p)) return '-';
    if (p >= 0.0001) return p.toFixed(4);
    return p.toExponential(2);
  }

  function formatClock(seconds) {
    const cs = Math.max(0, Math.round((Number.isFinite(seconds) ? seconds : 0) * 100));
    const m = Math.floor(cs / 6000);
    const s = Math.floor((cs % 6000) / 100);
    return `${m}:${String(s).padStart(2, '0')}.${String(cs % 100).padStart(2, '0')}`;
  }

  function formatDb(x, digits) {
    if (!Number.isFinite(x)) return '-';
    const d = digits === undefined ? 2 : digits;
    return (x >= 0 ? '+' : '') + x.toFixed(d);
  }

  function slugify(s) {
    const t = String(s).normalize('NFKD').replace(/[^\w.-]+/g, '_').replace(/^_+|_+$/g, '');
    return (t || 'listener').slice(0, 40);
  }

  function localStamp(date) {
    const p = (n) => String(n).padStart(2, '0');
    return `${date.getFullYear()}${p(date.getMonth() + 1)}${p(date.getDate())}-${p(date.getHours())}${p(date.getMinutes())}${p(date.getSeconds())}`;
  }

  /* ========================================= 3. Browser user interface ========================================= */

  function rampValueAt(r, t) {
    if (t <= r.t0) return r.v0;
    if (t >= r.t1) return r.v1;
    return r.v0 + ((r.v1 - r.v0) * (t - r.t0)) / (r.t1 - r.t0);
  }

  function scheduleRamp(param, from, to, at, duration) {
    if (typeof param.cancelAndHoldAtTime === 'function') param.cancelAndHoldAtTime(at);
    else param.cancelScheduledValues(at);
    param.setValueAtTime(from, at);
    param.linearRampToValueAtTime(to, at + duration);
  }

  /**
   * Synchronous multi-stimulus player. Every buffer gets its own AudioBufferSourceNode and gain; all sources of a
   * playback group start at the same context time, so they stay sample-aligned and a switch only moves gains (5 ms
   * linear crossfade). Seeking, a loop toggle or a region change starts a new group with a 5 ms crossfade.
   */
  class Player {
    constructor(ctx, buffers, duration, onchange) {
      this.ctx = ctx;
      this.buffers = buffers.slice();
      this.duration = duration;
      this.onchange = onchange || (() => {});
      this.active = 0;
      this.loop = false;
      this.rs = 0;
      this.re = duration;
      this.pos = 0;
      this.group = null;
      this.out = ctx.createGain();
      this.out.connect(ctx.destination);
    }

    get playing() { return this.group !== null; }

    position(t) {
      const g = this.group;
      if (!g) return this.pos;
      const now = t === undefined ? this.ctx.currentTime : t;
      let p = g.offset + Math.max(0, now - g.when);
      if (g.loop) {
        const len = g.re - g.rs;
        if (p >= g.re && len > 0) p = g.rs + ((p - g.rs) % len);
      } else if (p > g.re) {
        p = g.re;
      }
      return p;
    }

    /** Position of what is heard now (the output latency is subtracted). */
    displayPosition() {
      const c = this.ctx;
      const latency = (c.outputLatency || 0) + (c.baseLatency || 0);
      return this.position(c.currentTime - latency);
    }

    play() {
      if (this.group) return;
      if (this.ctx.state === 'suspended') this.ctx.resume().catch(() => {});
      let off = this.pos;
      if (!(off >= this.rs && off < this.re - 1e-3)) off = this.rs;
      this._start(off, this.ctx.currentTime + START_LEAD_S);
      this.onchange();
    }

    /** Stops and rewinds to the start of the region. */
    stop() {
      const g = this.group;
      this.pos = this.rs;
      if (!g) return;
      this.group = null;
      this._release(g, this.ctx.currentTime + SWITCH_LEAD_S);
      this.onchange();
    }

    toggle() {
      if (this.group) this.stop();
      else this.play();
    }

    select(i) {
      if (i === this.active || i < 0 || i >= this.buffers.length) return;
      this.active = i;
      const g = this.group;
      if (!g) return;
      const at = this.ctx.currentTime + SWITCH_LEAD_S;
      g.voices.forEach((v, j) => {
        const target = j === i ? 1 : 0;
        const from = rampValueAt(v.ramp, at);
        if (from === target && v.ramp.t1 <= at) return;
        scheduleRamp(v.gain.gain, from, target, at, FADE_S);
        v.ramp = { v0: from, v1: target, t0: at, t1: at + FADE_S };
      });
    }

    seek(p) {
      const q = this._clampToRegion(p);
      if (!this.group) {
        this.pos = q;
        return;
      }
      this._restart(this.ctx.currentTime + START_LEAD_S, q);
    }

    setLoop(on) {
      const want = !!on;
      if (want === this.loop) return;
      if (!this.group) {
        this.loop = want;
        return;
      }
      const at = this.ctx.currentTime + START_LEAD_S;
      const p = this.position(at);
      this.loop = want;
      this._restart(at, this._clampToRegion(p));
    }

    setRegion(a, b) {
      this.rs = a;
      this.re = b;
      if (!this.group) {
        if (!(this.pos >= a && this.pos < b)) this.pos = a;
        return;
      }
      const at = this.ctx.currentTime + START_LEAD_S;
      const p = this.position(at);
      this._restart(at, p >= a && p < b - 1e-3 ? p : a);
    }

    setBuffer(i, buffer) {
      this.buffers[i] = buffer;
      if (this.group) {
        const at = this.ctx.currentTime + START_LEAD_S;
        this._restart(at, this.position(at));
      }
    }

    dispose() {
      const g = this.group;
      this.group = null;
      if (g) this._release(g, this.ctx.currentTime);
      const out = this.out;
      setTimeout(() => {
        try { out.disconnect(); } catch (e) { /* already disconnected */ }
      }, 100);
    }

    _clampToRegion(p) {
      if (!(p >= this.rs) || p >= this.re - 1e-3) return this.rs;
      return p;
    }

    _restart(at, p) {
      const old = this.group;
      this.group = null;
      if (old) this._release(old, at);
      this._start(p, at);
    }

    _start(offset, when) {
      const ctx = this.ctx;
      const bus = ctx.createGain();
      bus.gain.value = 0;
      bus.gain.setValueAtTime(0, when);
      bus.gain.linearRampToValueAtTime(1, when + FADE_S);
      bus.connect(this.out);
      const loop = this.loop;
      const rs = this.rs;
      const re = this.re;
      const voices = this.buffers.map((buffer, i) => {
        const src = ctx.createBufferSource();
        src.buffer = buffer;
        const gain = ctx.createGain();
        const v = i === this.active ? 1 : 0;
        gain.gain.value = v;
        src.connect(gain);
        gain.connect(bus);
        if (loop) {
          src.loop = true;
          src.loopStart = rs;
          src.loopEnd = re;
          src.start(when, offset);
        } else {
          src.start(when, offset, Math.max(0, re - offset));
        }
        return { src, gain, ramp: { v0: v, v1: v, t0: 0, t1: 0 } };
      });
      const group = { bus, voices, when, offset, loop, rs, re };
      if (!loop && voices.length) {
        voices[0].src.onended = () => {
          if (this.group === group) this._ended();
        };
      }
      this.group = group;
    }

    _ended() {
      const g = this.group;
      this.group = null;
      this.pos = this.rs;
      if (g) this._release(g, this.ctx.currentTime);
      this.onchange();
    }

    _release(g, at) {
      const busValue = clamp((at - g.when) / FADE_S, 0, 1);
      scheduleRamp(g.bus.gain, busValue, 0, at, FADE_S);
      for (const v of g.voices) {
        v.src.onended = null;
        try { v.src.stop(at + FADE_S + 0.002); } catch (e) { /* already stopped */ }
      }
      const delayMs = Math.max(0, at - this.ctx.currentTime + FADE_S + 0.05) * 1000;
      setTimeout(() => {
        try { g.bus.disconnect(); } catch (e) { /* already disconnected */ }
      }, delayMs);
    }
  }

  function startApp() {
    const doc = document;
    const $ = (id) => doc.getElementById(id);

    const ui = {
      screen: 'setup',
      load: null,
      selectToken: 0,
      loadToken: 0,
      session: null,
      trial: null,
      ctx: null,
      ctxRequestedRate: 0,
      raf: 0,
    };

    /* ---- DOM helpers ---- */

    function h(tag, props, ...children) {
      const el = doc.createElement(tag);
      if (props) {
        for (const [k, v] of Object.entries(props)) {
          if (v === null || v === undefined || v === false) continue;
          if (k === 'class') el.className = v;
          else if (k === 'text') el.textContent = v;
          else if (k === 'style' && typeof v === 'object') {
            for (const [prop, val] of Object.entries(v)) {
              if (prop.startsWith('--')) el.style.setProperty(prop, val);
              else el.style[prop] = val;
            }
          } else if (k.startsWith('on') && typeof v === 'function') el.addEventListener(k.slice(2), v);
          else if (typeof v !== 'string' && k in el) el[k] = v;
          else el.setAttribute(k, v === true ? '' : String(v));
        }
      }
      for (const c of children.flat(Infinity)) {
        if (c === null || c === undefined || c === false) continue;
        el.append(c instanceof Node ? c : String(c));
      }
      return el;
    }

    const kbd = (text) => h('kbd', { 'aria-hidden': 'true' }, text);

    function announce(text) {
      const el = $('sr-live');
      if (!el) return;
      el.textContent = '';
      setTimeout(() => { el.textContent = text; }, 30);
    }

    function showBusy(text) {
      $('busy-text').textContent = text;
      $('busy').hidden = false;
    }

    function hideBusy() { $('busy').hidden = true; }

    function showScreen(name) {
      for (const id of ['setup', 'test', 'results']) $(`screen-${id}`).hidden = id !== name;
      ui.screen = name;
      window.scrollTo(0, 0);
      renderTopInfo();
    }

    function renderTopInfo() {
      const box = $('topinfo');
      box.replaceChildren();
      const s = ui.session;
      if (!s || ui.screen === 'setup') return;
      const t = new Date(s.startIso);
      box.append(
        h('span', null, 'Listener ', h('strong', null, s.listener)),
        h('span', null, `Started ${String(t.getHours()).padStart(2, '0')}:${String(t.getMinutes()).padStart(2, '0')}`),
      );
    }

    function messageList(kind, title, items) {
      const shown = items.slice(0, 60);
      return h('div', { class: `msg msg-${kind}`, role: kind === 'error' ? 'alert' : null },
        h('div', { class: 'msg-title' }, `${title} (${items.length})`),
        h('ul', null, shown.map((m) => h('li', null, m))),
        items.length > shown.length ? h('p', { class: 'hint' }, `... and ${items.length - shown.length} more`) : null);
    }

    /* ---- audio context ---- */

    function ensureAudioContext(sampleRate) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) throw new Error('this browser has no Web Audio API');
      if (ui.ctx && ui.ctx.state !== 'closed' && (!sampleRate || ui.ctxRequestedRate === sampleRate)) return ui.ctx;
      if (ui.ctx && ui.ctx.state !== 'closed') ui.ctx.close().catch(() => {});
      let ctx = null;
      if (sampleRate) {
        try { ctx = new AC({ sampleRate, latencyHint: 'interactive' }); } catch (e) { ctx = null; }
      }
      if (!ctx) ctx = new AC({ latencyHint: 'interactive' });
      ui.ctx = ctx;
      ui.ctxRequestedRate = sampleRate || 0;
      return ctx;
    }

    function decodeAudio(ctx, arrayBuffer) {
      return new Promise((resolve, reject) => {
        let settled = false;
        const ok = (b) => { if (!settled) { settled = true; resolve(b); } };
        const ko = (e) => { if (!settled) { settled = true; reject(e || new Error('decoding failed')); } };
        try {
          const p = ctx.decodeAudioData(arrayBuffer, ok, ko);
          if (p && typeof p.then === 'function') p.then(ok, ko);
        } catch (e) {
          ko(e);
        }
      });
    }

    /** Decodes every distinct file of a trial; Map path -> AudioBuffer. */
    async function decodeTrialFiles(ctx, files) {
      const unique = new Map();
      for (const f of files) if (!unique.has(f.path)) unique.set(f.path, f.entry);
      const out = new Map();
      await Promise.all([...unique].map(async ([path, entry]) => {
        let data;
        try { data = await entry.file.arrayBuffer(); } catch (e) { throw new Error(`${path}: the file cannot be read (${errorText(e)})`); }
        try { out.set(path, await decodeAudio(ctx, data)); } catch (e) { throw new Error(`${path}: the browser cannot decode this file (${errorText(e)})`); }
      }));
      return out;
    }

    function bufferChannels(buffer) {
      const chs = [];
      for (let c = 0; c < buffer.numberOfChannels; c++) chs.push(buffer.getChannelData(c));
      return chs;
    }

    /* ---- waveform overview ---- */

    class WaveView {
      constructor(canvas, handlers) {
        this.canvas = canvas;
        this.handlers = handlers;
        this.layer = doc.createElement('canvas');
        this.peaks = null;
        this.peakMax = 1;
        this.duration = 1;
        this.rs = 0;
        this.re = 1;
        this.loop = false;
        this.playhead = 0;
        this.drag = null;
        this.dirty = true;
        this.cssW = 1;
        this.cssH = 1;
        canvas.addEventListener('pointerdown', (e) => this._down(e));
        canvas.addEventListener('pointermove', (e) => this._move(e));
        canvas.addEventListener('pointerup', (e) => this._up(e));
        canvas.addEventListener('pointercancel', () => { this.drag = null; this.draw(); });
        canvas.addEventListener('dblclick', () => this.handlers.onRegion(0, this.duration));
        this.observer = typeof ResizeObserver === 'function' ? new ResizeObserver(() => this.resize()) : null;
        if (this.observer) this.observer.observe(canvas);
        else window.addEventListener('resize', () => this.resize());
        this.resize();
      }

      setData(peaks, duration) {
        this.peaks = peaks;
        this.duration = Math.max(duration, 1e-6);
        let m = 0;
        for (let i = 0; i < peaks.length; i++) m = Math.max(m, Math.abs(peaks[i]));
        this.peakMax = m > 0 ? m : 1;
        this.rs = 0;
        this.re = duration;
        this.dirty = true;
        this.draw();
      }

      setRegion(a, b) { this.rs = a; this.re = b; this.dirty = true; this.draw(); }

      setLoop(on) { this.loop = on; this.dirty = true; this.draw(); }

      setPlayhead(p) {
        if (Math.abs(p - this.playhead) < 1e-4 && !this.dirty) return;
        this.playhead = p;
        this.draw();
      }

      resize() {
        const dpr = window.devicePixelRatio || 1;
        this.cssW = Math.max(1, this.canvas.clientWidth);
        this.cssH = Math.max(1, this.canvas.clientHeight);
        const w = Math.round(this.cssW * dpr);
        const hh = Math.round(this.cssH * dpr);
        if (this.canvas.width !== w || this.canvas.height !== hh) {
          this.canvas.width = w;
          this.canvas.height = hh;
          this.layer.width = w;
          this.layer.height = hh;
        }
        this.dpr = dpr;
        this.dirty = true;
        this.draw();
      }

      get plot() { return { x0: 10, x1: this.cssW - 10, y0: 8, y1: this.cssH - 22 }; }

      xOf(t) { const p = this.plot; return p.x0 + (t / this.duration) * (p.x1 - p.x0); }

      timeAt(clientX) {
        const r = this.canvas.getBoundingClientRect();
        const p = this.plot;
        return clamp((clientX - r.left - p.x0) / Math.max(1, p.x1 - p.x0), 0, 1) * this.duration;
      }

      _down(e) {
        if (e.button !== 0 || !this.peaks) return;
        e.preventDefault();
        this.canvas.setPointerCapture(e.pointerId);
        this.drag = { x0: e.clientX, t0: this.timeAt(e.clientX), t1: this.timeAt(e.clientX), moved: false };
      }

      _move(e) {
        if (!this.drag) return;
        if (Math.abs(e.clientX - this.drag.x0) > 4) this.drag.moved = true;
        this.drag.t1 = this.timeAt(e.clientX);
        if (this.drag.moved) this.draw();
      }

      _up(e) {
        const d = this.drag;
        if (!d) return;
        this.drag = null;
        try { this.canvas.releasePointerCapture(e.pointerId); } catch (err) { /* not captured */ }
        if (d.moved) {
          const a = Math.min(d.t0, d.t1);
          const b = Math.max(d.t0, d.t1);
          if (b - a >= MIN_REGION_S) this.handlers.onRegion(a, b);
          else this.draw();
        } else {
          this.handlers.onSeek(d.t0);
        }
      }

      _renderLayer() {
        const g = this.layer.getContext('2d');
        const dpr = this.dpr || 1;
        g.setTransform(dpr, 0, 0, dpr, 0, 0);
        g.clearRect(0, 0, this.cssW, this.cssH);
        const p = this.plot;
        g.fillStyle = '#15171b';
        g.fillRect(0, 0, this.cssW, this.cssH);

        // time grid
        const width = p.x1 - p.x0;
        const steps = [0.1, 0.2, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120];
        let step = steps[steps.length - 1];
        for (const s of steps) if ((s / this.duration) * width >= 70) { step = s; break; }
        g.font = '11px "Segoe UI", system-ui, sans-serif';
        g.textBaseline = 'alphabetic';
        g.textAlign = 'center';
        for (let t = 0; t <= this.duration + 1e-9; t += step) {
          const x = Math.round(this.xOf(t)) + 0.5;
          g.strokeStyle = '#262a31';
          g.lineWidth = 1;
          g.beginPath();
          g.moveTo(x, p.y0);
          g.lineTo(x, p.y1);
          g.stroke();
          g.fillStyle = '#a3aab5';
          const label = t.toFixed(step >= 1 ? 0 : step === 0.25 ? 2 : 1);
          g.fillText(`${label} s`, clamp(x, p.x0 + 14, p.x1 - 14), this.cssH - 6);
        }
        const mid = (p.y0 + p.y1) / 2;
        g.strokeStyle = '#32373f';
        g.beginPath();
        g.moveTo(p.x0, Math.round(mid) + 0.5);
        g.lineTo(p.x1, Math.round(mid) + 0.5);
        g.stroke();

        // waveform
        if (this.peaks) {
          const bins = this.peaks.length / 2;
          const half = (p.y1 - p.y0) / 2 - 1;
          const scale = (0.95 * half) / this.peakMax;
          g.strokeStyle = '#aeb5bf';
          g.lineWidth = 1;
          g.beginPath();
          const cols = Math.max(1, Math.floor(width));
          for (let x = 0; x < cols; x++) {
            const b0 = Math.floor((x / cols) * bins);
            const b1 = Math.max(b0 + 1, Math.floor(((x + 1) / cols) * bins));
            let lo = 0;
            let hi = 0;
            for (let b = b0; b < b1 && b < bins; b++) {
              if (this.peaks[2 * b] < lo) lo = this.peaks[2 * b];
              if (this.peaks[2 * b + 1] > hi) hi = this.peaks[2 * b + 1];
            }
            const px = p.x0 + x + 0.5;
            g.moveTo(px, mid - hi * scale - 0.5);
            g.lineTo(px, mid - lo * scale + 0.5);
          }
          g.stroke();
        }

        // region
        const full = this.rs <= 1e-6 && this.re >= this.duration - 1e-6;
        if (!full || this.loop) {
          const xa = this.xOf(this.rs);
          const xb = this.xOf(this.re);
          g.fillStyle = 'rgba(10, 12, 14, 0.55)';
          g.fillRect(p.x0, p.y0, xa - p.x0, p.y1 - p.y0);
          g.fillRect(xb, p.y0, p.x1 - xb, p.y1 - p.y0);
          g.fillStyle = this.loop ? 'rgba(98, 198, 228, 0.14)' : 'rgba(98, 198, 228, 0.07)';
          g.fillRect(xa, p.y0, xb - xa, p.y1 - p.y0);
          g.strokeStyle = '#62c6e4';
          g.lineWidth = 1.5;
          g.setLineDash(this.loop ? [] : [4, 3]);
          g.beginPath();
          g.moveTo(xa, p.y0);
          g.lineTo(xa, p.y1);
          g.moveTo(xb, p.y0);
          g.lineTo(xb, p.y1);
          g.stroke();
          g.setLineDash([]);
        }
        this.dirty = false;
      }

      draw() {
        if (this.dirty) this._renderLayer();
        const g = this.canvas.getContext('2d');
        g.setTransform(1, 0, 0, 1, 0, 0);
        g.clearRect(0, 0, this.canvas.width, this.canvas.height);
        g.drawImage(this.layer, 0, 0);
        const dpr = this.dpr || 1;
        g.setTransform(dpr, 0, 0, dpr, 0, 0);
        const p = this.plot;
        if (this.drag && this.drag.moved) {
          const xa = this.xOf(Math.min(this.drag.t0, this.drag.t1));
          const xb = this.xOf(Math.max(this.drag.t0, this.drag.t1));
          g.fillStyle = 'rgba(98, 198, 228, 0.22)';
          g.fillRect(xa, p.y0, xb - xa, p.y1 - p.y0);
        }
        const x = Math.round(this.xOf(clamp(this.playhead, 0, this.duration))) + 0.5;
        g.strokeStyle = '#f0aa3c';
        g.lineWidth = 2;
        g.beginPath();
        g.moveTo(x, p.y0);
        g.lineTo(x, p.y1);
        g.stroke();
        g.fillStyle = '#f0aa3c';
        g.beginPath();
        g.moveTo(x - 5, p.y0);
        g.lineTo(x + 5, p.y0);
        g.lineTo(x, p.y0 + 6);
        g.closePath();
        g.fill();
      }

      destroy() {
        if (this.observer) this.observer.disconnect();
      }
    }

    /* ---- MUSHRA rating slider (vertical, ARIA slider) ---- */

    class RatingSlider {
      constructor(label, onInput, onGrab) {
        this.value = 0;
        this.moved = false;
        this.dragging = false;
        this.onInput = onInput;
        this.onGrab = onGrab;
        this.thumb = h('div', { class: 'rs-thumb' });
        this.track = h('div', { class: 'rs-track' }, h('div', { class: 'rs-fill' }), this.thumb);
        this.el = h('div', {
          class: 'rs unrated',
          role: 'slider',
          tabindex: '0',
          'aria-label': `Rating of stimulus ${label}`,
          'aria-orientation': 'vertical',
          'aria-valuemin': '0',
          'aria-valuemax': '100',
        }, this.track);
        this.el.addEventListener('pointerdown', (e) => this._down(e));
        this.el.addEventListener('pointermove', (e) => this._move(e));
        this.el.addEventListener('pointerup', (e) => this._up(e));
        this.el.addEventListener('pointercancel', (e) => this._up(e));
        this.el.addEventListener('keydown', (e) => this._key(e));
        this._render();
      }

      _valueAt(clientY) {
        const r = this.track.getBoundingClientRect();
        return Math.round(clamp((r.bottom - clientY) / Math.max(1, r.height), 0, 1) * 100);
      }

      _down(e) {
        if (e.button !== 0) return;
        e.preventDefault();
        this.el.focus();
        this.el.setPointerCapture(e.pointerId);
        this.dragging = true;
        this.onGrab();
        this.set(this._valueAt(e.clientY), true);
      }

      _move(e) {
        if (this.dragging) this.set(this._valueAt(e.clientY), true);
      }

      _up(e) {
        if (!this.dragging) return;
        this.dragging = false;
        try { this.el.releasePointerCapture(e.pointerId); } catch (err) { /* not captured */ }
      }

      _key(e) {
        let v = this.value;
        switch (e.key) {
          case 'ArrowUp': case 'ArrowRight': v += 1; break;
          case 'ArrowDown': case 'ArrowLeft': v -= 1; break;
          case 'PageUp': v += 10; break;
          case 'PageDown': v -= 10; break;
          case 'Home': v = 0; break;
          case 'End': v = 100; break;
          default: return;
        }
        e.preventDefault();
        this.onGrab();
        this.set(v, true);
      }

      set(v, fromUser) {
        this.value = clamp(Math.round(v), 0, 100);
        if (fromUser) this.moved = true;
        this._render();
        if (fromUser) this.onInput(this.value);
      }

      _render() {
        this.el.style.setProperty('--v', String(this.value));
        this.el.classList.toggle('unrated', !this.moved);
        this.el.setAttribute('aria-valuenow', String(this.value));
        this.el.setAttribute('aria-valuetext', this.moved ? `${this.value}, ${qualityLabel(this.value)}` : 'not rated yet');
      }
    }

    /* ---- loading a test set ---- */

    function newReport() { return { manifestPath: null, errors: [], warnings: [], info: [] }; }

    function publicReport(rep, sel) {
      return {
        ok: rep.errors.length === 0 && !!sel,
        manifest: rep.manifestPath,
        title: sel ? sel.manifest.title : null,
        type: sel ? sel.manifest.type : null,
        trials: sel ? sel.manifest.trials.length : 0,
        errors: rep.errors.slice(),
        warnings: rep.warnings.slice(),
        info: rep.info.slice(),
      };
    }

    async function loadFiles(files, opts) {
      const token = ++ui.selectToken;
      ui.load = null;
      renderChoice(null);
      renderReport(null);
      updateStart();
      const rep = newReport();
      const index = buildFileIndex(files);
      if (!files.length) {
        ui.load = { index, choices: [], selected: null, fileCount: 0 };
        rep.errors.push('No files were selected.');
        renderReport(rep);
        updateStart();
        return publicReport(rep, null);
      }
      const manifests = findManifests(index);
      if (!manifests.length) {
        ui.load = { index, choices: [], selected: null, fileCount: files.length };
        rep.errors.push(`There is no manifest.json among the ${files.length} selected file(s). Choose the folder that contains manifest.json, or manifest.json together with its WAV files.`);
        renderReport(rep);
        updateStart();
        return publicReport(rep, null);
      }
      const choices = [];
      for (const entry of manifests) {
        const c = { entry, title: '', type: '', trials: 0 };
        try {
          const parsed = parseManifestText(await entry.file.text());
          if (isPlainObject(parsed.value)) {
            c.title = typeof parsed.value.title === 'string' ? parsed.value.title : '';
            c.type = typeof parsed.value.type === 'string' ? parsed.value.type : '';
            c.trials = Array.isArray(parsed.value.trials) ? parsed.value.trials.length : 0;
          }
        } catch (e) { /* reported when selected */ }
        choices.push(c);
      }
      if (token !== ui.selectToken) return null;
      ui.load = { index, choices, selected: null, fileCount: files.length };
      let pick = choices[0];
      if (opts && opts.manifest) {
        const want = String(opts.manifest).replace(/\\/g, '/').toLowerCase();
        pick = choices.find((c) => c.entry.path.toLowerCase() === want) || pick;
      }
      renderChoice(choices, pick);
      return selectManifest(pick.entry);
    }

    async function selectManifest(entry) {
      const token = ++ui.selectToken;
      const load = ui.load;
      load.selected = null;
      updateStart();
      renderReport(null);
      const rep = newReport();
      rep.manifestPath = entry.path;
      let sel = null;
      let text = null;
      try { text = await entry.file.text(); } catch (e) { rep.errors.push(`${entry.path}: the file cannot be read (${errorText(e)})`); }
      if (text !== null) {
        const parsed = parseManifestText(text);
        if (parsed.error) {
          rep.errors.push(`${entry.path}: ${parsed.error}`);
        } else {
          const v = validateManifest(parsed.value);
          rep.errors.push(...v.errors.map((m) => `${entry.path}: ${m}`));
          rep.warnings.push(...v.warnings.map((m) => `${entry.path}: ${m}`));
          if (v.manifest) {
            const resolved = resolveManifestFiles(v.manifest, load.index, dirnameOf(entry.path));
            rep.errors.push(...resolved.errors);
            rep.warnings.push(...resolved.warnings);
            if (resolved.byName && !load.index.fromFolder) {
              rep.info.push(`${resolved.byName} file reference(s) matched by file name (the files were chosen without their folder).`);
            }
            const unique = new Map();
            for (const t of resolved.trials) for (const f of t.files) unique.set(f.path, f.entry);
            const headers = new Map();
            await Promise.all([...unique].map(async ([path, e]) => { headers.set(path, await readWavHeader(e.file)); }));
            if (token !== ui.selectToken) return null;
            const audio = checkTrialAudio(v.manifest, resolved, headers);
            rep.errors.push(...audio.errors);
            rep.warnings.push(...audio.warnings);
            sel = { entry, manifest: v.manifest, resolved, headers, audio };
          }
        }
      }
      if (token !== ui.selectToken) return null;
      load.selected = rep.errors.length === 0 ? sel : null;
      renderReport(rep, sel);
      updateStart();
      return publicReport(rep, load.selected);
    }

    function renderChoice(choices, pick) {
      const box = $('manifest-choice');
      box.replaceChildren();
      box.hidden = !choices || choices.length < 2;
      if (box.hidden) return;
      const fs = h('fieldset', { class: 'choice' }, h('legend', null, `${choices.length} tests were found in the selected folder; choose one`));
      for (const c of choices) {
        const input = h('input', { type: 'radio', name: 'manifest-choice', value: c.entry.path, checked: c === pick });
        input.addEventListener('change', () => { if (input.checked) selectManifest(c.entry); });
        const desc = [c.title || '(no title)', c.type ? c.type.toUpperCase() : null, c.trials ? `${c.trials} trial${c.trials === 1 ? '' : 's'}` : null].filter(Boolean).join(' · ');
        fs.append(h('label', { class: 'choice-item' }, input, h('span', { class: 'choice-path' }, c.entry.path), h('span', { class: 'choice-desc' }, desc)));
      }
      box.append(fs);
    }

    function renderReport(rep, sel) {
      const box = $('load-report');
      box.replaceChildren();
      if (!rep) return;
      if (sel) {
        const m = sel.manifest;
        box.append(h('div', { class: 'summary' },
          h('div', { class: 'summary-title' }, m.title),
          h('dl', { class: 'facts' },
            h('dt', null, 'Test'), h('dd', null, m.type === 'abx' ? 'ABX (discrimination)' : 'MUSHRA (ITU-R BS.1534-3 style rating)'),
            h('dt', null, 'Trials'), h('dd', null, String(m.trials.length)),
            h('dt', null, 'Loudness'), h('dd', null, m.loudness || '(not described)'),
            h('dt', null, 'Manifest'), h('dd', { class: 'mono' }, sel.entry.path))));
        const rows = m.trials.map((t, i) => {
          const rt = sel.resolved.trials[i];
          const a = sel.audio.trials[i];
          const ok = rt.files.length === rt.expected && !!a;
          const what = m.type === 'abx' ? `A/B, ${t.repetitions} rounds` : `${t.stimuli.length} stimuli + hidden reference${t.stimuli.some((s) => s.anchor) ? `, ${t.stimuli.filter((s) => s.anchor).length} anchor(s)` : ''}`;
          return h('tr', null,
            h('td', { class: 'num' }, String(i + 1)),
            h('td', null, t.name),
            h('td', null, what),
            h('td', { class: 'num' }, a ? `${a.duration.toFixed(2)} s` : '-'),
            h('td', { class: 'num' }, a ? `${a.sampleRate} Hz` : '-'),
            h('td', null, h('span', { class: ok ? 'badge badge-ok' : 'badge badge-bad' }, ok ? 'OK' : 'PROBLEM')));
        });
        box.append(h('div', { class: 'table-wrap' }, h('table', { class: 'data' },
          h('thead', null, h('tr', null, h('th', { class: 'num' }, '#'), h('th', null, 'Trial'), h('th', null, 'Content'), h('th', { class: 'num' }, 'Length'), h('th', { class: 'num' }, 'Rate'), h('th', null, 'Files'))),
          h('tbody', null, rows))));
      }
      if (rep.errors.length) box.append(messageList('error', 'Errors', rep.errors));
      if (rep.warnings.length) box.append(messageList('warn', 'Warnings', rep.warnings));
      if (rep.info.length) box.append(messageList('info', 'Notes', rep.info));
      if (sel && !rep.errors.length) box.append(h('p', { class: 'ready' }, 'The test set is valid.'));
    }

    function updateStart() {
      const btn = $('btn-start');
      const hint = $('start-hint');
      const listener = $('listener').value.trim();
      const sel = ui.load && ui.load.selected;
      btn.disabled = !(sel && listener);
      if (!ui.load) hint.textContent = 'Choose a test folder first.';
      else if (!sel) hint.textContent = 'Fix the problems listed above, then choose the folder again.';
      else if (!listener) hint.textContent = 'Enter the listener name or code.';
      else hint.textContent = `Ready: ${sel.manifest.trials.length} trial(s).`;
    }

    /* ---- session ---- */

    function startSession() {
      const sel = ui.load && ui.load.selected;
      const listener = $('listener').value.trim();
      if (!sel || !listener) { updateStart(); return; }
      const n = sel.manifest.trials.length;
      const indices = [...Array(n).keys()];
      const randomOrder = $('opt-random-order').checked;
      let order;
      try { order = randomOrder ? shuffle(indices) : indices; } catch (e) { window.alert(errorText(e)); return; }
      ui.session = {
        listener,
        manifest: sel.manifest,
        manifestPath: sel.entry.path,
        resolved: sel.resolved,
        audio: sel.audio,
        randomOrder,
        order,
        pos: 0,
        records: [],
        startIso: new Date().toISOString(),
        endIso: null,
        endedEarly: false,
        finished: false,
        exported: false,
        results: null,
      };
      // Create (and resume) the audio context inside the click, so that the browser lets it run.
      try {
        const first = sel.audio.trials[order[0]];
        const ctx = ensureAudioContext(first ? first.sampleRate : 0);
        if (ctx.state === 'suspended') ctx.resume().catch(() => {});
      } catch (e) { /* reported when the first trial loads */ }
      showScreen('test');
      startTicker();
      runTrial(0);
    }

    async function runTrial(pos) {
      const s = ui.session;
      const idx = s.order[pos];
      const spec = s.manifest.trials[idx];
      const rt = s.resolved.trials[idx];
      const info = s.audio.trials[idx];
      disposeTrial();
      $('screen-test').replaceChildren();
      window.scrollTo(0, 0);
      showBusy(`Loading trial ${pos + 1} of ${s.order.length}...`);
      const token = ++ui.loadToken;
      let decoded;
      let ctx;
      try {
        ctx = ensureAudioContext(info ? info.sampleRate : 0);
        decoded = await decodeTrialFiles(ctx, rt.files);
      } catch (e) {
        if (token !== ui.loadToken) return;
        hideBusy();
        showTrialError(pos, e);
        return;
      }
      if (token !== ui.loadToken) return;
      hideBusy();
      const base = {
        pos,
        idx,
        spec,
        startedAt: new Date().toISOString(),
        audio: {
          file_sample_rate: info ? info.sampleRate : null,
          context_sample_rate: ctx.sampleRate,
          resampled: !!info && info.sampleRate !== ctx.sampleRate,
        },
      };
      if (s.manifest.type === 'abx') startAbxTrial(base, rt, decoded, ctx);
      else startMushraTrial(base, rt, decoded, ctx);
    }

    function disposeTrial() {
      const t = ui.trial;
      ui.trial = null;
      if (!t) return;
      if (t.player) t.player.dispose();
      if (t.wave) t.wave.destroy();
    }

    function advance() {
      const s = ui.session;
      s.pos++;
      if (s.pos < s.order.length) runTrial(s.pos);
      else finishSession(false);
    }

    function skipTrial(pos, err) {
      const s = ui.session;
      const idx = s.order[pos];
      s.records.push({
        kind: s.manifest.type,
        name: s.manifest.trials[idx].name,
        manifest_index: idx,
        position: pos + 1,
        skipped: true,
        complete: false,
        error: errorText(err),
      });
      advance();
    }

    function finishSession(endedEarly) {
      disposeTrial();
      ui.loadToken++;
      hideBusy();
      const s = ui.session;
      s.endIso = new Date().toISOString();
      s.endedEarly = endedEarly;
      s.finished = true;
      const ctx = ui.ctx;
      s.results = buildResultsDocument(s, {
        timezoneOffsetMinutes: -new Date().getTimezoneOffset(),
        environment: {
          user_agent: navigator.userAgent,
          audio_context_sample_rate: ctx ? ctx.sampleRate : null,
          base_latency_s: ctx && Number.isFinite(ctx.baseLatency) ? ctx.baseLatency : null,
          output_latency_s: ctx && Number.isFinite(ctx.outputLatency) ? ctx.outputLatency : null,
        },
      });
      stopTicker();
      renderResults();
      showScreen('results');
    }

    function endSessionEarly() {
      if (!ui.session || ui.session.finished) return;
      if (!window.confirm('End the session now? Completed trials are kept; the current trial is saved as incomplete.')) return;
      const t = ui.trial;
      if (t && !t.done) {
        if (t.kind === 'abx' && t.answers.length) abxRecord(t, false);
        if (t.kind === 'mushra') mushraRecord(t, false);
      }
      finishSession(true);
    }

    function showTrialError(pos, err) {
      const s = ui.session;
      const root = $('screen-test');
      root.replaceChildren(h('div', { class: 'panel' },
        h('h2', null, `Trial ${pos + 1} of ${s.order.length} cannot be played`),
        messageList('error', 'Error', [errorText(err)]),
        h('div', { class: 'row' },
          h('button', { type: 'button', class: 'btn btn-primary', onclick: () => runTrial(pos) }, 'Retry'),
          h('button', { type: 'button', class: 'btn', onclick: () => skipTrial(pos, err) }, 'Skip this trial'),
          h('button', { type: 'button', class: 'btn', onclick: endSessionEarly }, 'End session'))));
    }

    /* ---- shared trial screen ---- */

    function buildTrialScreen(t, stage, progress) {
      const s = ui.session;
      const el = {};
      el.play = h('button', { type: 'button', class: 'btn btn-play', 'aria-keyshortcuts': 'Space', onclick: togglePlay },
        h('span', { class: 'play-icon', 'aria-hidden': 'true' }), el.playLabel = h('span', null, 'Play'), kbd('Space'));
      el.pos = h('span', { class: 'time-pos' }, formatClock(0));
      el.loop = h('button', { type: 'button', class: 'btn btn-toggle', 'aria-pressed': 'false', 'aria-keyshortcuts': 'L', onclick: toggleLoop }, 'Loop', kbd('L'));
      el.start = h('input', { type: 'number', min: '0', max: t.duration.toFixed(2), step: '0.01', inputmode: 'decimal', value: '0.00', 'aria-label': 'Loop start in seconds' });
      el.end = h('input', { type: 'number', min: '0', max: t.duration.toFixed(2), step: '0.01', inputmode: 'decimal', value: t.duration.toFixed(2), 'aria-label': 'Loop end in seconds' });
      el.start.addEventListener('change', () => onRegionInput('start'));
      el.end.addEventListener('change', () => onRegionInput('end'));
      el.canvas = h('canvas', { class: 'wave', role: 'img', 'aria-label': 'Waveform of the reference. Drag to set the loop region, click to move the playback position, double-click to select the whole file.' });

      const head = h('div', { class: 'panel trial-head' },
        h('div', { class: 'trial-title' },
          h('span', { class: 'tag' }, s.manifest.type.toUpperCase()),
          h('span', { class: 'trial-count' }, `Trial ${t.pos + 1} of ${s.order.length}`),
          h('span', { class: 'trial-name' }, t.spec.name)),
        progress,
        h('button', { type: 'button', class: 'btn btn-subtle', onclick: endSessionEarly }, 'End session'));

      el.transport = h('div', { class: 'panel transport' },
        h('div', { class: 'transport-main' }, el.play, h('div', { class: 'time' }, el.pos, h('span', { class: 'time-sep' }, ' / '), h('span', null, formatClock(t.duration)))),
        h('div', { class: 'transport-loop' },
          el.loop,
          h('label', { class: 'num-field' }, h('span', null, 'Start'), el.start, h('span', { class: 'unit' }, 's')),
          h('label', { class: 'num-field' }, h('span', null, 'End'), el.end, h('span', { class: 'unit' }, 's')),
          h('button', { type: 'button', class: 'btn', onclick: () => setRegion(0, t.duration) }, 'Whole file')));

      const notes = [];
      if (t.loudness.warning) notes.push(h('div', { class: 'msg msg-warn', role: 'status' }, h('div', { class: 'msg-title' }, 'Loudness check'), h('p', null, loudnessNotice(t))));
      if (t.audio.resampled) {
        notes.push(h('div', { class: 'msg msg-info' }, h('p', null, `The browser plays at ${t.audio.context_sample_rate} Hz; the files (${t.audio.file_sample_rate} Hz) were resampled when decoded. All stimuli are resampled the same way.`)));
      }

      el.wavePanel = h('div', { class: 'panel wave-panel' }, el.canvas);
      $('screen-test').replaceChildren(head, el.transport, el.wavePanel, ...notes, stage);
      t.el = Object.assign(t.el || {}, el);
      t.wave = new WaveView(el.canvas, {
        onSeek: (p) => {
          if (t.done) return;
          t.player.seek(p);
          renderTransport();
        },
        onRegion: (a, b) => { if (!t.done) setRegion(a, b); },
      });
      t.wave.setData(t.peaks, t.duration);
      renderTransport();
      renderStimState();
      el.play.focus({ preventScroll: true });
    }

    function loudnessNotice(t) {
      const l = t.loudness;
      const m = ui.session.manifest;
      if (t.kind === 'abx') {
        const row = l.items[0];
        const diff = row && Number.isFinite(row.diff_db) ? `B differs from A by ${formatDb(row.diff_db)} dB RMS` : 'A or B is silent';
        return `${diff} (tolerance ±${l.tolerance_db} dB, RMS over all channels). The manifest says: "${m.loudness}". A level difference can be heard as a quality difference.`;
      }
      return `${l.offenders.length} of ${l.items.length} stimuli differ from the reference by more than ${l.tolerance_db} dB RMS (largest difference ${l.max_abs_diff_db.toFixed(2)} dB). The manifest says: "${m.loudness}". Which stimuli is shown only in the results, so that the test stays blind.`;
    }

    function preparePeaks(buffer, duration, ctx) {
      const frames = Math.max(1, Math.min(buffer.length, Math.round(duration * ctx.sampleRate)));
      return computePeaks(bufferChannels(buffer), frames, PEAK_BINS);
    }

    function togglePlay() {
      const t = ui.trial;
      if (!t || !t.player || t.done) return;
      t.player.toggle();
      if (t.kind === 'abx' && t.player.playing) t.selections[['A', 'B', 'X'][t.player.active]]++;
      if (t.kind === 'mushra' && t.player.playing) t.selections[t.player.active]++;
      renderTransport();
      renderStimState();
    }

    function toggleLoop() {
      const t = ui.trial;
      if (!t || !t.player || t.done) return;
      t.player.setLoop(!t.player.loop);
      t.wave.setLoop(t.player.loop);
      renderTransport();
      announce(t.player.loop ? 'Loop on' : 'Loop off');
    }

    function setRegion(a, b) {
      const t = ui.trial;
      if (!t || !t.player) return;
      let x = clamp(a, 0, t.duration);
      let y = clamp(b, 0, t.duration);
      if (y - x < MIN_REGION_S) {
        x = 0;
        y = t.duration;
      }
      t.player.setRegion(x, y);
      t.wave.setRegion(x, y);
      renderTransport(true);
    }

    function onRegionInput(which) {
      const t = ui.trial;
      if (!t || !t.player) return;
      let a = parseFloat(t.el.start.value);
      let b = parseFloat(t.el.end.value);
      if (!Number.isFinite(a)) a = t.player.rs;
      if (!Number.isFinite(b)) b = t.player.re;
      a = clamp(a, 0, t.duration);
      b = clamp(b, 0, t.duration);
      if (b - a < MIN_REGION_S) {
        if (which === 'start') a = Math.max(0, b - MIN_REGION_S);
        else b = Math.min(t.duration, a + MIN_REGION_S);
        if (b - a < MIN_REGION_S) { a = 0; b = t.duration; }
      }
      setRegion(a, b);
    }

    function renderTransport(forceInputs) {
      const t = ui.trial;
      if (!t || !t.el || !t.el.play) return;
      const playing = t.player.playing;
      t.el.play.classList.toggle('is-playing', playing);
      t.el.playLabel.textContent = playing ? 'Stop' : 'Play';
      t.el.loop.setAttribute('aria-pressed', String(t.player.loop));
      if (forceInputs || doc.activeElement !== t.el.start) t.el.start.value = t.player.rs.toFixed(2);
      if (forceInputs || doc.activeElement !== t.el.end) t.el.end.value = t.player.re.toFixed(2);
    }

    function renderStimState() {
      const t = ui.trial;
      if (!t || !t.el || !t.el.stims) return;
      const active = t.player.active;
      const playing = t.player.playing;
      t.el.stims.forEach((b, i) => {
        b.setAttribute('aria-pressed', String(i === active));
        b.classList.toggle('is-live', playing && i === active);
      });
      if (t.el.cols) t.el.cols.forEach((c, j) => c.classList.toggle('is-active', j + 1 === active));
    }

    function onPlayerChange() {
      renderTransport();
      renderStimState();
    }

    function startTicker() {
      stopTicker();
      const tick = () => {
        ui.raf = requestAnimationFrame(tick);
        const t = ui.trial;
        if (!t || !t.player || !t.el || !t.el.pos) return;
        const p = t.player.displayPosition();
        t.el.pos.textContent = formatClock(p);
        if (t.wave) t.wave.setPlayhead(p);
      };
      ui.raf = requestAnimationFrame(tick);
    }

    function stopTicker() {
      if (ui.raf) cancelAnimationFrame(ui.raf);
      ui.raf = 0;
    }

    /* ---- ABX ---- */

    function startAbxTrial(base, rt, decoded, ctx) {
      const fa = rt.files.find((f) => f.role === 'A');
      const fb = rt.files.find((f) => f.role === 'B');
      const bufA = decoded.get(fa.path);
      const bufB = decoded.get(fb.path);
      const duration = Math.min(bufA.length, bufB.length) / ctx.sampleRate;
      const rmsA = toDb(rmsOfChannels(bufferChannels(bufA)));
      const rmsB = toDb(rmsOfChannels(bufferChannels(bufB)));
      const loudness = Object.assign(loudnessCheck(rmsA, [{ key: 'B', rmsDb: rmsB }], LOUDNESS_TOLERANCE_DB), { reference: 'A' });
      const firstX = randomAorB();
      const t = Object.assign(base, {
        kind: 'abx',
        fa,
        fb,
        bufA,
        bufB,
        duration,
        loudness,
        round: 0,
        xSeq: [firstX],
        answers: [],
        selections: { A: 0, B: 0, X: 0 },
        roundT0: performance.now(),
        locked: false,
        done: false,
        el: {},
      });
      t.player = new Player(ctx, [bufA, bufB, firstX === 'A' ? bufA : bufB], duration, onPlayerChange);
      t.peaks = preparePeaks(bufA, duration, ctx);
      ui.trial = t;

      const stims = ['A', 'B', 'X'].map((key) => h('button', {
        type: 'button',
        class: `btn btn-stim btn-abx${key === 'X' ? ' btn-x' : ''}`,
        'aria-pressed': 'false',
        'aria-keyshortcuts': key,
        'aria-label': `Play ${key}`,
        onclick: () => abxSelect(key),
      }, h('span', { class: 'stim-letter' }, key), kbd(key)));
      const answers = ['A', 'B'].map((key) => h('button', { type: 'button', class: 'btn btn-answer', onclick: () => abxAnswer(key) }, `X is ${key}`));
      t.el.stims = stims;
      t.el.answers = answers;
      t.el.roundText = h('span', { class: 'round-text' });
      t.el.bar = h('div', { class: 'bar-fill' });
      const progress = h('div', { class: 'progress' }, t.el.roundText, h('div', { class: 'bar', 'aria-hidden': 'true' }, t.el.bar));
      const stage = h('div', { class: 'panel stage stage-abx' },
        h('div', { class: 'stim-row' }, stims),
        h('p', { class: 'question' }, 'Listen to A, B and X as often as you like. Is X the same as A or as B?'),
        h('div', { class: 'answer-row' }, answers));
      buildTrialScreen(t, stage, progress);
      updateAbxProgress();
      announce(`Trial ${t.pos + 1}: ${t.spec.name}. Round 1 of ${t.spec.repetitions}.`);
    }

    function updateAbxProgress() {
      const t = ui.trial;
      if (!t || t.kind !== 'abx') return;
      const n = t.spec.repetitions;
      t.el.roundText.textContent = `Round ${Math.min(t.round + 1, n)} of ${n}`;
      t.el.bar.style.width = `${(100 * t.answers.length) / n}%`;
    }

    function abxSelect(key) {
      const t = ui.trial;
      if (!t || t.kind !== 'abx' || t.done) return;
      const i = { A: 0, B: 1, X: 2 }[key];
      t.selections[key]++;
      t.player.select(i);
      if (!t.player.playing) t.player.play();
      renderTransport();
      renderStimState();
    }

    function abxAnswer(answer) {
      const t = ui.trial;
      if (!t || t.kind !== 'abx' || t.done || t.locked) return;
      const x = t.xSeq[t.round];
      t.answers.push({
        round: t.round + 1,
        x,
        answer,
        correct: answer === x,
        time_ms: Math.round(performance.now() - t.roundT0),
        answered_at: new Date().toISOString(),
        selections: Object.assign({}, t.selections),
      });
      t.player.stop();
      t.round++;
      if (t.round >= t.spec.repetitions) {
        abxFinishTrial();
        return;
      }
      const next = randomAorB();
      t.xSeq.push(next);
      t.player.setBuffer(2, next === 'A' ? t.bufA : t.bufB);
      t.selections = { A: 0, B: 0, X: 0 };
      t.roundT0 = performance.now();
      // A short lock against double clicks; aria-disabled instead of disabled keeps the keyboard focus in place.
      t.locked = true;
      t.el.answers.forEach((b) => { b.setAttribute('aria-disabled', 'true'); b.classList.add('is-locked'); });
      setTimeout(() => {
        t.locked = false;
        t.el.answers.forEach((b) => { b.removeAttribute('aria-disabled'); b.classList.remove('is-locked'); });
      }, 350);
      updateAbxProgress();
      renderTransport();
      renderStimState();
      announce(`Answer saved. Round ${t.round + 1} of ${t.spec.repetitions}.`);
    }

    function abxRecord(t, complete) {
      const s = ui.session;
      const stats = abxTrialStats(t.answers);
      const record = Object.assign({
        kind: 'abx',
        name: t.spec.name,
        manifest_index: t.idx,
        position: t.pos + 1,
        a: t.fa.path,
        b: t.fb.path,
        repetitions: t.spec.repetitions,
        complete,
        started_at: t.startedAt,
        completed_at: new Date().toISOString(),
        x_sequence: t.xSeq.slice(0, t.answers.length),
        answers: t.answers,
      }, stats, {
        loudness: t.loudness,
        audio: Object.assign({ duration_s: round(t.duration, 6) }, t.audio),
      });
      t.done = true;
      s.records.push(record);
      return record;
    }

    function abxFinishTrial() {
      const t = ui.trial;
      t.player.stop();
      const r = abxRecord(t, true);
      updateAbxProgress();
      const last = ui.session.pos + 1 >= ui.session.order.length;
      const sig = r.significant_5pct;
      const stage = h('div', { class: 'panel stage stage-result' },
        h('h2', null, `Trial ${t.pos + 1} complete: ${t.spec.name}`),
        h('div', { class: 'score' }, h('span', { class: 'score-big' }, `${r.correct} / ${r.rounds}`), h('span', null, 'correct')),
        h('p', null, `p = ${formatP(r.p_value)} (one-sided binomial test; H0: guessing, P(correct) = 0.5).`),
        h('p', { class: sig ? 'verdict verdict-yes' : 'verdict verdict-no' }, sig ? 'Significant at 5 %: the difference was heard reliably.' : 'Not significant at 5 %: no reliable discrimination.'),
        h('p', { class: 'hint' }, r.min_correct_for_5pct === null ? `With ${r.rounds} rounds no score can reach p < 0.05.` : `With ${r.rounds} rounds at least ${r.min_correct_for_5pct} correct answers are needed for p < 0.05.`),
        h('div', { class: 'row' }, h('button', { type: 'button', class: 'btn btn-primary', onclick: advance }, last ? 'Show results' : 'Next trial')));
      const old = $('screen-test').querySelector('.stage');
      if (old) old.replaceWith(stage);
      if (t.el.transport) t.el.transport.hidden = true;
      if (t.el.wavePanel) t.el.wavePanel.hidden = true;
      const btn = stage.querySelector('button');
      if (btn) btn.focus();
      announce(`Trial complete: ${r.correct} of ${r.rounds} correct, p = ${formatP(r.p_value)}.`);
    }

    /* ---- MUSHRA ---- */

    function startMushraTrial(base, rt, decoded, ctx) {
      const refFile = rt.files.find((f) => f.role === 'reference');
      const refBuf = decoded.get(refFile.path);
      const conditions = base.spec.stimuli.map((st) => {
        const f = rt.files.find((x) => x.role === 'stimulus' && x.key === st.id);
        return { id: st.id, path: f.path, anchor: st.anchor, hidden: false, buffer: decoded.get(f.path) };
      });
      conditions.push({ id: HIDDEN_REFERENCE_ID, path: refFile.path, anchor: false, hidden: true, buffer: refBuf });
      const order = shuffle(conditions);
      order.forEach((c, j) => { c.label = String(j + 1); });
      const buffers = [refBuf].concat(order.map((c) => c.buffer));
      const duration = Math.min(...buffers.map((b) => b.length)) / ctx.sampleRate;
      const rmsCache = new Map();
      const rmsOf = (path) => {
        if (!rmsCache.has(path)) rmsCache.set(path, toDb(rmsOfChannels(bufferChannels(decoded.get(path)))));
        return rmsCache.get(path);
      };
      const loudness = Object.assign(loudnessCheck(rmsOf(refFile.path), conditions.filter((c) => !c.hidden).map((c) => ({ key: c.id, rmsDb: rmsOf(c.path) })), LOUDNESS_TOLERANCE_DB), { reference: 'reference' });
      const t = Object.assign(base, {
        kind: 'mushra',
        refPath: refFile.path,
        conditions: order,
        duration,
        loudness,
        sliders: [],
        selections: new Array(order.length + 1).fill(0),
        t0: performance.now(),
        done: false,
        el: {},
      });
      t.player = new Player(ctx, buffers, duration, onPlayerChange);
      t.peaks = preparePeaks(refBuf, duration, ctx);
      ui.trial = t;

      const refBtn = h('button', { type: 'button', class: 'btn btn-stim btn-ref', 'aria-pressed': 'false', 'aria-keyshortcuts': 'R', onclick: () => mushraSelect(0) }, 'Reference', kbd('R'));
      const stims = [refBtn];
      const cols = [];
      const scale = h('div', { class: 'scale', 'aria-hidden': 'true' },
        h('div', { class: 'scale-inner' },
          QUALITY_SCALE.map((q) => h('div', { class: 'scale-band', style: { bottom: `${q.min}%`, height: `${q.max - q.min}%` } }, h('span', null, q.label))),
          [0, 20, 40, 60, 80, 100].map((v) => h('span', { class: 'scale-tick', style: { bottom: `${v}%` } }, String(v)))));
      const board = h('div', { class: 'mushra-board', style: { '--n': String(order.length) } },
        h('div', { class: 'mcol mcol-scale' }, scale, h('div', { class: 'rating-value' }), refBtn));
      order.forEach((c, j) => {
        const value = h('div', { class: 'rating-value' }, h('span', { class: 'rating-num' }, '-'), h('span', { class: 'rating-word' }, 'not rated'));
        const slider = new RatingSlider(c.label, (v) => {
          value.firstChild.textContent = String(v);
          value.lastChild.textContent = qualityLabel(v);
          updateMushraProgress();
        }, () => mushraSelect(j + 1, true));
        t.sliders.push(slider);
        const btn = h('button', {
          type: 'button',
          class: 'btn btn-stim btn-num',
          'aria-pressed': 'false',
          'aria-keyshortcuts': j < 9 ? String(j + 1) : null,
          'aria-label': `Play stimulus ${c.label}`,
          onclick: () => mushraSelect(j + 1),
        }, c.label);
        stims.push(btn);
        const col = h('div', { class: 'mcol' }, slider.el, value, btn);
        cols.push(col);
        board.append(col);
      });
      t.el.stims = stims;
      t.el.cols = cols;
      t.el.rated = h('span', { class: 'round-text' });
      t.el.bar = h('div', { class: 'bar-fill' });
      const last = ui.session.pos + 1 >= ui.session.order.length;
      t.el.next = h('button', { type: 'button', class: 'btn btn-primary btn-next', disabled: true, onclick: mushraNext }, last ? 'Finish' : 'Next trial');
      const progress = h('div', { class: 'progress' }, t.el.rated, h('div', { class: 'bar', 'aria-hidden': 'true' }, t.el.bar));
      const stage = h('div', { class: 'panel stage stage-mushra' },
        h('p', { class: 'question' }, 'Rate the basic audio quality of every numbered stimulus against the Reference. One of them is the hidden reference. Moving a slider switches playback to its stimulus.'),
        h('div', { class: 'board-wrap' }, board),
        h('div', { class: 'stage-foot' }, h('span', { class: 'hint', id: 'next-hint' }), t.el.next));
      buildTrialScreen(t, stage, progress);
      updateMushraProgress();
      announce(`Trial ${t.pos + 1}: ${t.spec.name}. ${order.length} stimuli to rate.`);
    }

    function updateMushraProgress() {
      const t = ui.trial;
      if (!t || t.kind !== 'mushra') return;
      const moved = t.sliders.filter((s) => s.moved).length;
      const n = t.sliders.length;
      t.el.rated.textContent = `Rated ${moved} of ${n}`;
      t.el.bar.style.width = `${(100 * moved) / n}%`;
      t.el.next.disabled = moved < n;
      const hint = $('next-hint');
      if (hint) hint.textContent = moved < n ? `Move every slider at least once (${n - moved} left).` : 'All stimuli rated.';
    }

    function mushraSelect(i, fromSlider) {
      const t = ui.trial;
      if (!t || t.kind !== 'mushra' || t.done || i < 0 || i > t.conditions.length) return;
      const changed = t.player.active !== i;
      t.player.select(i);
      if (!t.player.playing && !fromSlider) t.player.play();
      if (changed || !fromSlider) t.selections[i]++;
      renderTransport();
      renderStimState();
    }

    function mushraRecord(t, complete) {
      const s = ui.session;
      const conditions = t.conditions.map((c, j) => ({
        label: c.label,
        id: c.id,
        file: c.path,
        anchor: c.anchor,
        hidden_reference: c.hidden,
        rating: t.sliders[j] && t.sliders[j].moved ? t.sliders[j].value : null,
        selections: t.selections[j + 1],
      }));
      const record = {
        kind: 'mushra',
        name: t.spec.name,
        manifest_index: t.idx,
        position: t.pos + 1,
        reference: t.refPath,
        complete,
        started_at: t.startedAt,
        completed_at: new Date().toISOString(),
        time_ms: Math.round(performance.now() - t.t0),
        presentation_order: conditions.map((c) => c.id),
        conditions,
        ratings: Object.fromEntries(conditions.map((c) => [c.id, c.rating])),
        reference_selections: t.selections[0],
        loudness: t.loudness,
        audio: Object.assign({ duration_s: round(t.duration, 6) }, t.audio),
      };
      t.done = true;
      s.records.push(record);
      return record;
    }

    function mushraNext() {
      const t = ui.trial;
      if (!t || t.kind !== 'mushra' || t.done) return;
      if (!t.sliders.every((s) => s.moved)) { updateMushraProgress(); return; }
      t.player.stop();
      mushraRecord(t, true);
      advance();
    }

    /* ---- results ---- */

    function renderResults() {
      const s = ui.session;
      const r = s.results;
      const root = $('screen-results');
      const start = new Date(s.startIso);
      const end = new Date(s.endIso);
      const hm = (d) => `${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}`;
      const minutes = Math.max(0, Math.round((end - start) / 60000));
      const header = h('div', { class: 'panel' },
        h('h1', null, s.endedEarly ? 'Session ended early' : 'Session complete'),
        h('p', { class: 'lead' }, `${s.manifest.title} · ${s.manifest.type.toUpperCase()} · listener ${s.listener} · ${hm(start)}-${hm(end)} (${minutes} min)`),
        h('div', { class: 'row' },
          h('button', { type: 'button', class: 'btn btn-primary', id: 'btn-download', onclick: downloadResults }, 'Download results (JSON)'),
          h('button', { type: 'button', class: 'btn', onclick: newSession }, 'New session')),
        h('p', { class: 'hint' }, 'The page keeps nothing after it is closed: download the results first. The file holds every answer, the randomisation and this summary.'));
      const parts = [header];
      if (s.manifest.type === 'abx') parts.push(renderAbxResults(r));
      else parts.push(...renderMushraResults(r));
      parts.push(renderLoudnessResults(s));
      root.replaceChildren(...parts);
    }

    function renderAbxResults(r) {
      const rows = r.summary.trials.map((t) => h('tr', null,
        h('td', null, t.name, t.complete ? null : h('span', { class: 'badge badge-warn' }, 'INCOMPLETE')),
        h('td', { class: 'num' }, `${t.correct} / ${t.rounds}`),
        h('td', { class: 'num' }, formatP(t.p_value)),
        h('td', null, h('span', { class: t.significant_5pct ? 'badge badge-ok' : 'badge badge-neutral' }, t.significant_5pct ? 'YES' : 'NO')),
        h('td', { class: 'num' }, t.min_correct_for_5pct === null ? '-' : `${t.min_correct_for_5pct} / ${t.rounds}`),
        h('td', null, t.loudness_warning ? h('span', { class: 'badge badge-warn' }, 'CHECK') : h('span', { class: 'badge badge-ok' }, 'OK'))));
      const skipped = r.summary.skipped.length ? h('p', { class: 'hint' }, `Skipped: ${r.summary.skipped.join(', ')}`) : null;
      return h('div', { class: 'panel' },
        h('h2', null, 'ABX results'),
        h('div', { class: 'table-wrap' }, h('table', { class: 'data' },
          h('thead', null, h('tr', null, h('th', null, 'Trial'), h('th', { class: 'num' }, 'Correct'), h('th', { class: 'num' }, 'p (one-sided)'), h('th', null, 'Significant at 5 %'), h('th', { class: 'num' }, 'Needed for 5 %'), h('th', null, 'Loudness'))),
          h('tbody', null, rows.length ? rows : h('tr', null, h('td', { colspan: '6' }, 'No trial was completed.'))))),
        skipped,
        h('p', { class: 'hint' }, 'p = P(K ≥ k | n, 0.5): the probability of at least this many correct answers by guessing. With several trials, correct for multiple comparisons (for example Holm-Bonferroni) before drawing conclusions.'));
    }

    function renderMushraResults(r) {
      const sum = r.summary;
      const ps = sum.post_screening;
      const pct = (x) => `${(100 * x).toFixed(1)} %`;
      const screening = h('div', { class: 'panel' },
        h('h2', null, 'Post-screening (ITU-R BS.1534-3 §4.1.2)'),
        h('p', { class: ps.flagged ? 'verdict verdict-no' : 'verdict verdict-yes' },
          ps.items === 0 ? 'No completed trial: post-screening not possible.'
            : ps.flagged ? `Listener flagged: the hidden reference was rated below 90 in ${ps.hidden_reference_below_90} of ${ps.items} trials (${pct(ps.fraction)}, more than 15 %). BS.1534-3 excludes this listener from the aggregated results.`
              : `Listener passes: the hidden reference was rated below 90 in ${ps.hidden_reference_below_90} of ${ps.items} trials (${pct(ps.fraction)}, limit 15 %).`),
        ps.anchor_check.items ? h('p', { class: 'hint' }, `Anchor check (informative): an anchor was rated above 90 in ${ps.anchor_check.anchor_above_90} of ${ps.anchor_check.items} trials (${pct(ps.anchor_check.fraction)})${ps.anchor_check.flagged ? ', more than 15 %: BS.1534-3 applies this rule to the mid-range anchor' : ''}.`) : null);
      const fmt = (x, d) => (Number.isFinite(x) ? x.toFixed(d) : '-');
      const sorted = sum.stimuli.slice().sort((a, b) => (b.mean === null ? -1 : b.mean) - (a.mean === null ? -1 : a.mean));
      const rows = sorted.map((st) => h('tr', null,
        h('td', { class: 'mono' }, st.id, st.hidden_reference ? h('span', { class: 'badge badge-neutral' }, 'HIDDEN REF') : null, st.anchor ? h('span', { class: 'badge badge-neutral' }, 'ANCHOR') : null),
        h('td', { class: 'num' }, String(st.n)),
        h('td', { class: 'num' }, fmt(st.mean, 1)),
        h('td', { class: 'num' }, st.ci95_low === null ? '-' : `[${fmt(st.ci95_low, 1)}, ${fmt(st.ci95_high, 1)}]`),
        h('td', { class: 'num' }, st.ci95_half_width === null ? '-' : `±${fmt(st.ci95_half_width, 1)}`),
        h('td', { class: 'num' }, fmt(st.sd, 1))));
      const stimuli = h('div', { class: 'panel' },
        h('h2', null, 'Scores per stimulus'),
        h('div', { class: 'table-wrap' }, h('table', { class: 'data' },
          h('thead', null, h('tr', null, h('th', null, 'Stimulus'), h('th', { class: 'num' }, 'n'), h('th', { class: 'num' }, 'Mean'), h('th', { class: 'num' }, '95 % CI'), h('th', { class: 'num' }, '±'), h('th', { class: 'num' }, 'SD'))),
          h('tbody', null, rows.length ? rows : h('tr', null, h('td', { colspan: '6' }, 'No trial was completed.'))))),
        h('p', { class: 'hint' }, 'Mean and 95 % confidence interval over the trials of this session: mean ± t(0.975, n − 1) · s / √n. No interval with fewer than 2 trials. To combine listeners, pool the exported files of the listeners who pass post-screening.'));
      const done = r.trials.filter((t) => !t.skipped);
      const ids = sorted.map((st) => st.id);
      const cell = (t, id) => {
        const v = t.ratings[id];
        return h('td', { class: 'num' }, v === null || v === undefined ? '-' : String(v));
      };
      const trialRows = done.map((t) => h('tr', null,
        h('td', null, t.name, t.complete ? null : h('span', { class: 'badge badge-warn' }, 'INCOMPLETE')),
        ids.map((id) => cell(t, id))));
      const perTrial = h('div', { class: 'panel' },
        h('h2', null, 'Ratings per trial'),
        h('div', { class: 'table-wrap' },
          h('table', { class: 'data' },
            h('thead', null, h('tr', null, h('th', null, 'Trial'), ids.map((id) => h('th', { class: 'num mono' }, id)))),
            h('tbody', null, trialRows))));
      return [screening, stimuli, perTrial];
    }

    function renderLoudnessResults(s) {
      const rows = s.results.trials.filter((t) => !t.skipped && t.loudness).map((t) => {
        const l = t.loudness;
        const details = l.items.map((it) => `${it.key}: ${it.diff_db === null ? 'silent' : formatDb(it.diff_db)} dB`).join(', ');
        return h('tr', null,
          h('td', null, t.name),
          h('td', { class: 'num' }, l.reference_rms_dbfs === null ? '-' : `${l.reference_rms_dbfs.toFixed(2)} dBFS`),
          h('td', { class: 'num' }, l.max_abs_diff_db === null ? '-' : `${l.max_abs_diff_db.toFixed(2)} dB`),
          h('td', null, l.warning ? h('span', { class: 'badge badge-warn' }, `CHECK: ${l.offenders.join(', ')}`) : h('span', { class: 'badge badge-ok' }, 'OK')),
          h('td', { class: 'small' }, details));
      });
      return h('div', { class: 'panel' },
        h('h2', null, 'Loudness check'),
        h('p', { class: 'hint' }, `RMS over all channels against the reference (${s.manifest.type === 'abx' ? 'A' : 'the reference file'}), tolerance ±${LOUDNESS_TOLERANCE_DB} dB. The manifest says: "${s.manifest.loudness}". RMS is not K-weighted loudness, so filtered stimuli such as low-pass anchors can differ in RMS even when their BS.1770 loudness matches.`),
        h('div', { class: 'table-wrap' }, h('table', { class: 'data' },
          h('thead', null, h('tr', null, h('th', null, 'Trial'), h('th', { class: 'num' }, 'Reference RMS'), h('th', { class: 'num' }, 'Largest |difference|'), h('th', null, 'Status'), h('th', null, 'Differences'))),
          h('tbody', null, rows.length ? rows : h('tr', null, h('td', { colspan: '5' }, 'No trial was completed.'))))));
    }

    function downloadResults() {
      const s = ui.session;
      if (!s || !s.results) return;
      const json = JSON.stringify(s.results, null, 2);
      const blob = new Blob([json + '\n'], { type: 'application/json' });
      const url = URL.createObjectURL(blob);
      const a = h('a', { href: url, download: `zeq-listening-${s.manifest.type}-${slugify(s.listener)}-${localStamp(new Date(s.startIso))}.json` });
      a.style.display = 'none';
      doc.body.append(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 10000);
      s.exported = true;
      announce('Results downloaded.');
    }

    function newSession() {
      const s = ui.session;
      if (s && !s.exported && !window.confirm('The results of this session have not been downloaded. Start a new session anyway?')) return;
      ui.session = null;
      disposeTrial();
      $('listener').value = '';
      $('screen-results').replaceChildren();
      showScreen('setup');
      updateStart();
      $('listener').focus();
    }

    /* ---- keyboard ---- */

    function isTypingTarget(el) {
      if (!el || !el.tagName) return false;
      if (el.isContentEditable) return true;
      const tag = el.tagName;
      if (tag === 'TEXTAREA' || tag === 'SELECT') return true;
      if (tag !== 'INPUT') return false;
      return !['checkbox', 'radio', 'button', 'submit', 'reset', 'range', 'file'].includes(el.type);
    }

    function onKeyDown(e) {
      if (ui.screen !== 'test' || e.ctrlKey || e.metaKey || e.altKey) return;
      if (isTypingTarget(e.target)) return;
      const t = ui.trial;
      if (!t || !t.player || t.done) return;
      const key = e.key;
      if (key === ' ' || key === 'Spacebar') {
        e.preventDefault();
        if (!e.repeat) togglePlay();
        return;
      }
      if (e.repeat) return;
      const k = key.length === 1 ? key.toLowerCase() : key;
      if (k === 'l') { e.preventDefault(); toggleLoop(); return; }
      if (t.kind === 'abx') {
        if (k === 'a' || k === 'b' || k === 'x') { e.preventDefault(); abxSelect(k.toUpperCase()); }
        return;
      }
      if (k === 'r') { e.preventDefault(); mushraSelect(0); return; }
      if (/^[1-9]$/.test(k) && Number(k) <= t.conditions.length) { e.preventDefault(); mushraSelect(Number(k)); }
    }

    function onKeyUp(e) {
      // During a trial a focused button would otherwise "click" on the space bar, which is play/stop there.
      const t = ui.trial;
      if (ui.screen !== 'test' || !t || t.done || !t.player) return;
      if ((e.key === ' ' || e.key === 'Spacebar') && !isTypingTarget(e.target)) e.preventDefault();
    }

    /* ---- wiring ---- */

    window.__zeqLoadFiles = (fileList, options) => loadFiles(Array.from(fileList || []), options || {});

    $('btn-folder').addEventListener('click', () => $('pick-folder').click());
    $('btn-files').addEventListener('click', () => $('pick-files').click());
    for (const id of ['pick-folder', 'pick-files']) {
      const input = $(id);
      input.addEventListener('change', () => {
        const files = Array.from(input.files || []);
        input.value = '';
        window.__zeqLoadFiles(files);
      });
    }
    $('listener').addEventListener('input', updateStart);
    $('btn-start').addEventListener('click', startSession);
    doc.addEventListener('keydown', onKeyDown, true);
    doc.addEventListener('keyup', onKeyUp, true);
    window.addEventListener('beforeunload', (e) => {
      const s = ui.session;
      if (s && (!s.finished || !s.exported)) {
        e.preventDefault();
        e.returnValue = '';
      }
    });
    $('app-version').textContent = APP_VERSION;
    updateStart();
  }

  return {
    APP_VERSION,
    HIDDEN_REFERENCE_ID,
    LOUDNESS_TOLERANCE_DB,
    QUALITY_SCALE,
    qualityLabel,
    basenameOf,
    dirnameOf,
    isAbsolutePath,
    normalizeRelPath,
    relativePathOfFile,
    buildFileIndex,
    findManifests,
    resolveFileRef,
    resolveManifestFiles,
    jsonErrorOffset,
    parseManifestText,
    validateManifest,
    parseWavHeader,
    readWavHeader,
    checkTrialAudio,
    rmsOfChannels,
    toDb,
    loudnessCheck,
    computePeaks,
    randomInt,
    shuffle,
    randomAorB,
    lgamma,
    regularizedBeta,
    studentTCdf,
    studentTQuantile,
    binomialTailP,
    minCorrectForSignificance,
    meanConfidenceInterval,
    abxTrialStats,
    summarizeAbx,
    summarizeMushra,
    mushraPostScreening,
    buildResultsDocument,
    formatP,
    formatClock,
    formatDb,
    slugify,
    rampValueAt,
    Player,
    startApp,
  };
});
