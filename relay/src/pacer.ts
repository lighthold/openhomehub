// Speech goes to the device about as fast as it plays, plus a fixed head start. The device's buffer then never holds
// more than that head start, so a tap (or a barge-in) silences it almost at once, and the relay can tell when the
// last sound has actually been heard.

export type PacerOptions = {
  frameBytes: number;   // largest WebSocket frame; the ESP32 client drops frames over about 15 KB
  leadMs: number;       // how far ahead of real time the device may be (its own jitter buffer waits for 500 ms)
  bytesPerMs: number;   // PCM bytes per millisecond of sound
  tickMs: number;       // how often queued frames are released
};

export class SpeechPacer {
  private frames: Uint8Array[] = [];
  private runStart = 0;                                  // Date.now() when this stretch of speech began; 0 between stretches
  private runBytes = 0;                                  // bytes sent since runStart
  private ticker: ReturnType<typeof setInterval> | null = null;

  private readonly opts: PacerOptions;
  private readonly send: (frame: Uint8Array) => void;
  private readonly drained: () => void;

  // send: hands one frame to the socket. drained: called each time the last queued frame has gone out.
  constructor(opts: PacerOptions, send: (frame: Uint8Array) => void, drained: () => void) {
    this.opts = opts;
    this.send = send;
    this.drained = drained;
  }

  get busy(): boolean { return this.frames.length > 0; }

  // Splits `pcm` into frames and starts releasing them.
  add(pcm: Uint8Array) {
    for (let at = 0; at < pcm.byteLength; at += this.opts.frameBytes) this.frames.push(pcm.subarray(at, at + this.opts.frameBytes));
    if (!this.runStart) {
      this.runStart = Date.now();
      this.runBytes = 0;
    }
    this.ticker ??= setInterval(() => this.release(), this.opts.tickMs);
    this.release();
  }

  // Forgets everything not yet sent.
  clear() {
    this.frames = [];
    this.runStart = 0;
    this.stopTicker();
  }

  // Starts the next stretch on a fresh clock.
  resetClock() { this.runStart = 0; }

  queuedMs(): number {
    const bytes = this.frames.reduce((sum, f) => sum + f.byteLength, 0);
    return Math.round(bytes / this.opts.bytesPerMs);
  }

  // Resolves `marginMs` after everything queued so far should have finished playing on the device.
  heard(marginMs: number): Promise<void> {
    return new Promise(resolve => {
      const wait = () => {
        if (this.frames.length) return void setTimeout(wait, this.opts.tickMs);
        const endsAt = this.runStart ? this.runStart + this.runBytes / this.opts.bytesPerMs : 0;
        setTimeout(resolve, Math.max(0, endsAt - Date.now()) + marginMs);
      };
      wait();
    });
  }

  private release() {
    const budget = (Date.now() - this.runStart + this.opts.leadMs) * this.opts.bytesPerMs;
    while (this.frames.length && this.runBytes + this.frames[0].byteLength <= budget) {
      const frame = this.frames.shift()!;
      this.runBytes += frame.byteLength;
      this.send(frame);
    }
    if (this.frames.length) return;
    this.stopTicker();
    // A pause between sentences: if the device has already played everything, the next sentence starts a new clock,
    // so the head start does not build up.
    if (Date.now() - this.runStart > this.runBytes / this.opts.bytesPerMs) this.runStart = 0;
    this.drained();
  }

  private stopTicker() {
    if (this.ticker) clearInterval(this.ticker);
    this.ticker = null;
  }
}
