// Whisper log-mel features for Smart Turn (smartturn.ts): 16 kHz audio in, 80 mel bands x 800 frames out (8 s).
//
// This reproduces what Smart Turn's reference inference does with Hugging Face's WhisperFeatureExtractor
// (chunk_length=8, do_normalize=True), written from the published algorithm:
//   1. keep the last 8 s of the turn, zero-pad at the front to exactly 128000 samples;
//   2. normalise the whole 8 s to zero mean and unit variance (the padding included, as the reference does);
//   3. STFT: periodic Hann window of 400 samples, hop 160, centred frames with reflect padding (801 frames);
//   4. power spectrum (201 bins) through 80 Slaney-style mel filters (0 to 8 kHz, Slaney area normalisation);
//   5. log10 with a floor of 1e-10, drop the last frame, clamp to (max - 8), then (x + 4) / 4.
// test/mel.test.ts checks the output against values the Python extractor produced.
export const SAMPLE_RATE = 16000;
export const N_SAMPLES = 8 * SAMPLE_RATE;              // 128000
export const N_FFT = 400, HOP = 160, N_MELS = 80, N_FRAMES = N_SAMPLES / HOP;   // 800 frames kept
const N_BINS = N_FFT / 2 + 1;                          // 201

// Slaney mel scale (linear below 1 kHz, logarithmic above).
const MIN_LOG_HZ = 1000, MIN_LOG_MEL = 15, LOGSTEP = 27 / Math.log(6.4);
const hzToMel = (f: number) => f >= MIN_LOG_HZ ? MIN_LOG_MEL + Math.log(f / MIN_LOG_HZ) * LOGSTEP : 3 * f / 200;
const melToHz = (m: number) => m >= MIN_LOG_MEL ? MIN_LOG_HZ * Math.exp((m - MIN_LOG_MEL) / LOGSTEP) : 200 * m / 3;

// filters[mel * N_BINS + bin]; each filter keeps its first and last non-zero bin for a short inner loop.
function melFilters(): { w: Float64Array; lo: Int32Array; hi: Int32Array } {
  const mMin = hzToMel(0), mMax = hzToMel(SAMPLE_RATE / 2);
  const f = Array.from({ length: N_MELS + 2 }, (_, i) => melToHz(mMin + (mMax - mMin) * i / (N_MELS + 1)));
  const w = new Float64Array(N_MELS * N_BINS), lo = new Int32Array(N_MELS), hi = new Int32Array(N_MELS);
  for (let m = 0; m < N_MELS; m++) {
    const enorm = 2 / (f[m + 2] - f[m]);
    lo[m] = N_BINS; hi[m] = -1;
    for (let b = 0; b < N_BINS; b++) {
      const hz = b * (SAMPLE_RATE / 2) / (N_BINS - 1);
      const down = (hz - f[m]) / (f[m + 1] - f[m]), up = (f[m + 2] - hz) / (f[m + 2] - f[m + 1]);
      const v = Math.max(0, Math.min(down, up)) * enorm;
      w[m * N_BINS + b] = v;
      if (v > 0) { lo[m] = Math.min(lo[m], b); hi[m] = Math.max(hi[m], b); }
    }
  }
  return { w, lo, hi };
}

// A mixed-radix complex FFT for N = 400 = 5 * 5 * 2^4 (recursive decimation in time, precomputed twiddles).
const FACTORS = [5, 5, 2, 2, 2, 2];
const COS = new Float64Array(N_FFT), SIN = new Float64Array(N_FFT);
for (let k = 0; k < N_FFT; k++) { COS[k] = Math.cos(2 * Math.PI * k / N_FFT); SIN[k] = -Math.sin(2 * Math.PI * k / N_FFT); }
const C5 = Float64Array.from({ length: 25 }, (_, i) => Math.cos(2 * Math.PI * (Math.floor(i / 5) * (i % 5)) / 5));
const S5 = Float64Array.from({ length: 25 }, (_, i) => -Math.sin(2 * Math.PI * (Math.floor(i / 5) * (i % 5)) / 5));
const TR = new Float64Array(5), TI = new Float64Array(5);
function fftRec(re: Float64Array, im: Float64Array, inOff: number, stride: number, n: number, fi: number,
                outRe: Float64Array, outIm: Float64Array, outOff: number) {
  if (n === 1) { outRe[outOff] = re[inOff]; outIm[outOff] = im[inOff]; return; }
  const p = FACTORS[fi], m = n / p, tw = N_FFT / n;
  for (let q = 0; q < p; q++) fftRec(re, im, inOff + q * stride, stride * p, m, fi + 1, outRe, outIm, outOff + q * m);
  // Each combine step reads its p inputs for bin k before it writes the p outputs, so it works in place.
  if (p === 2) {
    for (let k = 0; k < m; k++) {
      const i0 = outOff + k, i1 = i0 + m, t = k * tw;
      const a = outRe[i1], b = outIm[i1], xr = a * COS[t] - b * SIN[t], xi = a * SIN[t] + b * COS[t];
      const ur = outRe[i0], ui = outIm[i0];
      outRe[i0] = ur + xr; outIm[i0] = ui + xi; outRe[i1] = ur - xr; outIm[i1] = ui - xi;
    }
    return;
  }
  for (let k = 0; k < m; k++) {                        // radix 5
    for (let q = 0; q < 5; q++) {
      const i = outOff + q * m + k, t = q * k * tw;      // q * k * tw < N: no wrap-around
      const a = outRe[i], b = outIm[i];
      TR[q] = a * COS[t] - b * SIN[t]; TI[q] = a * SIN[t] + b * COS[t];
    }
    for (let s = 0; s < 5; s++) {
      let sr = 0, si = 0;
      for (let q = 0; q < 5; q++) { const c = C5[q * 5 + s], d = S5[q * 5 + s]; sr += TR[q] * c - TI[q] * d; si += TR[q] * d + TI[q] * c; }
      outRe[outOff + s * m + k] = sr; outIm[outOff + s * m + k] = si;
    }
  }
}
function fft(re: Float64Array, im: Float64Array, outRe: Float64Array, outIm: Float64Array) {
  fftRec(re, im, 0, 1, N_FFT, 0, outRe, outIm, 0);
}

