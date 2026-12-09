// The relay on the LAN by name: a DNS-SD service _openhomehub._tcp, so a device without a relay address finds it
// (firmware pairing.cpp asks for it over multicast DNS and connects to the address it resolves to, never to a .local
// name). TXT: v (the protocol, device.ts PROTOCOL), path (the WebSocket), pair (the pairing socket, pairing.ts) and id
// (the fingerprint of the relay's identity key), so a paired device that lost the relay's address recognises its own
// relay among several before it checks the relay's signature.
// macOS registers it with its own mDNSResponder through `dns-sd -R` as a child process (no npm package and no second
// responder on port 5353): the service lives exactly as long as that process, so stop() kills it, and a child that
// dies is started again with a growing wait (1 s to 60 s). Elsewhere (no /usr/bin/dns-sd) nothing is advertised and
// devices need the relay's address in their setup page.
import { spawn as nodeSpawn } from "node:child_process";
import { existsSync } from "node:fs";

export const SERVICE = "_openhomehub._tcp";
export const DNS_SD = "/usr/bin/dns-sd";
export type Child = { on(ev: "exit", f: (code: number | null) => void): unknown; on(ev: "error", f: (e: Error) => void): unknown; kill(): unknown };
export type Spawner = (cmd: string, args: string[]) => Child;

export type AdvertOptions = {
  name: string; port: number; txt: Record<string, string>;
  log(ev: object): void;
  spawn?: Spawner; available?: () => boolean; retryMs?: number; maxRetryMs?: number;
};

// dns-sd -R <name> <type> <domain> <port> [key=value ...]
export function advertArgs(name: string, port: number, txt: Record<string, string>): string[] {
  return ["-R", name, SERVICE, "local", String(port), ...Object.entries(txt).map(([k, v]) => `${k}=${v}`)];
}

export class Advert {
  private child: Child | null = null;
  private timer: ReturnType<typeof setTimeout> | null = null;
  private wait: number;
  private stopped = true;
  private o: AdvertOptions;
  constructor(o: AdvertOptions) { this.o = o; this.wait = o.retryMs ?? 1000; }

  start(): boolean {
    const available = this.o.available ?? (() => process.platform === "darwin" && existsSync(DNS_SD));
    if (!available()) { this.o.log({ ev: "advert_unavailable", why: "no dns-sd" }); return false; }
    this.stopped = false;
    this.run();
    return true;
  }

  private run() {
    if (this.stopped) return;
    const spawn = this.o.spawn ?? ((cmd: string, args: string[]) => nodeSpawn(cmd, args, { stdio: "ignore" }));
    const startedAt = Date.now();
    let child: Child;
    try { child = spawn(DNS_SD, advertArgs(this.o.name, this.o.port, this.o.txt)); }
    catch (e) { this.o.log({ ev: "advert_failed", err: (e as Error).message.slice(0, 120) }); this.retry(); return; }
    this.child = child;
    this.o.log({ ev: "advert_started", service: SERVICE, port: this.o.port });
    let over = false;
    const ended = (why: object) => {
      if (over) return;
      over = true;
      if (this.child === child) this.child = null;
      if (this.stopped) return;
      this.o.log({ ev: "advert_ended", ...why });
      if (Date.now() - startedAt > 60_000) this.wait = this.o.retryMs ?? 1000;   // it ran a while: start again soon
      this.retry();
    };
    child.on("exit", code => ended({ code }));
    child.on("error", e => ended({ err: e.message.slice(0, 120) }));
  }

  private retry() {
    if (this.stopped || this.timer) return;
    const wait = this.wait;
    this.wait = Math.min(this.wait * 2, this.o.maxRetryMs ?? 60_000);
    this.timer = setTimeout(() => { this.timer = null; this.run(); }, wait);
  }

  running(): boolean { return !!this.child; }

  stop() {
    this.stopped = true;
    if (this.timer) clearTimeout(this.timer);
    this.timer = null;
    const c = this.child;
    this.child = null;
    if (c) { try { c.kill(); } catch { /* gone */ } this.o.log({ ev: "advert_stopped" }); }
  }
}
