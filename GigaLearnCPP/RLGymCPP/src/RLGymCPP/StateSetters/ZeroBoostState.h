#pragma once
#include "StateSetter.h"
#include "../Math.h"

namespace RLGC {
	// Zero-boost reset slice (2026-12-04, user-directed; docs/ZERO_BOOST_RESET_PLAN.md): runs the inner setter, then with probability `chance` empties the
	// boost of EVERY car. Positions, ball and pads stay as the inner setter left them. Only arenas with at least `minCars` cars (4 = team modes); others
	// draw no random number, so their reset stream is unchanged. Fixed and non-adaptive. Revert: chance 0.
	// Second slice (2026-12-04, user-directed): with a further probability `oneSidedChance` (exclusive with the all-empty draw) one random team starts at 0 and the
	// other at 100. Revert: oneSidedChance 0.
	class ZeroBoostState : public StateSetter {
	public:
		StateSetter* inner;
		float chance;
		float oneSidedChance;
		int minCars;

		ZeroBoostState(StateSetter* inner, float chance, float oneSidedChance = 0, int minCars = 4)
			: inner(inner), chance(chance), oneSidedChance(oneSidedChance), minCars(minCars) {}

		void ResetArena(Arena* arena) override {
			inner->ResetArena(arena);
			if (chance + oneSidedChance <= 0 || (int)arena->_cars.size() < minCars)
				return;
			const float draw = RocketSim::Math::RandFloat(0, 1);
			if (draw >= chance + oneSidedChance)
				return;
			const bool oneSided = draw >= chance;
			const bool blueEmpty = oneSided && RocketSim::Math::RandFloat(0, 1) < 0.5f;
			for (Car* car : arena->_cars) {
				CarState cs = car->GetState();
				cs.boost = (oneSided && (car->team == RocketSim::Team::BLUE) != blueEmpty) ? 100.f : 0.f;
				car->SetState(cs);
			}
		}
	};
}
