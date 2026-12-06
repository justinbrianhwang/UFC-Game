#pragma once
#include "Fighter.h"
#include <cmath>

// Reproducible habit probes, with the v2.0.2 human bot's 18-frame input cadence.
enum class HabitBot { Masher, Turtle, HighKicker };
inline FighterCommand habitCommand(HabitBot bot, const Fighter& self, const Fighter& other, int frame) {
    FighterCommand cmd;
    const float distance = std::abs(self.getX() - other.getX());
    const float toward = self.getX() < other.getX() ? 1.0f : -1.0f;
    const float range = bot == HabitBot::HighKicker ? 170.0f : 140.0f;
    cmd.moveDir = distance > range ? toward : 0;
    cmd.guard = bot == HabitBot::Turtle || self.getStamina() < 20;
    if (bot != HabitBot::Turtle && frame % 18 == 0 && !cmd.guard && distance <= range + 10) {
        cmd.hasAttack = true;
        cmd.attack = bot == HabitBot::HighKicker ? AttackType::HighKick : AttackType::Jab;
    }
    return cmd;
}
