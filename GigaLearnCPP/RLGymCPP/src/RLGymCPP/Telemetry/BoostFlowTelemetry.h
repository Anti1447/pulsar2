#pragma once
#include "../Gamestates/GameState.h"

// Boost collected and used per player-minute (2026-12-05, user-directed). Measurement only.
// Both are read from the change in a car's boost over one decision step: a rise counts as collected, a fall as used. A pickup while
// boosting in the same step is netted (at most about 1.1 boost per 4-tick step), so both read slightly low. Skipped: the first step of
// an episode (no previous state) and steps touching a demolition (the respawn hands out boost that was not collected).
namespace RLGC {
	namespace BoostFlowTelemetry {
		struct Flow {
			bool valid = false;
			float collectedPerMin = 0, usedPerMin = 0;
		};

		inline Flow Step(const Player& player, float deltaTime) {
			Flow f;
			if (!player.prev || deltaTime <= 0 || player.isDemoed || player.prev->isDemoed)
				return f;
			const float d = player.boost - player.prev->boost, perMin = 60.f / deltaTime;
			f.valid = true;
			f.collectedPerMin = (d > 0 ? d : 0) * perMin;
			f.usedPerMin = (d < 0 ? -d : 0) * perMin;
			return f;
		}
	}
}
