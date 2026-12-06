#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include "FightEnv.h"
#include "ReplayTrace.h"
#include "NativeController.h"
#include "FighterFactory.h"
#include "Version.h"
#include "LiveServer.h"
#include <stdexcept>
namespace py = pybind11;

py::dict fighterDict(const FighterObservation& o) {
    py::dict d;
    d["x"] = o.x;
    d["facing"] = o.facing;
    d["health"] = o.health;
    d["stamina"] = o.stamina;
    d["headDamage"] = o.headDamage;
    d["bodyDamage"] = o.bodyDamage;
    d["legDamage"] = o.legDamage;
    d["state"] = int(o.state);
    d["phase"] = int(o.phase);
    d["attack"] = int(o.attack);
    d["phaseProgress"] = o.phaseProgress;
    d["specialCooldown"] = o.specialCooldown;
    d["knockdowns"] = o.knockdowns;
    return d;
}
py::dict observationDict(const Observation& o) {
    py::dict d; py::list fighters;
    for (const auto& f : o.fighters) fighters.append(fighterDict(f));
    d["fighters"] = fighters;
    d["distance"] = o.distance;
    d["round"] = o.round;
    d["maxRounds"] = o.maxRounds;
    d["roundTimeLeft"] = o.roundTimeLeft;
    d["roundPhase"] = int(o.roundPhase);
    d["over"] = o.over;
    d["winner"] = o.winner;
    d["method"] = int(o.method);
    d["fightSeconds"] = o.fightSeconds;
    return d;
}
void sideCheck(int side) { if (side != 0 && side != 1) throw std::invalid_argument("side must be 0 or 1"); }
py::dict statistics(const FightStatistics& s, float actualDealt) {
    py::dict d;
    d["damage_dealt"] = actualDealt; d["damage_taken"] = s.damageTaken();
    d["calculated_damage_dealt"] = s.damageDealt();
    d["landed"] = s.landedStrikes(); d["attempts"] = s.totalStrikes();
    d["knockdowns"] = s.knockdowns(); d["counters"] = s.counterHits(); d["perfect_dodges"] = s.perfectDodges();
    return d;
}
py::dict resultDict(const MatchResult& r) {
    py::dict d; d["over"] = r.over; d["winner"] = r.winner; d["method"] = toString(r.method);
    d["round"] = r.endRound; d["end_time"] = r.endTime; d["seconds"] = r.totalSeconds; d["score"] = r.score;
    return d;
}
FightTrace loadTrace(const std::string& path) {
    FightTrace trace; std::string error;
    if (!FightTrace::load(path, trace, &error)) throw std::runtime_error(error);
    return trace;
}
PYBIND11_MODULE(_core, m) {
    m.attr("ENGINE_VERSION") = kEngineVersion; m.attr("NATIVE_API_VERSION") = kNativeApiVersion;
    m.def("build_id", &buildId); m.def("native_seed_for", &FightEnv::nativeSeedFor);
    m.def("hash_observation", &hashObservation);
    py::enum_<AttackType>(m, "AttackType")
        .value("Jab", AttackType::Jab)
        .value("Cross", AttackType::Cross)
        .value("Hook", AttackType::Hook)
        .value("Uppercut", AttackType::Uppercut)
        .value("BodyPunch", AttackType::BodyPunch)
        .value("LowKick", AttackType::LowKick)
        .value("MiddleKick", AttackType::MiddleKick)
        .value("HighKick", AttackType::HighKick)
        .value("Takedown", AttackType::Takedown)
        .value("Clinch", AttackType::Clinch)
        .value("Special", AttackType::Special)
        .value("Count", AttackType::Count)
        ;
    py::enum_<FighterState>(m, "FighterState")
        .value("Idle", FighterState::Idle)
        .value("Walking", FighterState::Walking)
        .value("Attacking", FighterState::Attacking)
        .value("Guarding", FighterState::Guarding)
        .value("Dodging", FighterState::Dodging)
        .value("HitStun", FighterState::HitStun)
        .value("Knockdown", FighterState::Knockdown)
        .value("Knockout", FighterState::Knockout)
        .value("Victory", FighterState::Victory)
        ;
    py::enum_<AttackPhase>(m, "AttackPhase")
        .value("None", AttackPhase::None)
        .value("Startup", AttackPhase::Startup)
        .value("Active", AttackPhase::Active)
        .value("Recovery", AttackPhase::Recovery)
        ;
    py::enum_<Difficulty>(m, "Difficulty")
        .value("Easy", Difficulty::Easy)
        .value("Normal", Difficulty::Normal)
        .value("Hard", Difficulty::Hard)
        .value("Champion", Difficulty::Champion)
        ;
    py::enum_<FinishMethod>(m, "FinishMethod")
        .value("None", FinishMethod::None)
        .value("KO", FinishMethod::KO)
        .value("TKO", FinishMethod::TKO)
        .value("Submission", FinishMethod::Submission)
        .value("Decision", FinishMethod::Decision)
        .value("Draw", FinishMethod::Draw)
        ;
    py::enum_<RoundManager::Phase>(m, "RoundPhase")
        .value("Intro", RoundManager::Phase::Intro)
        .value("Fighting", RoundManager::Phase::Fighting)
        .value("Break", RoundManager::Phase::Break)
        .value("Finished", RoundManager::Phase::Finished)
        ;
    py::enum_<MatchEvent::Type>(m, "EventType")
        .value("AttackStarted", MatchEvent::Type::AttackStarted)
        .value("Hit", MatchEvent::Type::Hit)
        .value("Blocked", MatchEvent::Type::Blocked)
        .value("Missed", MatchEvent::Type::Missed)
        .value("Dodged", MatchEvent::Type::Dodged)
        .value("PerfectDodge", MatchEvent::Type::PerfectDodge)
        .value("CounterHit", MatchEvent::Type::CounterHit)
        .value("Combo", MatchEvent::Type::Combo)
        .value("Special", MatchEvent::Type::Special)
        .value("Knockdown", MatchEvent::Type::Knockdown)
        .value("KO", MatchEvent::Type::KO)
        .value("TKO", MatchEvent::Type::TKO)
        .value("Submission", MatchEvent::Type::Submission)
        .value("RoundStart", MatchEvent::Type::RoundStart)
        .value("Fight", MatchEvent::Type::Fight)
        .value("RoundEnd", MatchEvent::Type::RoundEnd)
        .value("Bell", MatchEvent::Type::Bell)
        .value("Decision", MatchEvent::Type::Decision)
        ;
    py::enum_<FightStyle>(m, "FightStyle")
        .value("PressureBoxer", FightStyle::PressureBoxer)
        .value("CounterStriker", FightStyle::CounterStriker)
        .value("PocketBoxer", FightStyle::PocketBoxer)
        .value("AllRounder", FightStyle::AllRounder)
        .value("VolumeStriker", FightStyle::VolumeStriker)
        .value("PowerStriker", FightStyle::PowerStriker)
        .value("Grappler", FightStyle::Grappler)
        .value("Wrestler", FightStyle::Wrestler)
        ;
    py::class_<FighterCommand>(m, "FighterCommand")
        .def(py::init<>())
        .def_readwrite("moveDir", &FighterCommand::moveDir)
        .def_readwrite("fastStep", &FighterCommand::fastStep)
        .def_readwrite("guard", &FighterCommand::guard)
        .def_readwrite("slip", &FighterCommand::slip)
        .def_readwrite("duck", &FighterCommand::duck)
        .def_readwrite("hasAttack", &FighterCommand::hasAttack)
        .def_readwrite("attack", &FighterCommand::attack)
        .def_readwrite("special", &FighterCommand::special)
        ;
    py::class_<FighterObservation>(m, "FighterObservation")
        .def_readonly("x", &FighterObservation::x)
        .def_readonly("facing", &FighterObservation::facing)
        .def_readonly("health", &FighterObservation::health)
        .def_readonly("stamina", &FighterObservation::stamina)
        .def_readonly("headDamage", &FighterObservation::headDamage)
        .def_readonly("bodyDamage", &FighterObservation::bodyDamage)
        .def_readonly("legDamage", &FighterObservation::legDamage)
        .def_readonly("state", &FighterObservation::state)
        .def_readonly("phase", &FighterObservation::phase)
        .def_readonly("attack", &FighterObservation::attack)
        .def_readonly("phaseProgress", &FighterObservation::phaseProgress)
        .def_readonly("specialCooldown", &FighterObservation::specialCooldown)
        .def_readonly("knockdowns", &FighterObservation::knockdowns)
        .def("to_dict", &fighterDict)
        ;
    py::class_<Observation>(m, "Observation")
        .def_readonly("fighters", &Observation::fighters)
        .def_readonly("distance", &Observation::distance)
        .def_readonly("round", &Observation::round)
        .def_readonly("maxRounds", &Observation::maxRounds)
        .def_readonly("roundTimeLeft", &Observation::roundTimeLeft)
        .def_readonly("roundPhase", &Observation::roundPhase)
        .def_readonly("over", &Observation::over)
        .def_readonly("winner", &Observation::winner)
        .def_readonly("method", &Observation::method)
        .def_readonly("fightSeconds", &Observation::fightSeconds)
        .def("to_dict", &observationDict)
        ;
    py::class_<MatchEvent>(m, "MatchEvent")
        .def_readonly("type", &MatchEvent::type)
        .def_readonly("fighter", &MatchEvent::fighter)
        .def_readonly("text", &MatchEvent::text)
        .def_readonly("x", &MatchEvent::x)
        .def_readonly("y", &MatchEvent::y)
        .def_readonly("magnitude", &MatchEvent::magnitude)
        .def_readonly("attack", &MatchEvent::attack)
        .def_readonly("heavy", &MatchEvent::heavy)
        ;
    py::class_<StepResult>(m, "StepResult")
        .def_readonly("observation", &StepResult::observation)
        .def_readonly("events", &StepResult::events)
        .def_readonly("done", &StepResult::done)
        ;
    m.def("roster", []() {
        py::list result;
        for (const auto& p : FighterFactory::roster()) {
            py::dict d, stats; d["id"] = p.id; d["name"] = p.name; d["style"] = int(p.style); d["style_name"] = p.styleName;
            stats["power"] = p.stats.power; stats["speed"] = p.stats.speed; stats["stamina"] = p.stats.stamina;
            stats["defense"] = p.stats.defense; stats["grappling"] = p.stats.grappling; d["stats"] = stats; result.append(d);
        } return result;
    });
    py::class_<FightEnv>(m, "FightEnv")
        .def(py::init([](int a, int b, int rounds) {
            if (a < 0 || a >= FighterFactory::count() || b < 0 || b >= FighterFactory::count())
                throw std::invalid_argument("Invalid roster index");
            if (rounds < 1 || rounds > 5) throw std::invalid_argument("rounds must be 1..5");
            MatchConfig c; c.rounds = rounds; c.seed = 1;
            return std::make_unique<FightEnv>(a, b, c);
        }), py::arg("fighter_a"), py::arg("fighter_b"), py::arg("rounds") = 3)
        .def("reset", &FightEnv::reset, py::arg("native_seed"))
        .def("step", &FightEnv::step, py::arg("cmd_a"), py::arg("cmd_b"), py::arg("dt") = 1.0f / 60.0f,
             py::call_guard<py::gil_scoped_release>())
        .def("observe", py::overload_cast<>(&FightEnv::observe, py::const_))
        .def("stats", [](const FightEnv& e, int side) { sideCheck(side); return statistics(e.match().stats(side), e.match().stats(1-side).damageTaken()); })
        .def("result", [](const FightEnv& e) { return resultDict(e.match().result()); })
        .def_property_readonly("fight_seconds", [](const FightEnv& e) { return e.match().fightSeconds(); })
        .def("start_recording", &FightEnv::startRecording, py::arg("label") = "", py::arg("metadata_json") = "")
        .def("stop_recording", &FightEnv::stopRecording)
        .def("trace", [](const FightEnv& e) {
            const auto& t = e.trace(); const auto& h = t.header; py::dict header, result; py::list steps;
            header["schema_version"] = h.schemaVersion; header["engine_version"] = h.engineVersion;
            header["build_id"] = h.buildId; header["fighter_a"] = h.fighterA; header["fighter_b"] = h.fighterB;
            header["rounds"] = h.rounds; header["native_seed"] = h.nativeSeed; header["control_dt"] = h.controlDt;
            header["label"] = h.label; header["metadata_json"] = h.metadataJson;
            for (const auto& step : t.steps) {
                py::dict row; row["a"] = py::cast(FighterCommand(step.a)); row["b"] = py::cast(FighterCommand(step.b));
                row["state_hash"] = step.stateHash; steps.append(row);
            }
            result["header"] = header; result["steps"] = steps; return result;
        })
        .def_property_readonly("recording", &FightEnv::recording)
        .def_property_readonly("trace_steps", [](const FightEnv& e) { return e.trace().steps.size(); })
        .def("save_trace", [](const FightEnv& e, const std::string& path) {
            std::string error; if (!e.trace().save(path, &error)) throw std::runtime_error(error);
        });
    py::class_<NativeController>(m, "NativeController")
        .def(py::init<FightStyle,Difficulty,bool,unsigned>(), py::arg("style"), py::arg("difficulty"),
            py::arg("adaptive"), py::arg("seed"))
        .def(py::init<int,Difficulty,bool,unsigned>(), py::arg("fighter"), py::arg("difficulty") = Difficulty::Normal,
            py::arg("adaptive") = false, py::arg("seed") = 1)
        .def("reset", &NativeController::reset)
        .def("act", &NativeController::act, py::arg("env"), py::arg("side"), py::arg("dt") = 1.0f / 60.0f,
             py::call_guard<py::gil_scoped_release>());
    py::class_<TracePlayer>(m, "TracePlayer")
        .def(py::init([](const std::string& path) { return std::make_unique<TracePlayer>(loadTrace(path)); }))
        .def("step_once", &TracePlayer::stepOnce, py::call_guard<py::gil_scoped_release>())
        .def_property_readonly("done", &TracePlayer::done)
        .def_property_readonly("verified", &TracePlayer::verified)
        .def_property_readonly("mismatch_at", &TracePlayer::mismatchAt)
        .def_property_readonly("step_index", &TracePlayer::stepIndex)
        .def_property_readonly("step_count", &TracePlayer::stepCount)
        .def("observe", [](const TracePlayer& p) { return p.env().observe(); });
    m.def("replay_and_verify", [](const std::string& path) {
        TracePlayer p(loadTrace(path));
        { py::gil_scoped_release release; while (!p.done()) p.stepOnce(); }
        py::dict d; d["verified"] = p.verified(); d["mismatch_at"] = p.mismatchAt();
        d["steps"] = p.stepIndex(); d["step_count"] = p.stepCount(); d["build_id"] = p.trace().header.buildId;
        return d;
    });
    m.def("simulate_bout", [](int a,int b,Difficulty da,Difficulty db,unsigned seed,bool adaptive,int rounds,float cap) {
        BoutResult r;
        { py::gil_scoped_release release; r = simulateBout(a,b,da,db,seed,adaptive,rounds,cap); }
        py::dict d; d["winner"] = r.winnerSide; d["method"] = toString(r.method); d["round"] = r.round;
        d["seconds"] = r.seconds; d["capped"] = r.capped;
        d["stats"] = py::make_tuple(statistics(r.stats[0], r.stats[1].damageTaken()), statistics(r.stats[1], r.stats[0].damageTaken()));
        return d;
    }, py::arg("fighter_a"),py::arg("fighter_b"),py::arg("difficulty_a"),py::arg("difficulty_b"),py::arg("seed"),
       py::arg("adaptive")=false,py::arg("rounds")=3,py::arg("max_seconds")=900.0f);

    // local live-simulation server (docs/PROTOCOL.md); poll() releases the GIL while waiting
    m.attr("LIVE_PROTOCOL_VERSION") = kLiveProtocolVersion;
    m.attr("LIVE_MAX_MESSAGE_BYTES") = static_cast<int>(kLiveMaxMessageBytes);
    py::class_<LiveOptions>(m, "LiveOptions")
        .def(py::init<>())
        .def_readwrite("trace_dir", &LiveOptions::traceDir)
        .def_readwrite("max_sessions", &LiveOptions::maxSessions)
        .def_readwrite("max_connections", &LiveOptions::maxConnections)
        .def_readwrite("handshake_timeout", &LiveOptions::handshakeTimeout)
        .def_readwrite("reattach_timeout", &LiveOptions::reattachTimeout)
        .def_readwrite("action_timeout", &LiveOptions::actionTimeout);
    py::class_<LiveServer>(m, "LiveServer")
        .def(py::init<const std::string&, int, LiveOptions>(), py::arg("host") = "127.0.0.1", py::arg("port") = 8765,
             py::arg("options") = LiveOptions())
        .def_property_readonly("port", &LiveServer::port)
        .def_property_readonly("host", &LiveServer::host)
        .def_property_readonly("closed", &LiveServer::closed)
        .def_property_readonly("connection_count", [](const LiveServer& s) { return s.protocol().connectionCount(); })
        .def("poll", &LiveServer::poll, py::arg("timeout_ms") = 100, py::call_guard<py::gil_scoped_release>())
        .def("close", &LiveServer::close);
}
