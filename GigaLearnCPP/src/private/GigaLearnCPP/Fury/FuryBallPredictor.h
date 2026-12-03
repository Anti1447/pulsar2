#pragma once
// Adapter: Fury's observation asks for a ball trajectory from the current state; served by this repo's RocketSim v3 predictor.
#include <RLGymCPP/Gamestates/BallPredictor.h>

#include <memory>
#include <vector>

namespace GGLFury {
	struct BallSlice { Vec pos, vel, angVel; };
	struct BallTrajectory {
		std::vector<BallSlice> slices; // slices[k] = k ticks ahead (0 = now)
		float validUntil = 0;
		const BallSlice& GetSliceAtTime(float time) const { // the original's expression, so the same tick is sampled
			const int index = static_cast<int>(time / RLGC::CommonValues::TICK_TIME);
			return slices[std::clamp(index, 0, static_cast<int>(slices.size()) - 1)];
		}
	};
}
