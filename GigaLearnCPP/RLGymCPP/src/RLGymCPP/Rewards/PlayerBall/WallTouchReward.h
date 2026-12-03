#pragma once
#include "../Reward.h"
#include "../../Math.h"
#include "WallJumpToBallReward.h" // OnWall(): the shared roof-direction wall test

#include <cmath>
#include <vector>

namespace RLGC {

	// WALL TOUCH (2026-12-01, user-directed: "the bot is still kind of afraid of the walls"). NOT REGISTERED in any reward stack:
	// scenario report docs/reward_scenarios/WallTouchReward_2026-12-01.md; enabling it is a separate decision of the user.
	//
	// Pays a ball touch made while the car drives ON A WALL, for either a HIT (ball speed added toward the opponent's goal) or a
	// CATCH / CARRY (ball velocity close to the car's after the touch), whichever is larger:
	//   value = height(ball z) * max(hit, catch)        in [0, 1], wrap in ZeroSumReward, planned weight 20
	//   height = 0 below MIN_BALL_Z, else 0.5 rising to 1 at FULL_BALL_Z
	//   hit    = clamp(dot(ball velocity change, unit vector previous ball -> opponent goal) / HIT_FULL_DELTA)
	//   catch  = clamp(1 - |ball velocity - car velocity| / CATCH_REL_SPEED)
	// ONE PAYMENT PER WALL RIDE: a payment locks the car out until it is supported by the floor again. Air time, another wall and
	// the ceiling do not re-arm it. A touch worth 0 does not use the ride's payment; any positive touch does, however small.
	// "On a wall" = WallJumpToBallReward::OnWall AND the car is within WALL_MARGIN of a side wall, back wall or corner plane. The
	// second part matters: wheels touching the BALL also set isOnGround, so a sideways car in open air would otherwise count.
	// No time constants, so it does not depend on the tick skip. Per-arena instance.
	class WallTouchReward : public Reward {
	public:
		constexpr static float MIN_BALL_Z = 300, FULL_BALL_Z = 1200, MIN_HEIGHT_CREDIT = 0.5f;
		constexpr static float HIT_FULL_DELTA = 1000;   // uu/s added toward goal for a full hit
		constexpr static float CATCH_REL_SPEED = 800;   // uu/s ball-car speed difference at which the catch part reaches 0
		constexpr static float WALL_MARGIN = 200;       // uu from a wall plane (a car on wheels sits about 17 uu off it)
		constexpr static float SIDE_X = 4096, BACK_Y = 5120, CORNER_SUM = 8064; // corner plane: |x| + |y| = 8064
		constexpr static float GOAL_AIM_Z = 321;

		std::vector<char> spent; // per player.index: this wall ride's payment is used up

		static bool NearWall(const Vec& pos) {
			float x = fabsf(pos.x), y = fabsf(pos.y);
			return x > SIDE_X - WALL_MARGIN || y > BACK_Y - WALL_MARGIN || (CORNER_SUM - x - y) * 0.7071068f < WALL_MARGIN;
		}

		static bool OnFloor(const Player& p) {
			return p.isOnGround && p.rotMat.up.z >= WallJumpToBallReward::WALL_NORMAL_Z_MAX;
		}

		static float HeightCredit(float ballZ) {
			if (ballZ < MIN_BALL_Z)
				return 0;
			float t = RS_CLAMP((ballZ - MIN_BALL_Z) / (FULL_BALL_Z - MIN_BALL_Z), 0.f, 1.f);
			return MIN_HEIGHT_CREDIT + (1 - MIN_HEIGHT_CREDIT) * t;
		}

		virtual void Reset(const GameState& initialState) override {
			spent.assign(initialState.players.size(), 0);
		}

		virtual float GetReward(const Player& player, const GameState& state, bool isFinal) override {
			if ((size_t)player.index >= spent.size())
				spent.resize(player.index + 1, 0);
			char& used = spent[player.index];

			if (OnFloor(player))
				used = 0;

			if (!state.prev || used || player.isDemoed || !player.ballTouchedStep)
				return 0;
			if (!WallJumpToBallReward::OnWall(player) || !NearWall(player.pos))
				return 0;

			float height = HeightCredit(state.ball.pos.z);
			if (height <= 0)
				return 0;

			Vec goal(0, player.team == Team::BLUE ? BACK_Y : -BACK_Y, GOAL_AIM_Z);
			Vec toGoal = goal - state.prev->ball.pos;
			float len = toGoal.Length();
			Vec dv = state.ball.vel - state.prev->ball.vel;
			float towardGoal = len > 1 ? (dv.x * toGoal.x + dv.y * toGoal.y + dv.z * toGoal.z) / len : 0;
			float hit = RS_CLAMP(towardGoal / HIT_FULL_DELTA, 0.f, 1.f);

			float rel = (state.ball.vel - player.vel).Length();
			float carry = RS_CLAMP(1 - rel / CATCH_REL_SPEED, 0.f, 1.f);

			float value = height * RS_MAX(hit, carry);
			if (value > 0)
				used = 1;
			return value;
		}
	};
}
