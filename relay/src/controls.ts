// Device controls can take effect even if the reply is lost. Never retry them on reconnect.
export type Control =
  | { kind: "alarm"; op: "set"; time: string; label: string }
  | { kind: "alarm"; op: "cancel"; time: string }
  | { kind: "timer"; op: "set"; secs: number }
  | { kind: "timer"; op: "cancel" }
  | { kind: "matter_switch"; name: string; on: boolean }
  | { kind: "volume"; op: "set" | "up" | "down"; level: number };

export type ControlResult =
  | { result: "ok"; level?: number }
  | { result: "full" | "invalid" | "failed" | "legacy" | "unconfirmed" };

type Pending = { command: Control; finish: (reply: ControlResult) => void };

export class DeviceControls {
  private supported = false;
  private switches: string[] = [];
  private next = 1;
  private pending = new Map<number, Pending>();

  hello(proto: unknown, switches: unknown) {
    this.supported = typeof proto === "number" && Number.isInteger(proto) && proto >= 6;
    this.updateSwitches(switches);
  }

  // A malformed replacement revokes the old list too. A removed alias may already have changed hands.
  updateSwitches(list: unknown) {
    this.switches = this.supported && Array.isArray(list) && list.length <= 8 &&
      list.every(s => typeof s === "string" && /^[a-z0-9][a-z0-9-]{0,31}$/.test(s)) &&
      new Set(list).size === list.length ? list : [];
  }

  matterSwitches(): readonly string[] {
    return this.switches;
  }

  disconnect() {
    this.supported = false;
    this.switches = [];
    for (const p of this.pending.values()) p.finish({ result: "unconfirmed" });
  }

  async request(command: Control, send: (msg: object) => void): Promise<ControlResult> {
    if (command.kind === "matter_switch" && !this.switches.includes(command.name)) return { result: "invalid" };
    const { kind, ...body } = command;
    if (!this.supported) {
      send({ [kind]: body });
      return { result: "legacy" };
    }
    const id = this.next;
    this.next = id === 0x7fffffff ? 1 : id + 1;
    return new Promise(resolve => {
      const finish = (reply: ControlResult) => {
        clearTimeout(timeout);
        this.pending.delete(id);
        resolve(reply);
      };
      const timeout = setTimeout(() => finish({ result: "unconfirmed" }), kind === "matter_switch" ? 12000 : 3000);
      this.pending.set(id, { command, finish });
      send({ [kind]: { ...body, id } });
    });
  }

  receive({ id, result, level }: Record<string, unknown>) {
    if (typeof id !== "number") return;
    const p = this.pending.get(id);
    if (!p) return;
    if (result === "ok" && p.command.kind === "volume") {
      if (typeof level === "number" && Number.isInteger(level) && level >= 1 && level <= 10) p.finish({ result, level });
    } else if (result === "ok" || result === "invalid") {
      p.finish({ result });
    } else if (result === "failed" && (p.command.kind === "alarm" || p.command.kind === "matter_switch")) {
      p.finish({ result });
    } else if (result === "full" && p.command.kind === "alarm" && p.command.op === "set") {
      p.finish({ result });
    }
  }
}
