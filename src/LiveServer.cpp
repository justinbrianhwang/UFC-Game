#include "LiveServer.h"
#include "FighterFactory.h"
#include "ReplayTrace.h"
#include "Version.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using SocketHandle = SOCKET;
static const SocketHandle kInvalidSocket = INVALID_SOCKET;
static int lastSocketError() { return WSAGetLastError(); }
static bool wouldBlock(int e) { return e == WSAEWOULDBLOCK; }
static void closeSocket(SocketHandle s) { closesocket(s); }
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketHandle = int;
static const SocketHandle kInvalidSocket = -1;
static int lastSocketError() { return errno; }
static bool wouldBlock(int e) { return e == EAGAIN || e == EWOULDBLOCK || e == EINTR; }
static void closeSocket(SocketHandle s) { ::close(s); }
#endif

namespace {
struct ProtocolError : std::runtime_error {
    std::string code;
    ProtocolError(std::string c, const std::string& message) : std::runtime_error(message), code(std::move(c)) {}
};
[[noreturn]] void reject(const std::string& code, const std::string& message) { throw ProtocolError(code, message); }

std::string hex64(std::uint64_t v) { char buf[17]; std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v)); return buf; }
std::uint64_t splitmix64(std::uint64_t x) {
    x += UINT64_C(0x9e3779b97f4a7c15);
    x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31);
}
json::Value errorBody(const std::string& code, const std::string& message) {
    json::Value e = json::Value::object();
    e.set("code", json::Value::string(code)); e.set("message", json::Value::string(message));
    return e;
}
std::string response(const json::Value& id, const json::Value& body) {
    json::Value r = json::Value::object();
    r.set("id", id); r.set("ok", json::Value::boolean(true));
    for (const auto& m : body.members()) r.set(m.first, m.second);
    return r.dump();
}
std::string errorResponse(const json::Value& id, const std::string& code, const std::string& message) {
    json::Value r = json::Value::object();
    r.set("id", id); r.set("ok", json::Value::boolean(false)); r.set("error", errorBody(code, message));
    return r.dump();
}
const json::Value& field(const json::Value& req, const char* key) {
    const json::Value* v = req.find(key);
    if (!v) reject("bad_request", std::string("Missing field: ") + key);
    return *v;
}
long long intField(const json::Value& req, const char* key, long long def, long long lo, long long hi) {
    const json::Value* v = req.find(key);
    if (!v || v->isNull()) return def;
    long long x;
    try { x = v->asInt(); } catch (const std::exception&) { reject("bad_request", std::string(key) + " must be an integer"); }
    if (x < lo || x > hi) reject("bad_request", std::string(key) + " out of range");
    return x;
}
std::string shortString(const json::Value* v, const char* what, std::size_t limit = 64) {
    if (!v || v->isNull()) return {};
    if (!v->isString()) reject("bad_request", std::string(what) + " must be a string");
    if (v->asString().size() > limit) reject("bad_request", std::string(what) + " is too long");
    return v->asString();
}
LiveController parseController(const std::string& spec) {
    LiveController c; c.spec = spec;
    if (spec == "external") return c;
    const std::string prefix = "native:";
    if (spec.compare(0, prefix.size(), prefix) != 0) reject("bad_request", "controller must be \"external\" or \"native:<Difficulty>[:adaptive]\"");
    std::string rest = spec.substr(prefix.size());
    const std::string suffix = ":adaptive";
    if (rest.size() > suffix.size() && rest.compare(rest.size() - suffix.size(), suffix.size(), suffix) == 0) {
        c.adaptive = true; rest.resize(rest.size() - suffix.size());
    }
    c.external = false;
    if (rest == "Easy") c.difficulty = Difficulty::Easy;
    else if (rest == "Normal") c.difficulty = Difficulty::Normal;
    else if (rest == "Hard") c.difficulty = Difficulty::Hard;
    else if (rest == "Champion") c.difficulty = Difficulty::Champion;
    else reject("bad_request", "Unknown native difficulty: " + rest);
    return c;
}
json::Value fighterJson(const FighterObservation& f) {
    json::Value d = json::Value::object();
    d.set("x", json::Value::number32(f.x)); d.set("facing", json::Value::integer(f.facing));
    d.set("health", json::Value::number32(f.health)); d.set("stamina", json::Value::number32(f.stamina));
    d.set("headDamage", json::Value::number32(f.headDamage)); d.set("bodyDamage", json::Value::number32(f.bodyDamage));
    d.set("legDamage", json::Value::number32(f.legDamage)); d.set("state", json::Value::integer(int(f.state)));
    d.set("phase", json::Value::integer(int(f.phase))); d.set("attack", json::Value::integer(int(f.attack)));
    d.set("phaseProgress", json::Value::number32(f.phaseProgress));
    d.set("specialCooldown", json::Value::number32(f.specialCooldown));
    d.set("knockdowns", json::Value::integer(f.knockdowns));
    return d;
}
json::Value resultJson(const MatchResult& r) {
    json::Value d = json::Value::object();
    d.set("over", json::Value::boolean(r.over)); d.set("winner", json::Value::integer(r.winner));
    d.set("method", json::Value::string(toString(r.method))); d.set("round", json::Value::integer(r.endRound));
    d.set("end_time", json::Value::number32(r.endTime)); d.set("seconds", json::Value::number32(r.totalSeconds));
    json::Value score = json::Value::array();
    score.push(json::Value::integer(r.score[0])); score.push(json::Value::integer(r.score[1]));
    d.set("score", score);
    return d;
}
json::Value eventJson(const MatchEvent& e) {
    json::Value d = json::Value::object();
    d.set("type", json::Value::integer(int(e.type))); d.set("fighter", json::Value::integer(e.fighter));
    d.set("text", json::Value::string(e.text)); d.set("attack", json::Value::integer(int(e.attack)));
    d.set("heavy", json::Value::boolean(e.heavy)); d.set("magnitude", json::Value::number32(e.magnitude));
    return d;
}
}  // namespace

