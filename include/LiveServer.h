#pragma once
#include "SceneRenderer.h"
#include "FightEnv.h"
#include "MiniJson.h"
#include "NativeController.h"
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Local live-simulation protocol (see docs/PROTOCOL.md). One authoritative FightEnv per session;
// both sides' commands for step t are collected (external clients and/or server-side native AI),
// validated, and applied together in exactly one FightEnv::step with dt = 1/60 s. Waiting for a
// client never advances simulated time. LiveProtocol holds no sockets so it can be tested directly;
// LiveServer adds a loopback-only TCP transport (newline-delimited JSON).

// Protocol 2 adds ruleset selection, the advanced observation block, advanced command fields and schema-2
// hashes. A connection states its protocol in hello; protocol-1 connections keep the 2.3.0 messages and
// may only use Legacy sessions.
inline constexpr int kLiveProtocolVersion = 2;
inline constexpr int kLiveMinProtocolVersion = 1;
inline constexpr std::size_t kLiveMaxMessageBytes = 64 * 1024;
inline constexpr int kLiveMaxConnections = 32;   // upper bound for LiveOptions::maxConnections
inline constexpr int kLiveMaxSessions = 64;      // upper bound for LiveOptions::maxSessions
inline constexpr int kLiveMaxFrameSide = 256;    // frame requests: width and height 16..256 (RGB8, base64)

struct LiveOptions {
    std::string traceDir;               // where recorded traces are written ("" = recording disabled)
    int maxSessions = 16;
    int maxConnections = 16;
    double handshakeTimeout = 10.0;     // seconds to send "hello" after connecting
    double reattachTimeout = 120.0;     // a session whose controller disconnected fails after this
    double actionTimeout = 0.0;         // > 0: a started step with missing actions fails after this
    std::string assetsDir;              // game assets for rendered frames ("" = procedural art)
};

struct LiveController {
    bool external = true;               // false: server-side NativeController (privileged reference AI)
    Difficulty difficulty = Difficulty::Normal;
    bool adaptive = false;
    std::string spec;                   // "external" | "native:Hard" | "native:Hard:adaptive"
    std::string name;                   // display name supplied by the client (not trusted, informative)
};

struct LiveSession {
    std::string id;
    Ruleset ruleset = Ruleset::Legacy;
    int protocol = 1;                   // protocol of the creating connection (recorded in trace metadata)
    int fighters[2] = {0, 1};
    int rounds = 3;
    long long maxSteps = 20000;
    bool record = false;
    std::array<LiveController, 2> controllers;
    std::string ownerToken;
    std::array<std::string, 2> sideTokens;
    int ownerConn = -1;
    std::array<int, 2> sideConn{-1, -1};
    std::array<bool, 2> ownerClaims{false, false};   // external sides the creator claimed (owner reattach)
    std::unique_ptr<FightEnv> env;
    std::unique_ptr<SceneRenderer> renderer;   // only for sessions created with "render": true
    std::array<std::unique_ptr<NativeController>, 2> natives;
    std::string category = "created";   // created | running | natural | truncated | failed | closed
    std::string failure;
    bool paused = false;
    long long step = 0;
    int episode = 0;
    std::uint64_t rootSeed = 0;
    std::array<std::uint64_t, 2> policySeeds{0, 0};
    struct Pending { int conn; FighterCommand command; std::string canonical; };
    std::array<std::optional<Pending>, 2> pending;
    struct Waiter { int conn; json::Value requestId; std::vector<int> sides; };
    std::vector<Waiter> waiters;
    std::string lastTransition;         // cached response body of the last completed step (retries)
    std::array<std::string, 2> lastCanonical;
    std::string traceFile;
    double createdAt = 0, lastStepAt = -1, waitingSince = -1, detachedSince = -1, stepStartedAt = -1;
    double lastPolicySeconds = 0;       // wall time from the previous transition to the next request
    std::deque<double> stepTimes;       // for steps/s over the last second (viewer)
    std::deque<MatchEvent> viewerEvents;
    unsigned long long viewerSerial = 0; // increments on every applied step or reset (viewer refresh)
};

