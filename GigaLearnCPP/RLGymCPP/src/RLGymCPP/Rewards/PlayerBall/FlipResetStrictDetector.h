#pragma once
#include "../Reward.h"
#include "../RewardTiming.h"
#include "FlipResetGeometry.h"

namespace RLGC {

	// FlipResetStrictDetector (2026-11-28, docs/FLIP_RESET_CRITIC_DRAFT.md section 2). One instance per reward; Update() once per player per step.
	// A STRICT reset needs all of:
	//  1. the car was airborne WITHOUT a free flip (HasFlipReset() false) within the last SPENT_SEC - so driving off a wall / ramp never counts;
	//  2. a ball touch with the underside toward the ball (-up . toBall >= MIN_ALIGN), ball above MIN_BALL_Z, car above MIN_CAR_Z and more than
	//     MIN_WALL_DIST from the side walls, back walls and ceiling;
	//  3. HasFlipReset() false -> true on that step or within ARM_SEC after it;
	//  4. CHAINS (2026-11-28, user-directed: no cooldown): any number per airtime, but each further one needs the previous flip USED first
	//     (condition 1 again after the last reset) - wheels merely bouncing on the ball change nothing and never count.
	// quality (0..1] = alignment x (0.5 + 0.25 car-below-ball + 0.25 car-on-the-far-side-from-the-opponent-goal) x height.
	struct FlipResetStrictDetector {
		constexpr static float SPENT_SEC = 0.25f, ARM_SEC = 0.2f;
		constexpr static float MIN_BALL_Z = 400.f, FULL_BALL_Z = 1200.f, MIN_CAR_Z = 300.f, MIN_WALL_DIST = 200.f, CEILING_Z = 2044.f;
		constexpr static float MIN_ALIGN = 0.6f, FULL_ALIGN = 0.95f;
		constexpr static float LANDED_BALL_DIST = 300.f;   // "on ground" nearer than this to the ball is wheel contact with the ball, not a landing

		struct PS { float sinceSpent = 100.f; float armLeft = 0.f; float armedQuality = 0.f; int count = 0; };
		std::vector<PS> ps;

		void Reset(const GameState& s) { ps.assign(s.players.size(), PS()); }

		// true when this player holds a strict reset earned in the current airtime
		bool Holds(const Player& p) const { return (size_t)p.index < ps.size() && ps[p.index].count > 0; }
		// strict resets of this player in the current airtime (1 right after the first one is granted)
		int Count(const Player& p) const { return (size_t)p.index < ps.size() ? ps[p.index].count : 0; }

		static bool ClearOfArena(const Vec& pos) {
			if (pos.z < MIN_CAR_Z || pos.z > CEILING_Z - MIN_WALL_DIST) return false;
			if (fabsf(pos.x) > FlipResetGeo::WALL_X - MIN_WALL_DIST) return false;
			if (fabsf(pos.y) > FlipResetGeo::BACKBOARD_Y - MIN_WALL_DIST) return false;
			return fabsf(pos.x) + fabsf(pos.y) <= 8064.f - MIN_WALL_DIST * 1.414f;
		}

		static float Quality(const Player& p, const GameState& s) {
			Vec toBall = s.ball.pos - p.pos;
			float d = toBall.Length();
			if (d < 1e-3f) return 0.f;
			float align = (-p.rotMat.up).Dot(toBall / d);
			if (align < MIN_ALIGN) return 0.f;
			float alignFrac = 0.25f + 0.75f * RS_CLAMP((align - MIN_ALIGN) / (FULL_ALIGN - MIN_ALIGN), 0.f, 1.f);
			float below = RS_CLAMP((toBall.z / d) / 0.5f, 0.f, 1.f);   // full when the car is 30 deg or more below the ball centre
			Vec oppGoal = (p.team == Team::BLUE) ? CommonValues::ORANGE_GOAL_BACK : CommonValues::BLUE_GOAL_BACK;
			Vec g = oppGoal - s.ball.pos; g.z = 0.f;
			Vec h = p.pos - s.ball.pos; h.z = 0.f;
			float away = (g.Length() > 1e-3f && h.Length() > 1e-3f) ? RS_CLAMP(-h.Normalized().Dot(g.Normalized()) / 0.866f, 0.f, 1.f) : 0.f;
			float height = 0.5f + 0.5f * RS_CLAMP((s.ball.pos.z - MIN_BALL_Z) / (FULL_BALL_Z - MIN_BALL_Z), 0.f, 1.f);
			return alignFrac * (0.5f + 0.25f * below + 0.25f * away) * height;
		}

		// Returns the quality on the step the reset is granted, else 0.
		float Update(const Player& p, const GameState& s) {
			if ((size_t)p.index >= ps.size()) ps.resize(p.index + 1);
			PS& st = ps[p.index];
			const float dt = StepDt(s);
			if (p.isDemoed) { st = PS(); return 0.f; }
			if (p.isOnGround && (s.ball.pos - p.pos).Length() > LANDED_BALL_DIST) { st = PS(); return 0.f; }

			st.sinceSpent += dt;
			st.armLeft = RS_MAX(0.f, st.armLeft - dt);
			if (p.ballTouchedStep && st.sinceSpent <= SPENT_SEC && s.ball.pos.z > MIN_BALL_Z && ClearOfArena(p.pos)) {
				float q = Quality(p, s);
				if (q > 0.f) { st.armLeft = ARM_SEC; st.armedQuality = q; }
			}
			// a spent airborne step refreshes the memory AFTER the arm test, so the contact step itself still sees the pre-contact state
			if (!p.isOnGround && !p.HasFlipReset()) st.sinceSpent = 0.f;

			if (st.armLeft > 0.f && !p.isOnGround && p.HasFlipReset() && p.prev && !p.prev->HasFlipReset()) {
				st.count++; st.armLeft = 0.f;
				st.sinceSpent = 100.f;   // the next one needs the flip used again
				return st.armedQuality;
			}
			return 0.f;
		}
	};
}
