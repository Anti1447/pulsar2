#pragma once
#include "FlipResetStrictDetector.h"

namespace RLGC {

	// FlipResetQualityReward (2026-11-28, user-directed): pays the quality (0..1] of a STRICT flip reset. See FlipResetStrictDetector.h for the rule and
	// the quality formula (underside alignment, car below the ball, car on the far side from the opponent goal, ball height).
	// CHAIN BONUS: the n-th reset of one airtime pays quality x min(1 + CHAIN_STEP x (n - 1), CHAIN_MAX) = 1, 1.5, 2, 2.5, 3, 3, ... No cooldown.
	// Individual one-sided; wrap in ZeroSum.
	class FlipResetQualityReward : public Reward {
	public:
		constexpr static float CHAIN_STEP = 0.5f, CHAIN_MAX = 3.0f;
		FlipResetStrictDetector det;
		virtual void Reset(const GameState& initialState) override { det.Reset(initialState); }
		virtual float GetReward(const Player& player, const GameState& state, bool isFinal) override {
			const float q = det.Update(player, state);
			if (q <= 0.f) return 0.f;
			return q * RS_MIN(1.f + CHAIN_STEP * (det.Count(player) - 1), CHAIN_MAX);
		}
	};
}
