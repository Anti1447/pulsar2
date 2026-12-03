#pragma once
#include "../Reward.h"
#include "../Events/PlayerDataEventReward.h"

namespace RLGC {

	// TeammateBumpPenalty (2026-12-01, user-directed): -1 for the car that bumps a TEAMMATE, on the step it happens. The victim pays nothing.
	// A bare individual penalty (not zero-sum, never positive). A teammate hit is never a demo (tests/test_teammate_bump_engine.cpp); enemy hits
	// stay in BumpReward / BumpedPenalty. The event flag is set by EnvSet::_BumpCallback (`teamBump`), once per step however many hits happen.
	// 1v1 has no teammates, so it is always 0 there.
	class TeammateBumpPenalty : public PlayerDataEventReward<&PlayerEventState::teamBump, true> {};
}
