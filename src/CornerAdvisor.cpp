#include "CornerAdvisor.h"
#include "Match.h"

std::vector<std::string> cornerAdvice(const Match& match, int side, std::size_t maxLines) {
    std::vector<std::string> lines;
    if (side < 0 || side > 1 || maxLines == 0) return lines;
    const auto& f = match.fighter(side);
    const auto& own = match.stats(side);
    const auto& opponent = match.stats(1 - side);
    const auto& habits = match.habits(side).habits();
    const auto& other = match.habits(1 - side).habits();
    const auto add = [&](bool condition, const std::string& text) {
        if (condition && lines.size() < maxLines) lines.push_back(text);
    };
    // Priority is deliberate: immediate danger, efficiency, opponent reads, variety.
    add(f.getHealth() < 30, "You are hurt - protect yourself and reset");
    add(opponent.roundKnockdowns() > 0, "You were dropped - stay out of extended exchanges");
    add(f.getHeadDamage() > 45, "Your head is hurt - guard high and circle out");
    add(f.getLegDamage() > 30, "Your lead leg is hurt - stop eating low kicks");
    add(f.getBodyDamage() > 35, "Protect your body - those shots drain your stamina");
    add(f.getStamina() < 35, "Stamina is low - guard up and breathe");
    add(own.roundAttempts() >= 10 && own.roundLanded() * 3 < own.roundAttempts(),
        "Accuracy " + std::to_string(own.roundLanded()) + "/" + std::to_string(own.roundAttempts()) + " - pick your shots");
    add(opponent.roundDamage() > own.roundDamage() + 15, "You lost the damage exchange - exit after your shots");
    add(other.guardTimeShare > .35f, "He holds his guard - work the body or clinch");
    add(other.repeatShare > .45f && other.attacksPerMinute >= 15, "He repeats his attack - slip and counter");
    add(other.highKickShare > .25f, "Expect the high kick - keep range and punish the miss");
    add(other.grappleShare > .30f, "Expect the shot - keep space and punish his entry");
    add(other.dodgesPerMinute > 12, "He dodges early - feint then delay your second strike");
    add(other.retreatShare > .55f, "He backs off - close distance without chasing wildly");
    add(habits.repeatShare > .45f, "You are predictable - mix your targets and timing");
    add(own.roundKnockdowns() > 0, "You hurt him - stay patient and set up the finish");
    add(own.roundAttempts() == 0, "Start behind the jab - give the judges work to score");
    add(lines.empty(), "Keep your balance - breathe and pick your openings");
    return lines;
}