// ------------------------------------------------------------------------------------------- helpers
std::string LiveProtocol::randomToken() {
    // 128 bits from the OS entropy source; tokens are never logged or written to traces.
    std::random_device rd;
    std::string out;
    for (int i = 0; i < 4; ++i) { char buf[9]; std::snprintf(buf, sizeof buf, "%08x", static_cast<unsigned>(rd())); out += buf; }
    return out;
}
json::Value advancedJson(const AdvancedObservation& a) {
    json::Value d = json::Value::object(), fighters = json::Value::array();
    d.set("position", json::Value::integer(int(a.position))); d.set("clinchControl", json::Value::number32(a.clinchControl));
    d.set("ground", json::Value::integer(int(a.ground))); d.set("top", json::Value::integer(a.top));
    d.set("submission", json::Value::integer(int(a.submission)));
    d.set("submissionAttacker", json::Value::integer(a.submissionAttacker));
    d.set("submissionProgress", json::Value::number32(a.submissionProgress));
    for (const auto& f : a.fighters) {
        json::Value x = json::Value::object();
        x.set("stance", json::Value::integer(int(f.stance)));
        x.set("stanceSwitchProgress", json::Value::number32(f.stanceSwitchProgress));
        x.set("cageDistance", json::Value::number32(f.cageDistance)); x.set("backToCage", json::Value::boolean(f.backToCage));
        x.set("attempt", json::Value::integer(int(f.attempt))); x.set("attemptProgress", json::Value::number32(f.attemptProgress));
        x.set("heldAction", json::Value::integer(int(f.heldAction))); x.set("heldProgress", json::Value::number32(f.heldProgress));
        x.set("recovery", json::Value::number32(f.recovery));
        fighters.push(x);
    }
    d.set("fighters", fighters);
    return d;
}
json::Value grapplingJson(const GrapplingStats& g) {
    json::Value d = json::Value::object();
    const auto i = [&](const char* k, int v) { d.set(k, json::Value::integer(v)); };
    const auto f = [&](const char* k, float v) { d.set(k, json::Value::number32(v)); };
    i("feints", g.feints); i("stance_switches", g.stanceSwitches); i("clinch_attempts", g.clinchAttempts);
    i("clinch_entries", g.clinchEntries); i("clinch_breaks", g.clinchBreaks); f("clinch_control_seconds", g.clinchControlSeconds);
    i("takedown_attempts", g.takedownAttempts); i("takedowns_landed", g.takedownsLanded);
    i("takedown_defense_attempts", g.takedownDefenseAttempts); i("takedowns_defended", g.takedownsDefended);
    f("ground_top_seconds", g.groundTopSeconds); f("ground_bottom_seconds", g.groundBottomSeconds);
    i("advances", g.advances); i("sweeps", g.sweeps); i("reversals", g.reversals); i("escapes", g.escapes);
    i("stand_ups", g.standUps); i("ground_strikes_attempted", g.groundStrikesAttempted);
    i("ground_strikes_landed", g.groundStrikesLanded); i("submission_attempts", g.submissionAttempts);
    i("submission_finishes", g.submissionFinishes); i("submission_escapes", g.submissionEscapes);
    f("max_submission_progress", g.maxSubmissionProgress); i("rejected_actions", g.rejectedActions);
    return d;
}
std::string base64(const std::vector<unsigned char>& data) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        const unsigned v = (data[i] << 16) | ((i + 1 < data.size() ? data[i + 1] : 0) << 8) | (i + 2 < data.size() ? data[i + 2] : 0);
        out += t[(v >> 18) & 63]; out += t[(v >> 12) & 63];
        out += i + 1 < data.size() ? t[(v >> 6) & 63] : '=';
        out += i + 2 < data.size() ? t[v & 63] : '=';
    }
    return out;
}
json::Value LiveProtocol::observationJson(const Observation& o) {
    json::Value d = json::Value::object(), fighters = json::Value::array();
    for (const auto& f : o.fighters) fighters.push(fighterJson(f));
    d.set("fighters", fighters); d.set("distance", json::Value::number32(o.distance));
    d.set("round", json::Value::integer(o.round)); d.set("maxRounds", json::Value::integer(o.maxRounds));
    d.set("roundTimeLeft", json::Value::number32(o.roundTimeLeft)); d.set("roundPhase", json::Value::integer(int(o.roundPhase)));
    d.set("over", json::Value::boolean(o.over)); d.set("winner", json::Value::integer(o.winner));
    d.set("method", json::Value::integer(int(o.method))); d.set("fightSeconds", json::Value::number32(o.fightSeconds));
    if (o.adv.ruleset == Ruleset::Advanced) d.set("advanced", advancedJson(o.adv));
    return d;
}
std::string LiveProtocol::stateHash(const LiveSession& s, const Observation& o) {
    return hex64(s.ruleset == Ruleset::Advanced ? hashObservationV2(o, &s.env->match().advanced()) : hashObservation(o));
}
json::Value LiveProtocol::statsJson(const FightEnv& env, int side) {
    const FightStatistics& s = env.match().stats(side);
    json::Value d = json::Value::object();
    d.set("damage_dealt", json::Value::number32(env.match().stats(1 - side).damageTaken()));
    d.set("damage_taken", json::Value::number32(s.damageTaken()));
    d.set("calculated_damage_dealt", json::Value::number32(s.damageDealt()));
    d.set("landed", json::Value::integer(s.landedStrikes())); d.set("attempts", json::Value::integer(s.totalStrikes()));
    d.set("knockdowns", json::Value::integer(s.knockdowns())); d.set("counters", json::Value::integer(s.counterHits()));
    d.set("perfect_dodges", json::Value::integer(s.perfectDodges()));
    if (env.match().advancedRules()) d.set("grappling", grapplingJson(s.grappling()));
    return d;
}
json::Value LiveProtocol::commandJson(const FighterCommand& c, bool advanced) {
    json::Value d = json::Value::object();
    d.set("moveDir", json::Value::number32(c.moveDir)); d.set("fastStep", json::Value::boolean(c.fastStep));
    d.set("guard", json::Value::boolean(c.guard)); d.set("slip", json::Value::boolean(c.slip));
    d.set("duck", json::Value::boolean(c.duck)); d.set("hasAttack", json::Value::boolean(c.hasAttack));
    d.set("attack", json::Value::integer(int(c.attack))); d.set("special", json::Value::boolean(c.special));
    if (advanced) {
        d.set("switchStance", json::Value::boolean(c.switchStance)); d.set("feint", json::Value::boolean(c.feint));
        d.set("grapple", json::Value::integer(int(c.grapple)));
    }
    return d;
}
// A command uses screen coordinates (moveDir -1 = left), exactly as stored in traces. All eight fields
// are required, booleans must be JSON booleans, attack an integer 0..10 and moveDir finite in [-1, 1].
// Advanced sessions additionally require switchStance, feint (booleans) and grapple (integer 0..12).
bool LiveProtocol::parseCommand(const json::Value& v, FighterCommand& out, std::string& error, bool advanced) {
    static const char* fields[] = {"moveDir", "fastStep", "guard", "slip", "duck", "hasAttack", "attack", "special",
                                   "switchStance", "feint", "grapple"};
    try {
        if (!v.isObject()) { error = "command must be an object"; return false; }
        for (const auto& m : v.members()) {
            bool known = false;
            for (int k = 0; k < (advanced ? 11 : 8); ++k) known |= m.first == fields[k];
            if (!known) { error = "unknown command field: " + m.first; return false; }
        }
        FighterCommand c;
        const double move = v.at("moveDir").asDouble();
        if (!std::isfinite(move) || move < -1.0 || move > 1.0) { error = "moveDir must be finite and in [-1, 1]"; return false; }
        c.moveDir = static_cast<float>(move);
        c.fastStep = v.at("fastStep").asBool(); c.guard = v.at("guard").asBool(); c.slip = v.at("slip").asBool();
        c.duck = v.at("duck").asBool(); c.hasAttack = v.at("hasAttack").asBool(); c.special = v.at("special").asBool();
        const long long attack = v.at("attack").asInt();
        if (attack < 0 || attack >= static_cast<long long>(AttackType::Count)) { error = "attack must be an integer 0..10"; return false; }
        c.attack = static_cast<AttackType>(attack);
        if (advanced) {
            c.switchStance = v.at("switchStance").asBool(); c.feint = v.at("feint").asBool();
            const long long grapple = v.at("grapple").asInt();
            if (grapple < 0 || grapple >= static_cast<long long>(GrappleAction::Count)) { error = "grapple must be an integer 0..12"; return false; }
            c.grapple = static_cast<GrappleAction>(grapple);
        }
        out = c; return true;
    } catch (const std::exception& e) { error = e.what(); return false; }
}

