#include "ReplayTrace.h"
#include "CustomFighter.h"
#include "FighterFactory.h"
#include "MiniJson.h"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
template<class T> T number(const std::string& text) {
    std::istringstream in(text); in.imbue(std::locale::classic());
    if constexpr (std::is_same_v<T, float>) {
        // Read floats through double: libc++ (macOS) rejects some float texts in operator>>(float&)
        // that libstdc++ and MSVC accept (e.g. subnormals). The text is %.9g of a float, so rounding
        // decimal -> double -> float gives the same float as a direct conversion.
        double value = 0; require(bool(in >> value), "Invalid numeric field");
        in >> std::ws; require(in.eof(), "Trailing numeric content");
        require(std::isfinite(value), "Float out of range");
        constexpr double kMax = std::numeric_limits<float>::max();
        // Values that round to +-FLT_MAX (below the midpoint to the next power of two, 2^103 above it).
        constexpr double kRoundsToMax = kMax + 0x1p103;
        if (std::abs(value) > kMax) {
            require(std::abs(value) < kRoundsToMax, "Float out of range");
            return static_cast<float>(value < 0 ? -kMax : kMax);
        }
        return static_cast<float>(value);
    } else {
        T value{}; require(bool(in >> value), "Invalid numeric field");
        in >> std::ws; require(in.eof(), "Trailing numeric content"); return value;
    }
}
void validate(const TraceHeader& h) {
    require(h.schemaVersion == 1 || h.schemaVersion == 2, "Unsupported trace schema");
    require((h.schemaVersion == 2) == (h.ruleset == Ruleset::Advanced), "Trace schema and ruleset disagree");
    // custom fighters are re-registered from fighter_defs, so their recorded index can exceed this process's roster
    const int limit = h.fighterDefs.empty() ? FighterFactory::count() : FighterFactory::builtinCount() + custom_fighters::kMaxCustom;
    require(h.fighterA >= 0 && h.fighterA < limit && h.fighterB >= 0 && h.fighterB < limit, "Invalid fighter");
    require(h.rounds >= 1 && h.rounds <= 5, "Invalid rounds");
    require(h.nativeSeed != 0, "Trace seed must be nonzero");
    require(std::isfinite(h.controlDt) && h.controlDt > 0 &&
            std::isfinite(static_cast<float>(h.controlDt)) && static_cast<float>(h.controlDt) > 0, "Invalid dt");
    for (const auto* s : {&h.engineVersion, &h.buildId, &h.label, &h.metadataJson})
        require(s->find_first_of("\r\n") == std::string::npos, "Multiline trace header");
}
void advancedCommand(std::ostream& out, const FighterCommand& c) {
    require(c.grapple >= GrappleAction::None && c.grapple < GrappleAction::Count, "Invalid grapple action");
    out << c.switchStance << ' ' << c.feint << ' ' << int(c.grapple) << ' ';
}
void advancedCommand(std::istream& in, FighterCommand& c) {
    int stance, feint, grapple;
    require(bool(in >> stance >> feint >> grapple), "Malformed command");
    require((stance == 0 || stance == 1) && (feint == 0 || feint == 1), "Invalid boolean");
    require(grapple >= 0 && grapple < int(GrappleAction::Count), "Invalid grapple action");
    c.switchStance = stance != 0; c.feint = feint != 0; c.grapple = static_cast<GrappleAction>(grapple);
}
void command(std::ostream& out, const FighterCommand& c) {
    require(std::isfinite(c.moveDir), "Nonfinite movement");
    require(int(c.attack) >= 0 && c.attack < AttackType::Count, "Invalid attack");
    // classic-locale defaultfloat with 9 significant digits is %.9g for a float.
    out << std::defaultfloat << std::setprecision(9) << c.moveDir << ' ' << c.fastStep << ' '
        << c.guard << ' ' << c.slip << ' ' << c.duck << ' ' << c.hasAttack << ' '
        << int(c.attack) << ' ' << c.special << ' ';
}
// Decimal floating-point text only: [+-] digits [. digits] [e [+-] digits] (or .digits). Standard
// libraries disagree on other spellings (MSVC accepts hexadecimal floats, libstdc++ does not), so
// anything else is rejected before conversion and every library reads the same files the same way.
bool decimalFloatText(const std::string& t) {
    std::size_t i = 0, digits = 0;
    if (i < t.size() && (t[i] == '+' || t[i] == '-')) ++i;
    while (i < t.size() && t[i] >= '0' && t[i] <= '9') { ++i; ++digits; }
    if (i < t.size() && t[i] == '.') { ++i; while (i < t.size() && t[i] >= '0' && t[i] <= '9') { ++i; ++digits; } }
    if (digits == 0) return false;
    if (i < t.size() && (t[i] == 'e' || t[i] == 'E')) {
        ++i; if (i < t.size() && (t[i] == '+' || t[i] == '-')) ++i;
        std::size_t exponent = 0;
        while (i < t.size() && t[i] >= '0' && t[i] <= '9') { ++i; ++exponent; }
        if (exponent == 0) return false;
    }
    return i == t.size();
}
void command(std::istream& in, FighterCommand& c) {
    int fast, guard, slip, duck, has, attack, special;
    std::string move;
    require(bool(in >> move) && decimalFloatText(move), "Malformed command");
    c.moveDir = number<float>(move);
    require(bool(in >> fast >> guard >> slip >> duck >> has >> attack >> special), "Malformed command");
    require(std::isfinite(c.moveDir), "Nonfinite movement");
    for (int b : {fast, guard, slip, duck, has, special}) require(b == 0 || b == 1, "Invalid boolean");
    require(attack >= 0 && attack < int(AttackType::Count), "Invalid attack");
    c.fastStep = fast != 0; c.guard = guard != 0; c.slip = slip != 0; c.duck = duck != 0;
    c.hasAttack = has != 0; c.attack = static_cast<AttackType>(attack); c.special = special != 0;
}
}
std::uint64_t hashObservation(const Observation& o) {
    std::uint64_t hash = UINT64_C(14695981039346656037);
    const auto add = [&](const auto& value) {
        unsigned char bytes[sizeof(value)]; std::memcpy(bytes, &value, sizeof(value));
        for (auto b : bytes) { hash ^= b; hash *= UINT64_C(1099511628211); }
    };
    for (const auto& f : o.fighters) {
        add(f.x); add(f.facing); add(f.health); add(f.stamina); add(f.headDamage); add(f.bodyDamage);
        add(f.legDamage); add(f.state); add(f.phase); add(f.attack); add(f.phaseProgress);
        add(f.specialCooldown); add(f.knockdowns);
    }
    add(o.distance); add(o.round); add(o.maxRounds); add(o.roundTimeLeft); add(o.roundPhase);
    add(o.over); add(o.winner); add(o.method); add(o.fightSeconds); return hash;
}
std::uint64_t hashObservationV2(const Observation& o, const AdvancedState* hidden) {
    std::uint64_t hash = hashObservation(o);
    const auto add = [&](const auto& value) {
        unsigned char bytes[sizeof(value)]; std::memcpy(bytes, &value, sizeof(value));
        for (auto b : bytes) { hash ^= b; hash *= UINT64_C(1099511628211); }
    };
    const auto& a = o.adv;
    add(a.ruleset); add(a.position); add(a.clinchControl); add(a.ground); add(a.top); add(a.submission);
    add(a.submissionAttacker); add(a.submissionProgress);
    for (const auto& f : a.fighters) {
        add(f.stance); add(f.stanceSwitchProgress); add(f.cageDistance); add(f.backToCage); add(f.attemptProgress);
        add(f.attempt); add(f.heldProgress); add(f.heldAction); add(f.recovery);
    }
    if (hidden) {
        for (int i = 0; i < 2; ++i) {
            const auto& t = hidden->attempt[i];
            add(t.action); add(t.elapsed); add(t.duration); add(t.bonus);
            add(hidden->progress[i]); add(hidden->progressAction[i]); add(hidden->recovery[i]);
            add(hidden->held[i]); add(hidden->guardHeld[i]); add(hidden->unanswered[i]); add(hidden->unansweredTimer[i]);
            add(hidden->submissionLockout[i]);
        }
        add(hidden->quiet); add(hidden->submission.elapsed);
    }
    return hash;
}
bool FightTrace::save(const std::string& path, std::string* error) const {
    try {
        validate(header);
        std::ofstream out(std::filesystem::u8path(path), std::ios::binary);
        out.imbue(std::locale::classic()); require(bool(out), "Cannot open trace for writing");
        const auto& h = header;
        out << "UFCTRACE " << h.schemaVersion << "\nengine_version=" << h.engineVersion << "\nbuild_id=" << h.buildId
            << "\nfighter_a=" << h.fighterA << "\nfighter_b=" << h.fighterB << "\nrounds=" << h.rounds;
        if (h.schemaVersion == 2) out << "\nruleset=" << toString(h.ruleset);
        if (!h.fighterDefs.empty()) out << "\nfighter_defs=" << h.fighterDefs;
        out << "\nnative_seed=" << h.nativeSeed << "\ncontrol_dt=" << std::setprecision(17) << h.controlDt
            << "\nstep_count=" << steps.size() << "\nlabel=" << h.label << "\nmetadata=" << h.metadataJson << "\n---\n";
        for (const auto& s : steps) {
            command(out, s.a);
            if (h.schemaVersion == 2) advancedCommand(out, s.a);
            command(out, s.b);
            if (h.schemaVersion == 2) advancedCommand(out, s.b);
            out << std::hex << s.stateHash << std::dec << '\n';
        }
        out << "END " << steps.size() << '\n'; out.flush(); require(bool(out), "Trace write failed");
        if (error) error->clear(); return true;
    } catch (const std::exception& e) { if (error) *error = e.what(); return false; }
}
bool FightTrace::load(const std::string& path, FightTrace& out, std::string* error) {
    try {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary); in.imbue(std::locale::classic());
        require(bool(in), "Cannot open trace"); std::string line;
        const auto get = [&]() { require(bool(std::getline(in, line)), "Truncated trace"); if (!line.empty() && line.back() == '\r') line.pop_back(); };
        get(); require(line == "UFCTRACE 1" || line == "UFCTRACE 2", "Unsupported or malformed trace schema");
        const int schema = line == "UFCTRACE 2" ? 2 : 1;
        std::map<std::string, std::string> fields;
        for (get(); line != "---"; get()) {
            auto eq = line.find('='); require(eq != std::string::npos, "Malformed header");
            require(fields.emplace(line.substr(0, eq), line.substr(eq + 1)).second, "Duplicate header");
            require(fields.size() <= (schema == 2 ? 12u : 11u), "Unknown header");
        }
        FightTrace result; auto& h = result.header;
        h.schemaVersion = schema;
        if (schema == 2) {
            require(fields.count("ruleset") && fields.at("ruleset") == "advanced", "Unsupported ruleset");
            h.ruleset = Ruleset::Advanced;
        } else require(!fields.count("ruleset"), "Unknown header");
        require(fields.size() == (schema == 2 ? 11u : 10u) + (fields.count("fighter_defs") ? 1u : 0u), "Unknown header");
        if (fields.count("fighter_defs")) {
            h.fighterDefs = fields.at("fighter_defs");
            require(h.fighterDefs.size() <= 2 * custom_fighters::kMaxDefinitionBytes + 64, "Fighter definitions too large");
        }
        h.engineVersion = fields.at("engine_version"); h.buildId = fields.at("build_id");
        h.fighterA = number<int>(fields.at("fighter_a")); h.fighterB = number<int>(fields.at("fighter_b"));
        h.rounds = number<int>(fields.at("rounds"));
        const auto seed = number<long long>(fields.at("native_seed"));
        require(seed > 0 && seed <= UINT32_MAX, "Invalid seed"); h.nativeSeed = static_cast<std::uint32_t>(seed);
        h.controlDt = number<double>(fields.at("control_dt"));
        h.label = fields.at("label"); h.metadataJson = fields.at("metadata"); validate(h);
        const auto count = number<long long>(fields.at("step_count"));
        require(count >= 0 && count <= std::numeric_limits<int>::max(), "Invalid step count");
        for (long long i = 0; i < count; ++i) {
            get(); std::istringstream row(line); row.imbue(std::locale::classic()); TraceStep step;
            command(row, step.a);
            if (schema == 2) advancedCommand(row, step.a);
            command(row, step.b);
            if (schema == 2) advancedCommand(row, step.b);
            std::string hash; require(bool(row >> hash) && hash.size() <= 16 && !hash.empty() &&
                hash.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos, "Invalid hash");
            step.stateHash = std::stoull(hash, nullptr, 16); row >> std::ws; require(row.eof(), "Extra step fields");
            result.steps.push_back(step);
        }
        get(); require(line == "END " + std::to_string(count), "Truncated trace or wrong END count");
        in >> std::ws; require(in.eof(), "Content after END");
        out = std::move(result); if (error) error->clear(); return true;
    } catch (const std::exception& e) { if (error) *error = e.what(); return false; }
}
TracePlayer::TracePlayer(FightTrace trace) : trace_(std::move(trace)) {
    validate(trace_.header); MatchConfig config; config.rounds = trace_.header.rounds; config.seed = trace_.header.nativeSeed;
    config.ruleset = trace_.header.ruleset;
    int a = trace_.header.fighterA, b = trace_.header.fighterB;
    if (!trace_.header.fighterDefs.empty()) {
        // re-register the recorded definitions; indices are process-local, so map them to this process
        json::Value defs; std::string error;
        require(json::parse(trace_.header.fighterDefs, defs, &error) && defs.isObject(), "Malformed fighter definitions");
        for (const auto& m : defs.members()) {
            require(m.first == "0" || m.first == "1", "Malformed fighter definitions");
            const int index = custom_fighters::registerFighter(m.second.dump());
            (m.first == "0" ? a : b) = index;
        }
    }
    env_ = std::make_unique<FightEnv>(a, b, config);
}
bool TracePlayer::done() const { return mismatchAt_ >= 0 || next_ >= stepCount(); }
bool TracePlayer::stepOnce() {
    if (done()) return verified();
    const auto& s = trace_.steps[next_];
    auto result = env_->step(s.a, s.b, static_cast<float>(trace_.header.controlDt));
    lastEvents_ = std::move(result.events);
    const std::uint64_t hash = trace_.header.schemaVersion == 2
        ? hashObservationV2(result.observation, &env_->match().advanced()) : hashObservation(result.observation);
    if (hash != s.stateHash) mismatchAt_ = next_;
    ++next_; return verified();
}
