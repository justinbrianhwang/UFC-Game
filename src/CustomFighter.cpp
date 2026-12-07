#include "CustomFighter.h"
#include "FighterFactory.h"
#include "MiniJson.h"
#include <cmath>
#include <cstdio>
#include <mutex>
#include <sstream>
#include <stdexcept>

namespace {
const char* kStyles[] = {"pressure_boxer", "counter_striker", "pocket_boxer", "all_rounder", "volume_striker",
                         "power_striker", "grappler", "wrestler"};
const char* kStyleNames[] = {"Pressure Boxer", "Counter Striker", "Pocket Boxer", "All-Rounder", "Volume Striker",
                             "Power Striker", "Grappler", "Wrestler"};
const char* kStrikes[] = {"jab", "cross", "hook", "uppercut", "body_punch", "low_kick", "middle_kick", "high_kick"};

void fail(const std::string& why) { throw std::invalid_argument("custom fighter: " + why); }

std::string text(const json::Value& o, const char* key, std::size_t maxLen, bool required = true) {
    const json::Value* v = o.find(key);
    if (!v || v->isNull()) { if (required) fail(std::string("missing ") + key); return {}; }
    if (!v->isString()) fail(std::string(key) + " must be a string");
    const std::string s = v->asString();
    if (s.size() > maxLen) fail(std::string(key) + " is too long");
    for (unsigned char c : s) if (c < 0x20 || c > 0x7e) fail(std::string(key) + " must be printable ASCII");
    return s;
}
int integer(const json::Value& o, const char* key, int lo, int hi) {
    const json::Value* v = o.find(key);
    if (!v || !v->isNumber()) fail(std::string("missing or non-numeric ") + key);
    const double d = v->asDouble();
    if (d != std::floor(d) || d < lo || d > hi) fail(std::string(key) + " must be an integer in " + std::to_string(lo) + ".." + std::to_string(hi));
    return static_cast<int>(d);
}
RGBA colour(const json::Value& o, const char* key, RGBA fallback) {
    const json::Value* v = o.find(key);
    if (!v) return fallback;
    const std::string s = v->isString() ? v->asString() : "";
    if (s.size() != 7 || s[0] != '#') fail(std::string(key) + " must look like #rrggbb");
    unsigned r = 0, g = 0, b = 0;
    if (std::sscanf(s.c_str() + 1, "%2x%2x%2x", &r, &g, &b) != 3) fail(std::string(key) + " must look like #rrggbb");
    return RGBA{static_cast<unsigned char>(r), static_cast<unsigned char>(g), static_cast<unsigned char>(b), 255};
}
std::string hex(RGBA c) { char b[8]; std::snprintf(b, sizeof b, "#%02x%02x%02x", c.r, c.g, c.b); return b; }
std::string quote(const std::string& s) { json::Value v = json::Value::string(s); return v.dump(); }

std::mutex& mutex() { static std::mutex m; return m; }
std::vector<CustomFighterDef>& registry() { static std::vector<CustomFighterDef> r; return r; }
}  // namespace

