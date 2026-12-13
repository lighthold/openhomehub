// Device-side On/Off controller. The owner selects targets over USB, and the target's fabric ACL still applies.
#include "hub.h"
#if HUB_ENABLED
#include <Arduino.h>
#include <Preferences.h>
#include <Matter.h>
#include <app/server/Server.h>
#include <controller/InvokeInteraction.h>
#include <atomic>
#include "matter_accessory.h"
#include "trust.h"

void hub_thread_begin();
void hub_thread_command(const char* cmd);

namespace {
hub::Targets targets{};
bool changed;

bool save(const hub::Targets& next) {
  Preferences p;
  if (!p.begin("hub", false) || p.putBytes("targets1", &next, sizeof next) != sizeof next) return false;
  targets = next;
  changed = true;
  return true;
}

bool bind_target(hub::Target& target) {
  if (!matter_available()) return false;
  esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
  auto* fabric = chip::Server::GetInstance().GetFabricTable().FindFabricWithIndex(target.fabricIndex);
  if (!fabric || fabric->GetNodeId() == target.node) return false;
  target.fabricId = fabric->GetCompressedFabricId();
  target.localNode = fabric->GetNodeId();
  return true;
}

// One in flight, even if the relay goes away. An old CASE callback must never act on the next request.
struct Request {
  enum State { Idle, Connecting, Accepted, Failed };
  std::atomic<State> state{Idle};
  std::atomic<bool> cancelled{false};
  int id;
  uint32_t since;
  bool on;
  uint16_t endpoint;

  static void failed(void*, const chip::ScopedNodeId&, CHIP_ERROR) { current().state = Failed; }

  static void connected(void*, chip::Messaging::ExchangeManager& exchange, const chip::SessionHandle& session) {
    auto& req = current();
    if (req.cancelled || uint32_t(millis() - req.since) > 8000) { req.state = Failed; return; }
    auto accepted = [](const auto&, const chip::app::StatusIB& status, const auto&) {
      current().state = status.mStatus == chip::Protocols::InteractionModel::Status::Success ? Accepted : Failed;
    };
    auto rejected = [](CHIP_ERROR) { current().state = Failed; };
    using namespace chip::app::Clusters::OnOff::Commands;
    auto send = [&](const auto& command) {
      return chip::Controller::InvokeCommandRequest(&exchange, session, req.endpoint, command, accepted, rejected);
    };
    if ((req.on ? send(On::Type{}) : send(Off::Type{})) != CHIP_NO_ERROR) req.state = Failed;
  }
  chip::Callback::Callback<chip::OnDeviceConnected> ready{connected, this};
  chip::Callback::Callback<chip::OnDeviceConnectionFailure> failure{failed, this};

  static Request& current() { static Request request; return request; }
};
}

void hub_begin() {
  Preferences p;
  if (p.begin("hub", true)) {
    hub::Targets saved{};
    if (p.getBytesLength("targets1") == sizeof saved && p.getBytes("targets1", &saved, sizeof saved) == sizeof saved) {
      for (const auto& t : saved.slots) {
        if (!t.name[hub::kName] && hub::valid_name(t.name) && chip::IsOperationalNodeId(t.node) &&
            t.fabricIndex && t.endpoint && t.endpoint != 0xffff) targets.add(t);
      }
    }
    p.end();
  }
  changed = true;
  hub_thread_begin();
}

bool hub_revoke() {
  hub_disconnected();
  targets = {};
  changed = true;
  Preferences p;
  return p.begin("hub", false) && (!p.isKey("targets1") || p.remove("targets1"));
}

const hub::Targets& hub_targets() {
  static const hub::Targets empty{};
  return trust_paired() ? targets : empty;
}
bool hub_targets_changed() { bool was = changed; changed = false; return was; }

bool hub_switch(const char* name, bool on, int id) {
  auto& r = Request::current();
  auto* target = targets.find(name);
  if ((id && !trust_paired()) || !target || !matter_available() || r.state != Request::Idle) return false;
  esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
  auto& server = chip::Server::GetInstance();
  auto* fabric = server.GetFabricTable().FindFabricWithIndex(target->fabricIndex);
  // Fabric indices can be reused after removal. Match both the fabric and this controller's node.
  if (!fabric || fabric->GetCompressedFabricId() != target->fabricId || fabric->GetNodeId() != target->localNode) return false;
  r.id = id;
  r.on = on;
  r.endpoint = target->endpoint;
  r.since = millis();
  r.cancelled = false;
  r.state = Request::Connecting;
  server.GetCASESessionManager()->FindOrEstablishSession(chip::ScopedNodeId(target->node, target->fabricIndex),
                                                        &r.ready, &r.failure);
  return true;
}

void hub_disconnected() {
  auto& r = Request::current();
  if (r.id) r.cancelled = true;
}

bool hub_result(int& id, bool& ok) {
  auto& r = Request::current();
  auto state = r.state.load();
  if (state == Request::Connecting || state == Request::Idle) return false;
  id = r.id;
  ok = state == Request::Accepted;
  r.state = Request::Idle;
  if (!id) Serial.println(ok ? "[hub] accepted" : "[hub] unconfirmed");
  return id && !r.cancelled;
}

void hub_serial(const char* command) {
  if (!strncmp(command, "THREAD ", 7)) { hub_thread_command(command + 7); return; }
  const char* op = command + 4;
  if (!strcmp(op, "STATUS")) {
    unsigned count = 0;
    for (const auto& t : targets.slots) if (*t.name) count++;
    Serial.printf("[hub] %u targets, Matter %s\n", count, matter_commissioned() ? "commissioned" : "not commissioned");
    if (matter_available()) {
      esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
      for (const auto& fabric : chip::Server::GetInstance().GetFabricTable())
        Serial.printf("[hub] fabric index %u\n", (unsigned)fabric.GetFabricIndex());
    }
    return;
  }
  if (!strncmp(op, "ON ", 3) || !strncmp(op, "OFF ", 4)) {
    bool on = op[1] == 'N';
    if (!hub_switch(op + (on ? 3 : 4), on, 0)) Serial.println("[hub] refused or busy");
    return;
  }
  if (Request::current().state != Request::Idle) { Serial.println("[hub] busy"); return; }
  hub::Targets next = targets;
  bool ok = false;
  if (!strncmp(op, "ADD ", 4)) {
    hub::Target t{};
    ok = hub::parse_target(op + 4, t) && bind_target(t) && next.add(t);
  } else if (!strncmp(op, "REMOVE ", 7)) {
    if (auto* t = next.find(op + 7)) { *t = {}; ok = true; }
  } else if (!strcmp(op, "CLEAR")) {
    next = {};
    ok = true;
  }
  Serial.println(ok && save(next) ? "[hub] saved" : "[hub] unchanged");
}
#endif