struct LiveOutgoing { int conn; std::string text; bool close = false; };

class LiveProtocol {
public:
    explicit LiveProtocol(LiveOptions options = {});
    // Feeds one complete request line from connection `conn`; appends responses (possibly for other
    // connections whose step now completed). `now` is a monotonic time in seconds.
    void handle(int conn, const std::string& line, double now, std::vector<LiveOutgoing>& out);
    void connectionOpened(int conn, double now);
    void connectionClosed(int conn, double now, std::vector<LiveOutgoing>& out);
    void tick(double now, std::vector<LiveOutgoing>& out);   // timeouts
    void shutdown();                                          // saves traces of recorded sessions

    // Read-only access for the in-process viewer (the game's --live mode).
    const LiveSession* viewSession() const;                   // most recently active session, or null
    std::vector<MatchEvent> drainViewerEvents(const std::string& sessionId);
    int connectionCount() const { return static_cast<int>(conns_.size()); }
    const LiveOptions& options() const { return options_; }

    static std::string randomToken();
    static json::Value observationJson(const Observation& o);
    static json::Value statsJson(const FightEnv& env, int side);
    static json::Value commandJson(const FighterCommand& c, bool advanced = false);
    static bool parseCommand(const json::Value& v, FighterCommand& out, std::string& error, bool advanced = false);
    static std::string stateHash(const LiveSession& s, const Observation& o);

private:
    struct Conn { bool hello = false; double openedAt = 0; std::string client; int protocol = 1; };
    LiveOptions options_;
    std::map<int, Conn> conns_;
    std::map<std::string, std::unique_ptr<LiveSession>> sessions_;
    int nextSession_ = 1;
    std::string lastActive_;

    json::Value dispatch(int conn, const json::Value& id, const std::string& op, const json::Value& req, double now,
                         std::vector<LiveOutgoing>& out, bool& deferred, bool& closeAfter);
    LiveSession& session(const json::Value& req);
    bool ownerOf(const LiveSession& s, const json::Value& req) const;
    json::Value transition(LiveSession& s, const std::array<FighterCommand, 2>& applied, const StepResult& r);
    void advance(LiveSession& s, double now, std::vector<LiveOutgoing>& out);
    void fail(LiveSession& s, const std::string& reason, std::vector<LiveOutgoing>& out);
    void saveTrace(LiveSession& s);
    json::Value sessionSummary(const LiveSession& s, double now) const;
};

// Loopback-only TCP transport. poll() runs one bounded iteration of the event loop (accept, read,
// handle, write) and returns; call it repeatedly (the Python server loops, the game polls once per
// frame). Binding to an address outside 127.0.0.0/8 is refused.
class LiveServer {
public:
    LiveServer(const std::string& host, int port, LiveOptions options = {});
    ~LiveServer();
    LiveServer(const LiveServer&) = delete;
    LiveServer& operator=(const LiveServer&) = delete;

    int port() const { return port_; }
    const std::string& host() const { return host_; }
    void poll(int timeoutMs);
    void close();                       // stops listening, disconnects clients, saves recorded traces
    bool closed() const { return closed_; }
    LiveProtocol& protocol() { return protocol_; }
    const LiveProtocol& protocol() const { return protocol_; }
    static double monotonicSeconds();

private:
    struct Client;
    std::string host_;
    int port_ = 0;
    bool closed_ = false;
    std::intptr_t listener_ = -1;
    int nextConn_ = 1;
    std::map<int, std::unique_ptr<Client>> clients_;
    LiveProtocol protocol_;
    void dropClient(int conn, std::vector<LiveOutgoing>& out);
    void deliver(std::vector<LiveOutgoing>& out);
};