namespace custom_fighters {

int builtinCount() { return 8; }

CustomFighterDef parse(const std::string& source) {
    if (source.size() > kMaxDefinitionBytes) fail("definition larger than 16 KiB");
    json::Value root; std::string error;
    if (!json::parse(source, root, &error) || !root.isObject()) fail("not a JSON object (" + error + ")");
    static const char* allowed[] = {"format", "id", "name", "short_name", "nickname", "archetype", "stance", "stats", "look", "special", "description"};
    for (const auto& m : root.members()) {
        bool ok = false;
        for (const char* a : allowed) ok |= m.first == a;
        if (!ok) fail("unknown field " + m.first);
    }
    if (text(root, "format", 20) != "ufc-fighter-1") fail("format must be \"ufc-fighter-1\"");
    CustomFighterDef d;
    FighterProfile& p = d.profile;
    p.id = text(root, "id", 32);
    if (p.id.size() < 3) fail("id must have 3..32 characters");
    for (char c : p.id) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) fail("id may contain only a-z, 0-9 and _");
    for (int i = 0; i < builtinCount(); ++i)
        if (FighterFactory::roster()[static_cast<std::size_t>(i)].id == p.id) fail("id is a built-in fighter");
    p.name = text(root, "name", 40);
    p.shortName = text(root, "short_name", 20, false); if (p.shortName.empty()) p.shortName = p.name.substr(0, 20);
    p.nickname = text(root, "nickname", 32, false);
    p.country = "Fictional";
    const std::string arch = text(root, "archetype", 20);
    int style = -1;
    for (int i = 0; i < 8; ++i) if (arch == kStyles[i]) style = i;
    if (style < 0) fail("unknown archetype " + arch);
    p.style = static_cast<FightStyle>(style); p.styleName = kStyleNames[style];
    p.styleDesc = text(root, "description", 120, false);
    const std::string stance = root.find("stance") ? text(root, "stance", 10) : "orthodox";
    if (stance != "orthodox" && stance != "southpaw") fail("stance must be orthodox or southpaw");
    p.stance = stance == "southpaw" ? Stance::Southpaw : Stance::Orthodox;
    const json::Value* stats = root.find("stats");
    if (!stats || !stats->isObject()) fail("missing stats");
    p.stats = {integer(*stats, "power", 50, 100), integer(*stats, "speed", 50, 100), integer(*stats, "stamina", 50, 100),
               integer(*stats, "defense", 50, 100), integer(*stats, "grappling", 50, 100)};
    if (stats->members().size() != 5) fail("stats must have exactly power, speed, stamina, defense, grappling");
    if (const json::Value* look = root.find("look")) {
        if (!look->isObject()) fail("look must be an object");
        p.look.skin = colour(*look, "skin", p.look.skin); p.look.hair = colour(*look, "hair", p.look.hair);
        p.look.trunks = colour(*look, "trunks", p.look.trunks); p.look.trunksTrim = colour(*look, "trim", p.look.trunksTrim);
        p.look.gloves = colour(*look, "gloves", p.look.gloves);
        if (look->find("hair_style")) p.look.hairStyle = integer(*look, "hair_style", 0, 4);
        if (look->find("beard")) p.look.beard = integer(*look, "beard", 0, 2);
        if (const json::Value* t = look->find("tattoos")) { if (!t->isBool()) fail("tattoos must be true or false"); p.look.tattoos = t->asBool(); }
        if (const json::Value* b = look->find("bulk")) {
            if (!b->isNumber() || b->asDouble() < 0.9 || b->asDouble() > 1.15) fail("bulk must be 0.9..1.15");
            p.look.bulk = static_cast<float>(b->asDouble());
        }
    }
    const json::Value* special = root.find("special");
    if (!special || !special->isObject()) fail("missing special");
    p.specialName = text(*special, "name", 40);
    p.specialDesc = text(*special, "description", 120, false);
    const std::string kind = text(*special, "kind", 12);
    if (kind == "strikes") {
        d.specialKind = SpecialKind::Strikes;
        const json::Value* seq = special->find("sequence");
        if (!seq || !seq->isArray() || seq->items().size() < 2 || seq->items().size() > 4) fail("strikes special needs a sequence of 2..4 techniques");
        for (const auto& item : seq->items()) {
            int t = -1;
            for (int i = 0; i < 8; ++i) if (item.isString() && item.asString() == kStrikes[i]) t = i;
            if (t < 0) fail("unknown technique in sequence");
            d.sequence.push_back(static_cast<AttackType>(t));
        }
    } else if (kind == "takedown") d.specialKind = SpecialKind::Takedown;
    else if (kind == "submission") d.specialKind = SpecialKind::Submission;
    else fail("special kind must be strikes, takedown or submission");
    d.specialCooldown = static_cast<float>(integer(*special, "cooldown", 6, 12));
    const int total = p.stats.power + p.stats.speed + p.stats.stamina + p.stats.defense + p.stats.grappling;
    d.balanced = total <= 440;
    for (int v : {p.stats.power, p.stats.speed, p.stats.stamina, p.stats.defense, p.stats.grappling}) d.balanced &= v >= 60 && v <= 95;
    // canonical text: fixed key order, normalised values (what traces store and fingerprints cover)
    std::ostringstream c;
    c << "{\"format\":\"ufc-fighter-1\",\"id\":" << quote(p.id) << ",\"name\":" << quote(p.name) << ",\"short_name\":" << quote(p.shortName)
      << ",\"nickname\":" << quote(p.nickname) << ",\"archetype\":" << quote(arch) << ",\"stance\":" << quote(stance)
      << ",\"description\":" << quote(p.styleDesc)
      << ",\"stats\":{\"power\":" << p.stats.power << ",\"speed\":" << p.stats.speed << ",\"stamina\":" << p.stats.stamina
      << ",\"defense\":" << p.stats.defense << ",\"grappling\":" << p.stats.grappling << "}"
      << ",\"look\":{\"skin\":\"" << hex(p.look.skin) << "\",\"hair\":\"" << hex(p.look.hair) << "\",\"trunks\":\"" << hex(p.look.trunks)
      << "\",\"trim\":\"" << hex(p.look.trunksTrim) << "\",\"gloves\":\"" << hex(p.look.gloves) << "\",\"hair_style\":" << p.look.hairStyle
      << ",\"beard\":" << p.look.beard << ",\"tattoos\":" << (p.look.tattoos ? "true" : "false") << ",\"bulk\":" << std::lround(p.look.bulk * 100) / 100.0
      << "},\"special\":{\"name\":" << quote(p.specialName) << ",\"description\":" << quote(p.specialDesc) << ",\"kind\":" << quote(kind);
    if (kind == "strikes") {
        c << ",\"sequence\":[";
        for (std::size_t i = 0; i < d.sequence.size(); ++i) c << (i ? "," : "") << '"' << kStrikes[static_cast<int>(d.sequence[i])] << '"';
        c << "]";
    }
    c << ",\"cooldown\":" << static_cast<int>(d.specialCooldown) << "}}";
    d.canonical = c.str();
    std::uint64_t h = UINT64_C(14695981039346656037);
    for (unsigned char ch : d.canonical) { h ^= ch; h *= UINT64_C(1099511628211); }
    char buf[17]; std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    d.fingerprint = buf;
    return d;
}