// -------------------------------------------------------------------------------------------- protocol
LiveProtocol::LiveProtocol(LiveOptions options) : options_(std::move(options)) {}

void LiveProtocol::connectionOpened(int conn, double now) { conns_[conn] = Conn{false, now, {}}; }

void LiveProtocol::handle(int conn, const std::string& line, double now, std::vector<LiveOutgoing>& out) {
    if (!conns_.count(conn)) connectionOpened(conn, now);
    json::Value req; std::string error;
    if (line.size() > kLiveMaxMessageBytes) { out.push_back({conn, errorResponse(json::Value(), "message_too_large", "Message exceeds the size limit"), true}); return; }
    if (!json::parse(line, req, &error)) { out.push_back({conn, errorResponse(json::Value(), "bad_json", error)}); return; }
    json::Value id;
    if (req.isObject() && req.find("id")) {
        const json::Value& v = *req.find("id");
        bool okId = v.isNull() || v.isString();
        if (v.isNumber()) { try { v.asInt(); okId = true; } catch (const std::exception&) { okId = false; } }
        if (okId && (!v.isString() || v.asString().size() <= 64)) id = v;
    }
    bool deferred = false, closeAfter = false;
    try {
        if (!req.isObject()) reject("bad_request", "Request must be a JSON object");
        const std::string op = shortString(&field(req, "op"), "op");
        if (!conns_[conn].hello && op != "hello") { closeAfter = true; reject("not_hello", "The first request must be hello"); }
        json::Value body = dispatch(conn, id, op, req, now, out, deferred, closeAfter);
        if (!deferred) out.push_back({conn, response(id, body), closeAfter});
    } catch (const ProtocolError& e) {
        out.push_back({conn, errorResponse(id, e.code, e.what()), closeAfter});
    } catch (const std::exception& e) {
        out.push_back({conn, errorResponse(id, "bad_request", e.what()), closeAfter});
    }
}

LiveSession& LiveProtocol::session(const json::Value& req) {
    const std::string id = shortString(&field(req, "session"), "session");
    auto it = sessions_.find(id);
    if (it == sessions_.end()) reject("unknown_session", "No such session: " + id);
    return *it->second;
}

json::Value LiveProtocol::sessionSummary(const LiveSession& s, double now) const {
    json::Value d = json::Value::object();
    d.set("session", json::Value::string(s.id)); d.set("category", json::Value::string(s.category));
    d.set("step", json::Value::integer(s.step)); d.set("episode", json::Value::integer(s.episode));
    d.set("paused", json::Value::boolean(s.paused));
    json::Value fighters = json::Value::array(), controllers = json::Value::array(), names = json::Value::array(), attached = json::Value::array();
    for (int i = 0; i < 2; ++i) {
        fighters.push(json::Value::integer(s.fighters[i]));
        controllers.push(json::Value::string(s.controllers[i].spec));
        names.push(json::Value::string(s.controllers[i].name));
        attached.push(json::Value::boolean(!s.controllers[i].external || s.sideConn[i] >= 0));
    }
    d.set("fighters", fighters); d.set("controllers", controllers); d.set("names", names); d.set("attached", attached);
    d.set("rounds", json::Value::integer(s.rounds)); d.set("max_steps", json::Value::integer(s.maxSteps));
    d.set("record", json::Value::boolean(s.record));
    d.set("ruleset", json::Value::string(toString(s.ruleset)));
    if (!s.failure.empty()) d.set("failure", json::Value::string(s.failure));
    if (s.waitingSince >= 0) d.set("waiting_seconds", json::Value::number(now - s.waitingSince));
    return d;
}

