#pragma once
#include "Fighter.h"

// One-line scouting report per fighting style (championship ladder / loading screen), so every
// bout asks the player for a different game plan.
inline const char* scoutingReport(FightStyle s) {
    switch (s) {
        case FightStyle::PressureBoxer: return "Walks you down - slip, counter";
        case FightStyle::CounterStriker: return "Counters you - feint, go body";
        case FightStyle::PocketBoxer: return "Pocket boxer - kick from range";
        case FightStyle::AllRounder: return "No weakness - mix up every level";
        case FightStyle::VolumeStriker: return "Never stops - guard, then punish";
        case FightStyle::PowerStriker: return "Big power - keep your guard up";
        case FightStyle::Grappler: return "Grappler - punish the shot";
        case FightStyle::Wrestler: return "Wrestler - keep range, low kicks";
    }
    return "";
}