int registerFighter(const std::string& json) {
    CustomFighterDef d = parse(json);
    std::lock_guard<std::mutex> lock(mutex());
    auto& reg = registry();
    for (std::size_t i = 0; i < reg.size(); ++i) {
        if (reg[i].canonical == d.canonical) return builtinCount() + static_cast<int>(i);
        if (reg[i].profile.id == d.profile.id) fail("id " + d.profile.id + " is already registered with a different definition");
    }
    if (static_cast<int>(reg.size()) >= kMaxCustom) fail("too many custom fighters (64)");
    reg.push_back(d);
    FighterFactory::appendProfile(d.profile);
    return builtinCount() + static_cast<int>(reg.size()) - 1;
}

const CustomFighterDef* get(int index) {
    std::lock_guard<std::mutex> lock(mutex());
    const int i = index - builtinCount();
    return i >= 0 && i < static_cast<int>(registry().size()) ? &registry()[static_cast<std::size_t>(i)] : nullptr;
}
}  // namespace custom_fighters

SpecialMove CustomFighter::specialAttack() const {
    SpecialMove move;
    move.name = profile_.specialName;
    move.description = profile_.specialDesc;
    move.kind = def_.specialKind;
    move.cooldown = def_.specialCooldown;
    if (def_.specialKind == SpecialKind::Strikes) {
        move.staminaCost = 30.0f;
        for (AttackType t : def_.sequence) {
            AttackData step = AttackData::get(t);
            step.damage *= 1.1f; step.staminaCost = 0;
            move.steps.push_back(step);
        }
    } else {
        move.staminaCost = 36.0f;
        AttackData step = AttackData::get(AttackType::Takedown);
        step.damage *= def_.specialKind == SpecialKind::Submission ? 1.6f : 1.4f;
        step.staminaCost = 0;
        move.steps.push_back(step);
        if (def_.specialKind == SpecialKind::Submission) move.steps[0].range = 90;
    }
    return move;
}