json::Value LiveProtocol::dispatch(int conn, const json::Value& id, const std::string& op, const json::Value& req, double now,
                                   std::vector<LiveOutgoing>& out, bool& deferred, bool& closeAfter) {
    json::Value body = json::Value::object();
    static const char* known[] = {"hello", "ping", "sessions", "create", "attach", "observe", "step", "reset",
                                  "pause", "resume", "save_trace", "close", "frame"};
    bool isKnown = false;
    for (const char* k : known) isKnown |= op == k;
    if (!isKnown) reject("unknown_op", "Unknown operation: " + op);
    if (op == "hello") {
        const long long version = intField(req, "protocol", -1, -1, 1000000);
        if (version < kLiveMinProtocolVersion || version > kLiveProtocolVersion) {
            closeAfter = true;
            reject("protocol_mismatch", "Server speaks protocols " + std::to_string(kLiveMinProtocolVersion) + ".." +
                   std::to_string(kLiveProtocolVersion) + ", client requested " + std::to_string(version));
        }
        conns_[conn].hello = true;
        conns_[conn].protocol = static_cast<int>(version);
        conns_[conn].client = shortString(req.find("client"), "client");
        body.set("protocol", json::Value::integer(version));
        if (version >= 2) {
            json::Value rulesets = json::Value::array(), schemas = json::Value::object();
            rulesets.push(json::Value::string("legacy")); rulesets.push(json::Value::string("advanced"));
            schemas.set("legacy", json::Value::integer(1)); schemas.set("advanced", json::Value::integer(2));
            body.set("rulesets", rulesets); body.set("schemas", schemas);
            body.set("advanced_ruleset_version", json::Value::integer(adv::kRulesetVersion));
        }
        body.set("server", json::Value::string("ufc-live"));
        body.set("engine_version", json::Value::string(kEngineVersion));
        body.set("build_id", json::Value::string(buildId()));
        body.set("observation_schema", json::Value::integer(1));
        body.set("action_schema", json::Value::integer(1));
        body.set("control_dt", json::Value::number(1.0 / 60.0));
        body.set("max_message_bytes", json::Value::integer(static_cast<long long>(kLiveMaxMessageBytes)));
        body.set("recording", json::Value::boolean(!options_.traceDir.empty()));
        return body;
    }
    if (op == "ping") return body;
    if (op == "sessions") {
        json::Value list = json::Value::array();
        for (const auto& [id, s] : sessions_) list.push(sessionSummary(*s, now));
        body.set("sessions", list); return body;
    }
    if (op == "create") {
        if (static_cast<int>(sessions_.size()) >= options_.maxSessions) reject("limit", "Too many sessions");
        auto s = std::make_unique<LiveSession>();
        const int count = FighterFactory::count();
        s->fighters[0] = static_cast<int>(intField(req, "fighter_a", 0, 0, count - 1));
        s->fighters[1] = static_cast<int>(intField(req, "fighter_b", 1, 0, count - 1));
        s->rounds = static_cast<int>(intField(req, "rounds", 3, 1, 5));
        s->maxSteps = intField(req, "max_steps", 20000, 1, 10000000);
        if (const json::Value* c = req.find("controllers"); c && !c->isNull()) {
            if (!c->isArray() || c->items().size() != 2) reject("bad_request", "controllers must be an array of two strings");
            for (int i = 0; i < 2; ++i) s->controllers[i] = parseController(shortString(&c->items()[i], "controller"));
        } else { s->controllers[0] = parseController("external"); s->controllers[1] = parseController("external"); }
        if (const json::Value* n = req.find("names"); n && !n->isNull()) {
            if (!n->isArray() || n->items().size() != 2) reject("bad_request", "names must be an array of two strings");
            for (int i = 0; i < 2; ++i) s->controllers[i].name = shortString(&n->items()[i], "name");
        }
        std::array<bool, 2> claim{true, true};   // which external sides the creating connection controls
        if (const json::Value* c = req.find("claim"); c && !c->isNull()) {
            if (!c->isArray() || c->items().size() != 2) reject("bad_request", "claim must be an array of two booleans");
            claim = {c->items()[0].asBool(), c->items()[1].asBool()};
        }
        if (const json::Value* r = req.find("record"); r && !r->isNull()) s->record = r->asBool();
        if (const json::Value* r = req.find("ruleset"); r && !r->isNull()) {
            if (conns_[conn].protocol < 2) reject("protocol_required", "ruleset selection needs protocol 2");
            const std::string name = shortString(r, "ruleset");
            if (name == "advanced") s->ruleset = Ruleset::Advanced;
            else if (name != "legacy") reject("bad_request", "ruleset must be \"legacy\" or \"advanced\"");
        }
        s->protocol = conns_[conn].protocol;
        if (const json::Value* r = req.find("render"); r && !r->isNull() && r->asBool()) {
            if (conns_[conn].protocol < 2) reject("protocol_required", "rendered frames need protocol 2");
            s->renderer = std::make_unique<SceneRenderer>(options_.assetsDir.empty() ? nullptr : ImageLibrary::shared(options_.assetsDir));
        }
        if (s->record && options_.traceDir.empty()) reject("recording_disabled", "Start the server with a trace directory to record");
        if (!s->controllers[0].external && !s->controllers[1].external)
            reject("bad_request", "At least one controller must be \"external\" (a client advances the match)");
        s->id = "s" + std::to_string(nextSession_++);
        for (int i = 0; i < 2; ++i) s->ownerClaims[i] = s->controllers[i].external && claim[i];
        s->ownerToken = randomToken(); s->ownerConn = conn; s->createdAt = now;
        json::Value sideTokens = json::Value::array(), controllers = json::Value::array();
        for (int i = 0; i < 2; ++i) {
            controllers.push(json::Value::string(s->controllers[i].spec));
            if (s->controllers[i].external) {
                s->sideTokens[i] = randomToken(); if (claim[i]) s->sideConn[i] = conn;
                sideTokens.push(json::Value::string(s->sideTokens[i]));
            }
            else sideTokens.push(json::Value());
        }
        MatchConfig config; config.rounds = s->rounds; config.seed = 1; config.ruleset = s->ruleset;
        s->env = std::make_unique<FightEnv>(s->fighters[0], s->fighters[1], config);
        body.set("session", json::Value::string(s->id)); body.set("owner_token", json::Value::string(s->ownerToken));
        body.set("side_tokens", sideTokens); body.set("controllers", controllers);
        lastActive_ = s->id;
        sessions_[s->id] = std::move(s);
        return body;
    }
    LiveSession& s = session(req);
    // never reinterpret protocol-1 messages for an advanced session
    if (s.ruleset == Ruleset::Advanced && conns_[conn].protocol < 2)
        reject("protocol_required", "Session " + s.id + " uses the advanced ruleset; connect with protocol 2");
    if (op == "attach") {
        const std::string token = shortString(&field(req, "token"), "token");
        const std::string name = shortString(req.find("name"), "name");    // validated before any change
        json::Value sides = json::Value::array();
        if (token == s.ownerToken) {
            // the owner role plus the sides the creator claimed, as far as nobody else holds them now
            if (s.ownerConn >= 0 && s.ownerConn != conn) reject("side_in_use", "The session owner is connected elsewhere");
            s.ownerConn = conn;
            for (int i = 0; i < 2; ++i)
                if (s.ownerClaims[i] && (s.sideConn[i] < 0 || s.sideConn[i] == conn)) { s.sideConn[i] = conn; sides.push(json::Value::integer(i)); }
            body.set("role", json::Value::string("owner"));
        } else {
            int side = -1;
            for (int i = 0; i < 2; ++i) if (s.controllers[i].external && token == s.sideTokens[i]) side = i;
            if (side < 0) reject("unauthorized", "Invalid token for this session");
            if (s.sideConn[side] >= 0 && s.sideConn[side] != conn) reject("side_in_use", "Side " + std::to_string(side) + " is controlled by another connection");
            s.sideConn[side] = conn; sides.push(json::Value::integer(side));
            body.set("role", json::Value::string("side"));
        }
        if (!name.empty()) for (const auto& v : sides.items()) s.controllers[v.asInt()].name = name;
        bool complete = s.ownerConn >= 0;
        for (int i = 0; i < 2; ++i) complete &= !s.controllers[i].external || s.sideConn[i] >= 0;
        if (complete) s.detachedSince = -1;
        body.set("session", json::Value::string(s.id)); body.set("sides", sides);
        body.set("summary", sessionSummary(s, now));
        return body;
    }
    if (op == "frame") {
        // Read-only: any connection that may see the session can fetch the current frame; never advances time.
        if (!s.renderer) reject("frames_disabled", "Create the session with \"render\": true to fetch frames");
        if (s.category == "created") reject("not_reset", "Reset the session before fetching frames");
        const int w = static_cast<int>(intField(req, "width", 84, 16, kLiveMaxFrameSide));
        const int h = static_cast<int>(intField(req, "height", 84, 16, kLiveMaxFrameSide));
        RenderOptions o;
        const std::string camera = shortString(req.find("camera"), "camera");
        if (camera == "broadcast") o.camera = RenderOptions::Camera::Broadcast;
        else if (!camera.empty() && camera != "arena") reject("bad_request", "camera must be \"arena\" or \"broadcast\"");
        const std::string aspect = shortString(req.find("aspect"), "aspect");
        if (aspect == "pad") o.aspect = RenderOptions::Aspect::Pad;
        else if (aspect == "stretch") o.aspect = RenderOptions::Aspect::Stretch;
        else if (!aspect.empty() && aspect != "crop") reject("bad_request", "aspect must be \"crop\", \"pad\" or \"stretch\"");
        if (const json::Value* v = req.find("hud"); v && !v->isNull()) o.hud = v->asBool();
        if (const json::Value* v = req.find("markers"); v && !v->isNull()) o.markers = v->asBool();
        if (const json::Value* v = req.find("background"); v && !v->isNull()) o.background = v->asBool();
        const std::vector<unsigned char> rgb = s.renderer->renderRGB(s.env->match(), w, h, o);
        body.set("session", json::Value::string(s.id)); body.set("step", json::Value::integer(s.step));
        body.set("width", json::Value::integer(w)); body.set("height", json::Value::integer(h));
        body.set("channels", json::Value::integer(3)); body.set("encoding", json::Value::string("rgb8-base64"));
        body.set("data", json::Value::string(base64(rgb)));
        return body;
    }
    if (op == "observe") {
        body = sessionSummary(s, now);
        const Observation o = s.env->observe();
        body.set("observation", observationJson(o));
        body.set("hash", json::Value::string(stateHash(s, o)));
        json::Value stats = json::Value::array(); stats.push(statsJson(*s.env, 0)); stats.push(statsJson(*s.env, 1));
        body.set("stats", stats); body.set("result", resultJson(s.env->match().result()));
        if (s.episode > 0) {
            json::Value seeds = json::Value::object(), policies = json::Value::array();
            policies.push(json::Value::unsignedInteger(s.policySeeds[0])); policies.push(json::Value::unsignedInteger(s.policySeeds[1]));
            seeds.set("root", json::Value::unsignedInteger(s.rootSeed));
            seeds.set("native", json::Value::integer(FightEnv::nativeSeedFor(s.rootSeed)));
            seeds.set("policies", policies);
            body.set("seeds", seeds);
        }
        return body;
    }
    // everything below changes the session and is reserved for the owner connection, except step
    if (op == "step") {
        const long long requested = intField(req, "step", -1, 0, (1LL << 53));
        if (requested < 0) reject("bad_request", "step (the observation's step index) is required");
        const json::Value& actions = field(req, "actions");
        if (!actions.isObject() || actions.members().empty()) reject("bad_request", "actions must be an object keyed by side \"0\"/\"1\"");
        std::array<std::optional<FighterCommand>, 2> commands; std::array<std::string, 2> canonical;
        std::vector<int> sides;
        for (const auto& m : actions.members()) {
            if (m.first != "0" && m.first != "1") reject("bad_request", "action keys must be \"0\" or \"1\"");
            const int side = m.first[0] - '0';
            FighterCommand c; std::string error;
            const bool advanced = s.ruleset == Ruleset::Advanced;
            if (!parseCommand(m.second, c, error, advanced)) reject("invalid_action", "side " + m.first + ": " + error);
            commands[side] = c; canonical[side] = commandJson(c, advanced).dump(); sides.push_back(side);
        }
        // a retry of the request that produced the current state returns the cached transition
        if (requested == s.step - 1 && !s.lastTransition.empty()) {
            for (int side : sides)
                if (!s.controllers[side].external || s.sideConn[side] != conn)
                    reject("unauthorized", "This connection does not control side " + std::to_string(side));
            bool same = true;
            for (int side : sides) same &= canonical[side] == s.lastCanonical[side];
            if (!same) reject("stale_step", "Step " + std::to_string(requested) + " was already applied with different actions");
            deferred = false;
            json::Value b = json::Value::object();
            json::Value t; std::string e; json::parse(s.lastTransition, t, &e);
            b.set("transition", t); b.set("replayed", json::Value::boolean(true));
            return b;
        }
        if (s.category == "created") reject("not_reset", "Reset the session before stepping");
        if (s.category != "running") reject("episode_over", "The episode is over (" + s.category + "); reset or close the session");
        if (s.paused) reject("paused", "The session is paused");
        if (requested < s.step) reject("stale_step", "Step " + std::to_string(requested) + " is older than the current step " + std::to_string(s.step));
        if (requested > s.step) reject("future_step", "Step " + std::to_string(requested) + " is ahead of the current step " + std::to_string(s.step));
        for (int side : sides) {
            if (!s.controllers[side].external) reject("not_external", "Side " + std::to_string(side) + " is controlled by the server (" + s.controllers[side].spec + ")");
            if (s.sideConn[side] != conn) reject("unauthorized", "This connection does not control side " + std::to_string(side));
            if (s.pending[side] && (s.pending[side]->canonical != canonical[side] || s.pending[side]->conn != conn))
                reject("conflict", "Side " + std::to_string(side) + " already submitted a different action for step " + std::to_string(s.step));
        }
        // all checks passed: nothing above changed the session
        for (int side : sides) if (!s.pending[side]) s.pending[side] = LiveSession::Pending{conn, *commands[side], canonical[side]};
        if (s.stepStartedAt < 0) s.stepStartedAt = now;
        if (s.lastStepAt >= 0) s.lastPolicySeconds = now - s.lastStepAt;
        s.waiters.push_back({conn, id, sides});
        deferred = true;            // answered when the step is applied (now, or when the other side arrives)
        bool ready = true;
        for (int i = 0; i < 2; ++i) ready &= !s.controllers[i].external || s.pending[i].has_value();
        if (ready) advance(s, now, out);
        return body;
    }
    if (s.ownerConn != conn) reject("unauthorized", "Only the session owner may " + op);
    if (op == "reset") {
        const json::Value& seed = field(req, "seed");
        if (seed.isNull()) reject("bad_request", "An explicit seed is required (uint64)");
        std::uint64_t root;
        try { root = seed.asUInt(); } catch (const std::exception&) { reject("bad_request", "seed must be an unsigned 64-bit integer"); }
        std::array<std::uint64_t, 2> policy{splitmix64(root + 1), splitmix64(root + 2)};
        if (const json::Value* p = req.find("policy_seeds"); p && !p->isNull()) {
            if (!p->isArray() || p->items().size() != 2) reject("bad_request", "policy_seeds must be two unsigned 64-bit integers");
            try { policy = {p->items()[0].asUInt(), p->items()[1].asUInt()}; }
            catch (const std::exception&) { reject("bad_request", "policy_seeds must be two unsigned 64-bit integers"); }
        }
        if (s.category == "failed" && s.failure == "controller_disconnected") reject("episode_over", "The session failed");
        for (auto& w : s.waiters) out.push_back({w.conn, errorResponse(w.requestId, "session_reset", "The owner reset the session")});
        s.waiters.clear(); s.pending = {};
        if (s.record && s.env->recording() && !s.env->trace().steps.empty() && s.category == "running") saveTrace(s);
        s.rootSeed = root; s.policySeeds = policy; ++s.episode;
        const Observation o = s.env->reset(FightEnv::nativeSeedFor(root));
        for (int i = 0; i < 2; ++i) {
            s.natives[i].reset();
            if (!s.controllers[i].external)
                s.natives[i] = std::make_unique<NativeController>(s.fighters[i], s.controllers[i].difficulty,
                                                                  s.controllers[i].adaptive, FightEnv::nativeSeedFor(policy[i]));
        }
        if (s.record) {
            json::Value meta = json::Value::object(), controllers = json::Value::array(), policies = json::Value::array();
            for (int i = 0; i < 2; ++i) { controllers.push(json::Value::string(s.controllers[i].spec)); policies.push(json::Value::unsignedInteger(policy[i])); }
            meta.set("live_session", json::Value::string(s.id)); meta.set("episode", json::Value::integer(s.episode));
            meta.set("controllers", controllers); meta.set("root_seed", json::Value::unsignedInteger(root));
            meta.set("policy_seeds", policies); meta.set("protocol", json::Value::integer(s.protocol));
            meta.set("ruleset", json::Value::string(toString(s.ruleset)));
            s.env->startRecording(s.id + "-e" + std::to_string(s.episode), meta.dump());
        }
        if (s.renderer) s.renderer->reset(s.env->match());
        s.category = "running"; s.failure.clear(); s.step = 0; s.lastTransition.clear(); s.lastCanonical = {};
        s.traceFile.clear(); s.stepStartedAt = -1; s.lastStepAt = now; s.waitingSince = now;
        s.viewerEvents.clear(); ++s.viewerSerial; lastActive_ = s.id;
        body.set("session", json::Value::string(s.id)); body.set("step", json::Value::integer(0));
        body.set("observation", observationJson(o)); body.set("hash", json::Value::string(stateHash(s, o)));
        json::Value seeds = json::Value::object(), policies = json::Value::array();
        policies.push(json::Value::unsignedInteger(policy[0])); policies.push(json::Value::unsignedInteger(policy[1]));
        seeds.set("root", json::Value::unsignedInteger(root)); seeds.set("native", json::Value::integer(FightEnv::nativeSeedFor(root)));
        seeds.set("policies", policies);
        body.set("seeds", seeds);
        json::Value stats = json::Value::array(); stats.push(statsJson(*s.env, 0)); stats.push(statsJson(*s.env, 1));
        body.set("stats", stats); body.set("category", json::Value::string(s.category));
        return body;
    }
    if (op == "pause" || op == "resume") {
        s.paused = op == "pause";
        body.set("session", json::Value::string(s.id)); body.set("paused", json::Value::boolean(s.paused));
        return body;
    }
    if (op == "save_trace") {
        if (!s.record) reject("recording_disabled", "This session was created without record=true");
        if (!s.env->recording()) reject("not_reset", "Nothing recorded yet");
        saveTrace(s);
        body.set("trace", json::Value::string(s.traceFile));
        body.set("steps", json::Value::integer(static_cast<long long>(s.env->trace().steps.size())));
        return body;
    }
    if (op == "close") {
        for (auto& w : s.waiters) out.push_back({w.conn, errorResponse(w.requestId, "session_closed", "The owner closed the session")});
        if (s.record && s.env->recording() && !s.env->trace().steps.empty()) saveTrace(s);   // also after an earlier save_trace
        body.set("session", json::Value::string(s.id)); body.set("trace", s.traceFile.empty() ? json::Value() : json::Value::string(s.traceFile));
        const std::string id = s.id;
        sessions_.erase(id);
        if (lastActive_ == id) lastActive_.clear();
        return body;
    }
    reject("unknown_op", "Unknown operation: " + op);
}

