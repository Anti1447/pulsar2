#pragma once
#include "StateSetter.h"
#include "../Math.h"
#include <random>
#include <algorithm>
#include <cmath>

namespace RLGC {
	// Start states for the boot sanity probe (2026-12-04, docs/ZERO_BOOST_RESET_PLAN.md incident). The old probe used kickoffs; a healthy policy may decline
	// the kickoff against a copy of itself, so it was rejected. Here: ball at rest away from the center, every car on the ground 800-2000 uu from it, random
	// heading, 33 boost. Deterministic per episode number (own generator: does not touch the training RNG streams beyond the arena reset).
	inline void SetupProbeEpisode(Arena* arena, int episode) {
		std::mt19937 rng(40000u + (unsigned)episode);
		auto uni = [&](float lo, float hi) { return lo + (hi - lo) * (float)(rng() / 4294967296.0); };

		arena->ResetToRandomKickoff(episode);

		BallState bs = {};
		do { bs.pos = Vec(uni(-2500, 2500), uni(-3500, 3500), CommonValues::BALL_RADIUS); } while (fabsf(bs.pos.x) < 500 && fabsf(bs.pos.y) < 500);
		arena->ball->SetState(bs);

		for (Car* car : arena->_cars) {
			const float dir = uni(0, 2 * 3.14159265f), dist = uni(800, 2000);
			CarState cs = car->GetState();
			cs.pos = Vec(std::clamp(bs.pos.x + cosf(dir) * dist, -3500.f, 3500.f), std::clamp(bs.pos.y + sinf(dir) * dist, -4500.f, 4500.f), 17.f);
			cs.vel = Vec(0, 0, 0);
			cs.angVel = Vec(0, 0, 0);
			cs.rotMat = Angle(uni(-3.14159265f, 3.14159265f), 0, 0).ToRotMat();
			cs.boost = 33.f;
			cs.isOnGround = true;
			car->SetState(cs);
		}
	}

	class ProbeBallState : public StateSetter {
	public:
		int episode;
		explicit ProbeBallState(int episode) : episode(episode) {}
		void ResetArena(Arena* arena) override { SetupProbeEpisode(arena, episode); }
	};
}
