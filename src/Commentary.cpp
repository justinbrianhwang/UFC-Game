#include "Commentary.h"
#include <algorithm>

namespace {
using T = MatchEvent::Type;
const std::vector<std::string>* templatesFor(T t) {
    static const std::vector<std::string> ko{"{A} puts {B} away! It's over!", "Lights out - {A} finishes it!"},
        tko{"The referee steps in - {A} wins by TKO!", "{B} is taking too much, the referee stops it!"},
        sub{"{B} taps! {A} wins by submission!", "{A} locks it in and gets the tap!"},
        decision{"We go to the judges' scorecards.", "Three rounds in the books - it goes to a decision."},
        knockdown{"{A} drops {B}!", "Down goes {B}!"},
        takedown{"{A} shoots and completes the takedown!", "{A} takes it to the mat!"},
        defended{"{A} stuffs the shot!", "Great takedown defence from {A}."},
        sweep{"{A} sweeps from the bottom!", "Beautiful reversal by {A}!"},
        subAttempt{"{A} is hunting for a submission!", "{A} goes for the finish on the ground!"},
        subEscape{"{A} escapes the submission!", "{A} slips out of danger!"},
        advance{"{A} advances to a better position.", "{A} passes and improves position."},
        escape{"{A} works back to a better position.", "{A} escapes the bottom position."},
        standUp{"{A} gets back to the feet.", "Back on the feet."},
        clinch{"{A} ties {B} up in the clinch.", "They're locked up in the clinch."},
        counter{"Beautiful counter from {A}!", "{A} times that perfectly!"},
        perfectDodge{"{B} makes {A} miss!", "Slick head movement from {B}."},
        breakRef{"The referee separates them.", "The referee calls for a break."},
        roundEnd{"That's the end of the round.", "The bell sounds to end the round."},
        fight{"Here we go!", "They touch gloves and we're under way."};
    switch (t) {
    case T::KO: return &ko; case T::TKO: return &tko; case T::Submission: return &sub; case T::Decision: return &decision;
    case T::Knockdown: return &knockdown; case T::TakedownLanded: return &takedown; case T::TakedownDefended: return &defended;
    case T::Sweep: return &sweep; case T::SubmissionAttempt: return &subAttempt; case T::SubmissionEscaped: return &subEscape;
    case T::PositionAdvanced: return &advance; case T::Escape: return &escape; case T::StandUp: return &standUp;
    case T::ClinchEntered: return &clinch; case T::CounterHit: return &counter; case T::PerfectDodge: return &perfectDodge;
    case T::RefereeBreak: return &breakRef; case T::RoundEnd: return &roundEnd; case T::Fight: return &fight;
    default: return nullptr;
    }
}
std::string fill(std::string s, const std::string& a, const std::string& b) {
    for (auto [key, value] : {std::pair<const char*, const std::string*>{"{A}", &a}, {"{B}", &b}})
        for (std::size_t p; (p = s.find(key)) != std::string::npos;) s.replace(p, 3, *value);
    return s;
}
}  // namespace

int Commentary::priority(MatchEvent::Type t) {
    switch (t) {
    case T::KO: case T::TKO: case T::Submission: case T::Decision: return 5;
    case T::Knockdown: return 4;
    case T::TakedownLanded: case T::Sweep: case T::SubmissionAttempt: case T::SubmissionEscaped: case T::RoundEnd: return 3;
    case T::CounterHit: case T::PerfectDodge: case T::PositionAdvanced: case T::Escape: case T::StandUp: case T::RefereeBreak:
    case T::TakedownDefended: return 2;
    case T::ClinchEntered: case T::Fight: return 1;
    default: return 0;
    }
}

void Commentary::reset(unsigned seed) {
    rng_.seed(seed == 0 ? 1u : seed);
    lastTime_ = -100.0f;
    lastTemplate_.clear();
}

std::vector<CommentaryLine> Commentary::onEvents(const std::vector<MatchEvent>& events, float now,
                                                 const std::array<std::string, 2>& names) {
    std::vector<CommentaryLine> out;
    if (!enabled_) return out;
    std::vector<const MatchEvent*> candidates;
    for (const auto& e : events) if (templatesFor(e.type)) candidates.push_back(&e);
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const MatchEvent* a, const MatchEvent* b) { return priority(a->type) > priority(b->type); });
    for (const MatchEvent* e : candidates) {
        if (out.size() >= 2) break;
        const int p = priority(e->type);
        if (p < 3 && now - lastTime_ < minGap_) continue;
        const auto& options = *templatesFor(e->type);
        std::size_t pick = std::uniform_int_distribution<std::size_t>(0, options.size() - 1)(rng_);
        if (options[pick] == lastTemplate_ && options.size() > 1) pick = (pick + 1) % options.size();
        lastTemplate_ = options[pick];
        const int a = e->fighter >= 0 && e->fighter <= 1 ? e->fighter : 0;
        out.push_back({fill(options[pick], names[a], names[1 - a]), p, now, e->type, a});
        lastTime_ = now;
    }
    return out;
}