void LiveProtocol::saveTrace(LiveSession& s) {
    if (options_.traceDir.empty() || !s.env->recording()) return;
    // File names are generated here, never taken from a client, so a request cannot choose a path.
    // An episode keeps its file when it is saved again; a new file never replaces an existing one
    // (session ids restart at s1 for every server, and several servers may share a trace directory).
    std::error_code ec;
    const auto dir = std::filesystem::u8path(options_.traceDir);
    std::filesystem::create_directories(dir, ec);
    std::string name = s.traceFile;
    if (name.empty()) {
        const std::string stem = s.id + "-e" + std::to_string(s.episode);
        name = stem + ".ufctrace";
        for (int k = 2; std::filesystem::exists(dir / std::filesystem::u8path(name), ec) && k < 100000; ++k)
            name = stem + "-" + std::to_string(k) + ".ufctrace";
    }
    std::string error;
    if (s.env->trace().save((dir / std::filesystem::u8path(name)).u8string(), &error)) s.traceFile = name;
}

json::Value LiveProtocol::transition(LiveSession& s, const std::array<FighterCommand, 2>& applied, const StepResult& r) {
    json::Value t = json::Value::object();
    t.set("session", json::Value::string(s.id)); t.set("step", json::Value::integer(s.step));
    t.set("observation", observationJson(r.observation));
    t.set("hash", json::Value::string(stateHash(s, r.observation)));
    json::Value events = json::Value::array();
    for (const auto& e : r.events) events.push(eventJson(e));
    t.set("events", events);
    json::Value stats = json::Value::array(), commands = json::Value::array();
    for (int i = 0; i < 2; ++i) { stats.push(statsJson(*s.env, i)); commands.push(commandJson(applied[i], s.ruleset == Ruleset::Advanced)); }
    t.set("stats", stats); t.set("commands", commands);
    t.set("terminated", json::Value::boolean(s.category == "natural"));
    t.set("truncated", json::Value::boolean(s.category == "truncated"));
    t.set("category", json::Value::string(s.category));
    t.set("result", resultJson(s.env->match().result()));
    t.set("trace", s.traceFile.empty() ? json::Value() : json::Value::string(s.traceFile));
    return t;
}

