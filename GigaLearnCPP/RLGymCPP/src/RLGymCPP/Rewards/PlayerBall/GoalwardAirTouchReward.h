#pragma once
#include "FlipResetStrictDetector.h"

namespace RLGC {

	// GoalwardAirTouchReward (2026-11-28, user-directed): an airborne touch that sends a high ball roughly toward the opponent goal, away from the walls.
	//  gates : this player touched the ball; ball z > 400; car z > 250 (not a ground hit); cooldown 0.5 s.
	//  raw   = aim x wall x speed x impulse
	//   aim     : cos between the ball's horizontal velocity and the direction to the opponent goal, 0 at 0.5 (60 deg) -> 1 at 0.9 (26 deg)
	//   wall    : distance of the ball from the nearest side wall, backboard (outside the goal mouth) or ceiling, 0 at 250 -> 1 at 900
	//   speed   : horizontal ball speed, 0 at 300 -> 1 at 1200
	//   impulse : ball velocity change of this step / 500, capped at 1 (resting a car on the ball pays little)
	//  Per airtime the paid touches are scaled 1, 0.5, 0.25, then 0 (anti-juggle); the count clears when the car lands away from the ball.
	//  FINISH: if this car earned a strict flip reset this airtime and now touches with the restored flip in use (flipping / flip spent), the pay is
	//  x FINISH_MULT, once, ignoring the per-airtime scale.
	// Individual one-sided; wrap in ZeroSum.
	class GoalwardAirTouchReward : public Reward {
	public:
		constexpr static float BALL_MIN_Z = 400.f, CAR_MIN_Z = 250.f, COOLDOWN_SEC = 0.5f;
		constexpr static float AIM_MIN = 0.5f, AIM_FULL = 0.9f;
		constexpr static float WALL_ZERO = 250.f, WALL_FULL = 900.f;
		constexpr static float SPEED_ZERO = 300.f, SPEED_FULL = 1200.f;
		constexpr static float FULL_DELTA_V = 500.f, FINISH_MULT = 2.0f;

		struct PS { float cooldown = 0.f; int paidThisAir = 0; bool finished = false; };
		std::vector<PS> ps;
		FlipResetStrictDetector det;

		virtual void Reset(const GameState& initialState) override { ps.assign(initialState.players.size(), PS()); det.Reset(initialState); }

		static float WallFrac(const Vec& b) {
			float d = RS_MIN(FlipResetGeo::WALL_X - fabsf(b.x), FlipResetStrictDetector::CEILING_Z - b.z);
			if (fabsf(b.x) > FlipResetGeo::GOAL_MOUTH_X) d = RS_MIN(d, FlipResetGeo::BACKBOARD_Y - fabsf(b.y));
			return RS_CLAMP((d - WALL_ZERO) / (WALL_FULL - WALL_ZERO), 0.f, 1.f);
		}

		static float AimFrac(Team team, const Vec& ballPos, const Vec& ballVel) {
			Vec goal = (team == Team::BLUE) ? CommonValues::ORANGE_GOAL_BACK : CommonValues::BLUE_GOAL_BACK;
			Vec g = goal - ballPos; g.z = 0.f;
			Vec v = ballVel; v.z = 0.f;
			if (g.Length() < 1e-3f || v.Length() < 1e-3f) return 0.f;
			return RS_CLAMP((v.Normalized().Dot(g.Normalized()) - AIM_MIN) / (AIM_FULL - AIM_MIN), 0.f, 1.f);
		}

		virtual float GetReward(const Player& player, const GameState& state, bool isFinal) override {
			if ((size_t)player.index >= ps.size()) ps.resize(player.index + 1);
			PS& s = ps[player.index];
			det.Update(player, state);
			s.cooldown = RS_MAX(0.f, s.cooldown - StepDt(state));
			if (player.isDemoed || (player.isOnGround && (state.ball.pos - player.pos).Length() > FlipResetStrictDetector::LANDED_BALL_DIST)) {
				s.paidThisAir = 0; s.finished = false;
				return 0.f;
			}
			if (!state.prev || !player.ballTouchedStep) return 0.f;
			if (state.ball.pos.z <= BALL_MIN_Z || player.pos.z <= CAR_MIN_Z) return 0.f;

			const bool finish = !s.finished && det.Holds(player) && (player.isFlipping || player.hasFlipped);
			if (!finish && s.cooldown > 0.f) return 0.f;

			Vec flat = state.ball.vel; flat.z = 0.f;
			float r = AimFrac(player.team, state.ball.pos, state.ball.vel) * WallFrac(state.ball.pos)
				* RS_CLAMP((flat.Length() - SPEED_ZERO) / (SPEED_FULL - SPEED_ZERO), 0.f, 1.f)
				* RS_MIN(1.f, (state.ball.vel - state.prev->ball.vel).Length() / FULL_DELTA_V);
			if (r <= 0.f) return 0.f;

			s.cooldown = COOLDOWN_SEC;
			if (finish) { s.finished = true; return r * FINISH_MULT; }
			float scale = s.paidThisAir == 0 ? 1.f : (s.paidThisAir == 1 ? 0.5f : (s.paidThisAir == 2 ? 0.25f : 0.f));
			s.paidThisAir++;
			return r * scale;
		}
	};
}
