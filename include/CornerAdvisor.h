#pragma once
#include "OpponentModel.h"
#include <string>
#include <vector>

class Match;

// Between-round advice from a fighter's corner, generated from the round that just ended:
// the fighter's own round statistics, body-part damage and stamina, and the opponent's habits
// (Match::habits). Short English lines (<= 60 characters), most important first, e.g.
//   "Your lead leg is hurt - stop eating low kicks"
//   "He drops his hands after the jab - counter with the cross"
//   "You landed 3 of 19 - pick your shots"
//   "Stamina is low - guard up and breathe"
// Deterministic for a given match state.
std::vector<std::string> cornerAdvice(const Match& match, int side, std::size_t maxLines = 3);