void LiveProtocol::advance(LiveSession& s, double now, std::vector<LiveOutgoing>& out) {
    std::array<FighterCommand, 2> applied;
    // native controllers read the same pre-action state the external clients observed
    for (int i = 0; i < 2; ++i) applied[i] = s.controllers[i].external ? s.pending[i]->command : s.natives[i]->act(*s.env, i);
    const StepResult r = s.env->step(applied[0], applied[1], 1.0f / 60.0f);
    if (s.renderer) s.renderer->advance(s.env->match(), 1.0f / 60.0f);   // cosmetic state only
    ++s.step;
    if (r.done) s.category = "natural";
    else if (s.step >= s.maxSteps) s.category = "truncated";
    if (s.category != "running" && s.record) saveTrace(s);
    const std::string body = transition(s, applied, r).dump();
    for (int i = 0; i < 2; ++i) s.lastCanonical[i] = s.controllers[i].external ? s.pending[i]->canonical : std::string();
    s.lastTransition = body;
    for (const auto& w : s.waiters)
        out.push_back({w.conn, "{\"id\":" + w.requestId.dump() + ",\"ok\":true,\"transition\":" + body + ",\"replayed\":false}"});
    s.waiters.clear(); s.pending = {};
    s.stepStartedAt = -1; s.lastStepAt = now; s.waitingSince = s.category == "running" ? now : -1;
    s.stepTimes.push_back(now);
    while (!s.stepTimes.empty() && now - s.stepTimes.front() > 1.0) s.stepTimes.pop_front();
    for (const auto& e : r.events) { s.viewerEvents.push_back(e); if (s.viewerEvents.size() > 512) s.viewerEvents.pop_front(); }
    ++s.viewerSerial; lastActive_ = s.id;
}