const HANN = Float64Array.from({ length: N_FFT }, (_, i) => 0.5 - 0.5 * Math.cos(2 * Math.PI * i / N_FFT));   // periodic
let FILTERS: ReturnType<typeof melFilters> | null = null;

// The last 8 s of `audio` (floats, -1..1), front-padded with zeros, as Float32Array(80 * 800), row-major [mel][frame].
export function logMel(audio: Float32Array): Float32Array {
  FILTERS ??= melFilters();
  const { w, lo, hi } = FILTERS;
  const x = new Float64Array(N_SAMPLES);
  const src = audio.length > N_SAMPLES ? audio.subarray(audio.length - N_SAMPLES) : audio;
  x.set(src, N_SAMPLES - src.length);
  let mean = 0; for (let i = 0; i < N_SAMPLES; i++) mean += x[i]; mean /= N_SAMPLES;
  let v = 0; for (let i = 0; i < N_SAMPLES; i++) { const d = x[i] - mean; v += d * d; } v /= N_SAMPLES;
  const sd = Math.sqrt(v + 1e-7);
  for (let i = 0; i < N_SAMPLES; i++) x[i] = (x[i] - mean) / sd;

  const half = N_FFT / 2, out = new Float32Array(N_MELS * N_FRAMES);
  const fr = new Float64Array(N_FFT), fim = new Float64Array(N_FFT), or = new Float64Array(N_FFT), oi = new Float64Array(N_FFT);
  const firstReal = N_SAMPLES - src.length;
  const powA = new Float64Array(N_BINS), powB = new Float64Array(N_BINS);
  const fill = (t: number, dst: Float64Array) => {
    const start = t * HOP - half;                        // centred frame
    for (let i = 0; i < N_FFT; i++) {
      let j = start + i;
      if (j < 0) j = -j; else if (j >= N_SAMPLES) j = 2 * (N_SAMPLES - 1) - j;   // reflect padding
      dst[i] = x[j] * HANN[i];
    }
  };
  const melRow = (p: Float64Array) => {
    const row = new Float64Array(N_MELS);
    for (let m = 0; m < N_MELS; m++) {
      let s = 0;
      for (let b = lo[m]; b <= hi[m]; b++) s += w[m * N_BINS + b] * p[b];
      row[m] = Math.log10(Math.max(1e-10, s));
    }
    return row;
  };
  // Frames wholly inside the constant padding all have the same spectrum: computed once.
  const isConst = (t: number) => t * HOP - half >= 0 && t * HOP - half + N_FFT <= firstReal;
  const rows: Float64Array[] = new Array(N_FRAMES), todo: number[] = [];
  let shared = -1;
  for (let t = 0; t < N_FRAMES; t++) {
    if (!isConst(t)) todo.push(t);
    else if (shared < 0) { shared = t; todo.push(t); }
  }
  // Two real frames per complex transform: frame a in the real part, frame b in the imaginary part.
  for (let i = 0; i < todo.length; i += 2) {
    const a = todo[i], b = todo[i + 1];
    fill(a, fr);
    if (b !== undefined) fill(b, fim); else fim.fill(0);
    fft(fr, fim, or, oi);
    for (let k = 0; k < N_BINS; k++) {                  // X_a[k] = (Z[k] + conj Z[N-k]) / 2, X_b[k] = (Z[k] - conj Z[N-k]) / 2i
      const nk = (N_FFT - k) % N_FFT;
      const ar = (or[k] + or[nk]) / 2, ai = (oi[k] - oi[nk]) / 2;
      const br = (oi[k] + oi[nk]) / 2, bi = (or[nk] - or[k]) / 2;
      powA[k] = ar * ar + ai * ai; powB[k] = br * br + bi * bi;
    }
    rows[a] = melRow(powA);
    if (b !== undefined) rows[b] = melRow(powB);
  }
  for (let t = 0; t < N_FRAMES; t++) if (isConst(t)) rows[t] = rows[shared];
  let max = -Infinity;
  const logs = new Float64Array(N_MELS * N_FRAMES);
  for (let t = 0; t < N_FRAMES; t++) for (let m = 0; m < N_MELS; m++) { const v = rows[t][m]; logs[m * N_FRAMES + t] = v; if (v > max) max = v; }
  for (let i = 0; i < logs.length; i++) out[i] = (Math.max(logs[i], max - 8) + 4) / 4;
  return out;
}
