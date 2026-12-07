// Agent notifications (the MCP tool notify): a short queue in memory, newest last. The device shows each one as a
// card and keeps a badge with the number not yet seen; a tap on the badge pages through them. Missed ones (device
// offline, or shown while nobody looked) are sent again after the next hello. The queue is not written to disk:
// what an agent tells the owner stays in the relay's memory only and is never logged.
export type Priority = "low" | "normal" | "high";
export type Notice = { id: number; title: string; body: string; priority: Priority; at: number; seen: boolean };

export const PRIORITIES: Priority[] = ["low", "normal", "high"];
export const asPriority = (p: unknown): Priority => (PRIORITIES.includes(p as Priority) ? p as Priority : "normal");

export class Notices {
  private list: Notice[] = [];
  private n = 0;
  private keep: number;
  constructor(keep = 20) { this.keep = Math.max(1, keep); }

  add(title: string, body: string, priority: Priority, now = Date.now()): Notice {
    const n: Notice = { id: ++this.n, title: title.trim().slice(0, 80), body: body.trim().slice(0, 400), priority, at: now, seen: false };
    this.list.push(n);
    if (this.list.length > this.keep) this.list.splice(0, this.list.length - this.keep);
    return n;
  }
  seen(id: number): boolean { const n = this.list.find(x => x.id === id); if (!n || n.seen) return false; n.seen = true; return true; }
  seenAll() { for (const n of this.list) n.seen = true; }
  unseen(): Notice[] { return this.list.filter(n => !n.seen); }
  recent(limit = 10): Notice[] { return this.list.slice(-limit).reverse(); }
}