void LiveProtocol::fail(LiveSession& s, const std::string& reason, std::vector<LiveOutgoing>& out) {
    for (auto& w : s.waiters) out.push_back({w.conn, errorResponse(w.requestId, "session_failed", reason)});
    s.waiters.clear(); s.pending = {};
    if (s.record && s.env->recording() && s.category == "running" && !s.env->trace().steps.empty()) saveTrace(s);
    s.category = "failed"; s.failure = reason; s.stepStartedAt = -1; s.waitingSince = -1;
}

void LiveProtocol::connectionClosed(int conn, double now, std::vector<LiveOutgoing>& out) {
    conns_.erase(conn);
    for (auto& [id, sp] : sessions_) {
        LiveSession& s = *sp;
        bool touched = false;
        if (s.ownerConn == conn) { s.ownerConn = -1; touched = true; }
        for (int i = 0; i < 2; ++i) {
            if (s.sideConn[i] == conn) { s.sideConn[i] = -1; touched = true; }
            if (s.pending[i] && s.pending[i]->conn == conn) s.pending[i].reset();   // never applied partially
        }
        s.waiters.erase(std::remove_if(s.waiters.begin(), s.waiters.end(), [&](const LiveSession::Waiter& w) { return w.conn == conn; }),
                        s.waiters.end());
        if (!s.pending[0] && !s.pending[1]) s.stepStartedAt = -1;   // no step in progress any more
        if (touched && s.detachedSince < 0) s.detachedSince = now;
    }
    (void)out;
}

void LiveProtocol::tick(double now, std::vector<LiveOutgoing>& out) {
    for (auto it = conns_.begin(); it != conns_.end();) {
        if (!it->second.hello && now - it->second.openedAt > options_.handshakeTimeout) {
            out.push_back({it->first, errorResponse(json::Value(), "handshake_timeout", "No hello received"), true});
            it = conns_.erase(it);   // reported once; the transport closes the connection
        } else ++it;
    }
    std::vector<std::string> remove;
    for (auto& [id, sp] : sessions_) {
        LiveSession& s = *sp;
        if (options_.actionTimeout > 0 && s.stepStartedAt >= 0 && now - s.stepStartedAt > options_.actionTimeout && s.category == "running")
            fail(s, "action_timeout", out);
        if (s.detachedSince >= 0 && now - s.detachedSince > options_.reattachTimeout) {
            if (s.category == "running" || s.category == "created") fail(s, "controller_disconnected", out);
            remove.push_back(id);   // nobody can own it any more
        }
    }
    for (const auto& id : remove) { sessions_.erase(id); if (lastActive_ == id) lastActive_.clear(); }
}

void LiveProtocol::shutdown() {
    for (auto& [id, sp] : sessions_) {
        LiveSession& s = *sp;
        if (s.record && s.env->recording() && !s.env->trace().steps.empty()) saveTrace(s);   // also after an earlier save_trace
    }
}

const LiveSession* LiveProtocol::viewSession() const {
    auto it = sessions_.find(lastActive_);
    if (it != sessions_.end()) return it->second.get();
    return sessions_.empty() ? nullptr : sessions_.rbegin()->second.get();
}

std::vector<MatchEvent> LiveProtocol::drainViewerEvents(const std::string& sessionId) {
    std::vector<MatchEvent> events;
    auto it = sessions_.find(sessionId);
    if (it == sessions_.end()) return events;
    events.assign(it->second->viewerEvents.begin(), it->second->viewerEvents.end());
    it->second->viewerEvents.clear();
    return events;
}

// ------------------------------------------------------------------------------------------- transport
struct LiveServer::Client {
    SocketHandle socket = kInvalidSocket;
    std::string in, out;
    bool closing = false;
    double closingSince = -1;           // a closing client gets 5 s to read its last message
};

double LiveServer::monotonicSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

LiveServer::LiveServer(const std::string& host, int port, LiveOptions options) : host_(host), protocol_(std::move(options)) {
    // Bounded resources: connections (plus at most 16 refused ones and the listener) must fit one select()
    // set on every platform (Windows: 64 sockets); every session holds one match and at most one trace.
    if (protocol_.options().maxConnections < 1 || protocol_.options().maxConnections > kLiveMaxConnections)
        throw std::invalid_argument("max_connections must be between 1 and " + std::to_string(kLiveMaxConnections));
    if (protocol_.options().maxSessions < 1 || protocol_.options().maxSessions > kLiveMaxSessions)
        throw std::invalid_argument("max_sessions must be between 1 and " + std::to_string(kLiveMaxSessions));
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw std::runtime_error("WSAStartup failed");
#endif
    std::string address = host == "localhost" ? "127.0.0.1" : host;
    sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_port = htons(static_cast<unsigned short>(port));
    if (port < 0 || port > 65535 || inet_pton(AF_INET, address.c_str(), &addr.sin_addr) != 1) {
#ifdef _WIN32
        WSACleanup();
#endif
        throw std::invalid_argument("host must be an IPv4 loopback address (127.x.x.x or localhost)");
    }
    const auto first = reinterpret_cast<const unsigned char*>(&addr.sin_addr)[0];
    if (first != 127) {
#ifdef _WIN32
        WSACleanup();
#endif
        throw std::invalid_argument("Refusing to listen on a non-loopback address; the live server is local-only");
    }
    SocketHandle s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kInvalidSocket) throw std::runtime_error("Cannot create socket");
#ifdef _WIN32
    BOOL exclusive = TRUE;   // no other process can bind the same port while we listen
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof exclusive);
#else
    int reuse = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
