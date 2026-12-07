// A small pool of speech helpers, so devices do not wait for each other. A request carries the device it is for (the key):
//   exclusive (Hex): one request per helper at a time (a Hex helper answers a second one with 429 "queue-full"). A
//     request takes a free helper, the one the device used last when it is free; when every helper is busy it waits for
//     the first one to come free, in order.
//   shared (speechd): a helper queues its own jobs. A request goes to the helper already working for this device (its
//     sentences stay on one helper and leave the others to other devices), else to an idle one, else to the least busy.
export type Lease<W> = { worker: W; index: number; release(): void };

export class Lanes<W> {
  readonly workers: W[];
  private load: number[];
  private keys: Map<string, number>[];          // per helper: requests in flight per device
  private last = new Map<string, number>();     // the helper each device used last
  private waiting: { key: string; resolve(l: Lease<W>): void; reject(e: unknown): void; signal?: AbortSignal; onAbort?(): void }[] = [];
  private exclusive: boolean;
  constructor(workers: W[], exclusive: boolean) {
    if (!workers.length) throw new Error("a pool needs at least one helper");
    this.workers = workers; this.exclusive = exclusive;
    this.load = workers.map(() => 0); this.keys = workers.map(() => new Map());
  }
  get size() { return this.workers.length; }
  busy(): number[] { return [...this.load]; }

  private choose(key: string): number {
    const n = this.workers.length, last = this.last.get(key);
    if (!this.exclusive) {
      for (let i = 0; i < n; i++) if (this.keys[i].has(key)) return i;
    }
    if (last !== undefined && this.load[last] === 0) return last;
    const idle = this.load.findIndex(x => x === 0);
    if (idle >= 0) return idle;
    if (this.exclusive) return -1;
    let best = 0;
    for (let i = 1; i < n; i++) if (this.load[i] < this.load[best]) best = i;
    return best;
  }
  private take(i: number, key: string): Lease<W> {
    this.load[i]++; this.keys[i].set(key, (this.keys[i].get(key) ?? 0) + 1); this.last.set(key, i);
    let done = false;
    return { worker: this.workers[i], index: i, release: () => {
      if (done) return; done = true;
      this.load[i]--;
      const k = (this.keys[i].get(key) ?? 1) - 1;
      if (k > 0) this.keys[i].set(key, k); else this.keys[i].delete(key);
      this.wake();
    } };
  }
  private wake() {
    while (this.waiting.length) {
      const i = this.load.findIndex(x => x === 0);
      if (i < 0) return;
      const w = this.waiting.shift()!;
      if (w.onAbort) w.signal?.removeEventListener("abort", w.onAbort);
      w.resolve(this.take(i, w.key));
    }
  }

  // A helper for this device's request. Release the lease when the request is done (also when it failed).
  acquire(key: string, signal?: AbortSignal): Promise<Lease<W>> {
    if (signal?.aborted) return Promise.reject(signal.reason ?? new Error("aborted"));
    const i = this.choose(key);
    if (i >= 0) return Promise.resolve(this.take(i, key));
    return new Promise((resolve, reject) => {
      const w: (typeof this.waiting)[number] = { key, resolve, reject, signal };
      if (signal) {
        w.onAbort = () => { this.waiting = this.waiting.filter(x => x !== w); reject(signal.reason ?? new Error("aborted")); };
        signal.addEventListener("abort", w.onAbort, { once: true });
      }
      this.waiting.push(w);
    });
  }
}

// How many helpers: the configured number, or one per device (at most 4) for 0.
export const poolSize = (configured: number, devices: number) => configured > 0 ? configured : Math.max(1, Math.min(4, devices));