#endif
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || ::listen(s, 16) != 0) {
        closeSocket(s);
#ifdef _WIN32
        WSACleanup();
#endif
        throw std::runtime_error("Cannot listen on " + address + ":" + std::to_string(port) + " (port in use?)");
    }
#ifdef _WIN32
    u_long nonBlocking = 1; ioctlsocket(s, FIONBIO, &nonBlocking);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    sockaddr_in bound{}; socklen_t len = sizeof bound;
    getsockname(s, reinterpret_cast<sockaddr*>(&bound), &len);
    port_ = ntohs(bound.sin_port);
    host_ = address;
    listener_ = static_cast<std::intptr_t>(s);
}

LiveServer::~LiveServer() {
    close();
#ifdef _WIN32
    WSACleanup();
#endif
}

void LiveServer::close() {
    if (closed_) return;
    closed_ = true;
    protocol_.shutdown();
    for (auto& [id, c] : clients_) closeSocket(c->socket);
    clients_.clear();
    if (listener_ != -1) closeSocket(static_cast<SocketHandle>(listener_));
    listener_ = -1;
}

void LiveServer::dropClient(int conn, std::vector<LiveOutgoing>& out) {
    auto it = clients_.find(conn);
    if (it == clients_.end()) return;
    closeSocket(it->second->socket);
    clients_.erase(it);
    protocol_.connectionClosed(conn, monotonicSeconds(), out);
}

void LiveServer::deliver(std::vector<LiveOutgoing>& out) {
    for (std::size_t i = 0; i < out.size(); ++i) {   // out may grow while dropping clients
        auto it = clients_.find(out[i].conn);
        if (it == clients_.end()) continue;
        Client& c = *it->second;
        c.out += out[i].text; c.out += '\n';
        if (out[i].close) c.closing = true;
    }
    out.clear();
    std::vector<int> dead;
    for (auto& [id, cp] : clients_) {
        Client& c = *cp;
        while (!c.out.empty()) {
            const int chunk = static_cast<int>(std::min<std::size_t>(c.out.size(), 1 << 20));
#ifdef _WIN32
            const int n = ::send(c.socket, c.out.data(), chunk, 0);
#elif defined(MSG_NOSIGNAL)
            const int n = static_cast<int>(::send(c.socket, c.out.data(), chunk, MSG_NOSIGNAL));
#else
            const int n = static_cast<int>(::send(c.socket, c.out.data(), chunk, 0));
#endif
            if (n > 0) { c.out.erase(0, static_cast<std::size_t>(n)); continue; }
            if (n < 0 && wouldBlock(lastSocketError())) break;
            dead.push_back(id); break;
        }
        if (c.out.size() > (16u << 20)) dead.push_back(id);          // a client that never reads
        else if (c.closing && (c.out.empty() || (c.closingSince >= 0 && monotonicSeconds() - c.closingSince > 5.0))) dead.push_back(id);
        else if (c.closing && c.closingSince < 0) c.closingSince = monotonicSeconds();
    }
    std::vector<LiveOutgoing> more;
    for (int id : dead) dropClient(id, more);
    if (!more.empty()) deliver(more);
}

void LiveServer::poll(int timeoutMs) {
    if (closed_) return;
    fd_set readSet, writeSet; FD_ZERO(&readSet); FD_ZERO(&writeSet);
    const SocketHandle listener = static_cast<SocketHandle>(listener_);
    FD_SET(listener, &readSet);
    SocketHandle maxFd = listener;
    for (auto& [id, c] : clients_) {
        if (!c->closing) FD_SET(c->socket, &readSet);
        if (!c->out.empty()) FD_SET(c->socket, &writeSet);
        maxFd = std::max(maxFd, c->socket);
    }
    timeval tv{}; tv.tv_sec = timeoutMs / 1000; tv.tv_usec = (timeoutMs % 1000) * 1000;
    const int ready = ::select(static_cast<int>(maxFd + 1), &readSet, &writeSet, nullptr, &tv);
    std::vector<LiveOutgoing> out;
    const double now = monotonicSeconds();
    if (ready > 0) {
        if (FD_ISSET(listener, &readSet)) {
            for (int k = 0; k < 8; ++k) {
                sockaddr_in peer{}; socklen_t len = sizeof peer;
                SocketHandle s = ::accept(listener, reinterpret_cast<sockaddr*>(&peer), &len);
                if (s == kInvalidSocket) break;
#ifndef _WIN32
                if (s >= FD_SETSIZE) { closeSocket(s); continue; }   // select() cannot watch it
#endif
                // Beyond the limit a connection only receives the "limit" error; at most 16 such sockets
                // are kept at a time (a connection flood is closed without a reply instead of piling up).
                if (static_cast<int>(clients_.size()) >= protocol_.options().maxConnections + 16) { closeSocket(s); continue; }
#ifdef _WIN32
                u_long nonBlocking = 1; ioctlsocket(s, FIONBIO, &nonBlocking);
#else
                fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
                int one = 1; setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
#endif
                int noDelay = 1;
                setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof noDelay);
                auto client = std::make_unique<Client>(); client->socket = s;
                const int conn = nextConn_++;
                if (static_cast<int>(clients_.size()) >= protocol_.options().maxConnections) {
                    client->closing = true;
                    client->out = "{\"id\":null,\"ok\":false,\"error\":{\"code\":\"limit\",\"message\":\"Too many connections\"}}\n";
                    clients_[conn] = std::move(client);
                    continue;
                }
                clients_[conn] = std::move(client);
                protocol_.connectionOpened(conn, now);
            }
        }
        std::vector<int> ids;
        for (auto& [id, c] : clients_) ids.push_back(id);
        for (int id : ids) {
            auto it = clients_.find(id);
            if (it == clients_.end() || it->second->closing || !FD_ISSET(it->second->socket, &readSet)) continue;
            Client& c = *it->second;
            char buf[16384];
            const int n = static_cast<int>(::recv(c.socket, buf, sizeof buf, 0));
            if (n == 0 || (n < 0 && !wouldBlock(lastSocketError()))) { dropClient(id, out); continue; }
            if (n < 0) continue;
            c.in.append(buf, static_cast<std::size_t>(n));
            std::size_t nl;
            while (!c.closing && (nl = c.in.find('\n')) != std::string::npos) {
                std::string line = c.in.substr(0, nl);
                c.in.erase(0, nl + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.find_first_not_of(" \t") == std::string::npos) continue;
                protocol_.handle(id, line, now, out);
                for (const auto& o : out) if (o.conn == id && o.close) c.closing = true;
            }
            if (!c.closing && c.in.size() > kLiveMaxMessageBytes) {
                out.push_back({id, "{\"id\":null,\"ok\":false,\"error\":{\"code\":\"message_too_large\",\"message\":\"Message exceeds the size limit\"}}", true});
                c.in.clear(); c.closing = true;
            }
        }
    }
    protocol_.tick(now, out);
    deliver(out);
}
