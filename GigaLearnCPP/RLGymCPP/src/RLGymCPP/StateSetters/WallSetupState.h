#pragma once
#include "StateSetter.h"
#include "AirPlayState.h"
#include "../Math.h"
#include "../CommonValues.h"

namespace RLGC {

	// WallSetupState (2026-11-28, user-directed): starts further along the wall flip-reset chain than AirPlayState's ground roll. All walls are in the
	// SETUP car's attacking half. One setup car (random team, random car); every other car is grounded support goal-side of the ball, facing it.
	//   CARRY     (40%) : car ON a side wall driving up, the ball against the wall just ahead of it and rising.
	//   POP       (35%) : the ball has just left the wall into the field and is high; the car is still on the wall below, ready to jump.
	//   AIR_UNDER (25%) : car airborne after the wall jump (jump spent, flip not used), under the ball, wheels roughly toward it, both moving off the wall.
	class WallSetupState : public StateSetter {
	public:
		enum Mode { CARRY = 0, POP = 1, AIR_UNDER = 2 };
		constexpr static float CARRY_FRAC = 0.40f, POP_FRAC = 0.35f;
		float supportMinDist = 1500.f, supportMaxDist = 3500.f;

		virtual void ResetArena(Arena* arena) override {
			using RocketSim::Math::RandFloat;
			using RocketSim::Math::RandInt;
			using namespace CommonValues;
			arena->ResetToRandomKickoff();

			std::vector<Car*> teamCars[2];
			for (Car* car : arena->_cars) teamCars[(int)car->team].push_back(car);
			int team = RandInt(0, 2);
			if (teamCars[team].empty()) team = 1 - team;
			if (teamCars[team].empty()) return;
			Car* setup = teamCars[team][teamCars[team].size() > 1 ? RandInt(0, (int)teamCars[team].size()) : 0];

			const float attack = team == (int)Team::BLUE ? 1.f : -1.f;
			const float side = RandInt(0, 2) ? 1.f : -1.f;   // which side wall
			const float m = RandFloat(0.f, 1.f);
			const Mode mode = m < CARRY_FRAC ? CARRY : (m < CARRY_FRAC + POP_FRAC ? POP : AIR_UNDER);

			BallState bs = {};
			CarState cs = {};
			const float y = RandFloat(200.f, 2800.f);       // distance into the attacking half
			const float drift = RandFloat(0.f, 500.f);      // speed toward the attacked end
			const Vec inward = Vec(-side, 0, 0);

			if (mode == CARRY || mode == POP) {
				const float carZ = mode == CARRY ? RandFloat(250.f, 650.f) : RandFloat(350.f, 800.f);
				const float climb = RandFloat(450.f, 900.f);
				cs.pos = Vec(side * (SIDE_WALL_X - 17.f), attack * y, carZ);
				cs.vel = Vec(0, attack * drift, climb);
				cs.rotMat = RotMat::LookAt(cs.vel.Normalized(), inward);
				cs.isOnGround = true;
				if (mode == CARRY) {
					bs.pos = Vec(side * (SIDE_WALL_X - BALL_RADIUS - RandFloat(1.f, 40.f)),
						attack * (y + RandFloat(20.f, 150.f)), carZ + RandFloat(180.f, 320.f));
					bs.vel = Vec(0, attack * (drift + RandFloat(-50.f, 100.f)), climb + RandFloat(-50.f, 200.f));
				} else {
					bs.pos = Vec(side * (SIDE_WALL_X - RandFloat(300.f, 800.f)),
						attack * (y + RandFloat(50.f, 350.f)), carZ + RandFloat(350.f, 650.f));
					bs.vel = Vec(-side * RandFloat(300.f, 800.f), attack * (drift + RandFloat(0.f, 300.f)), RandFloat(50.f, 450.f));
				}
			} else {
				bs.pos = Vec(side * (SIDE_WALL_X - RandFloat(700.f, 1400.f)), attack * (y + RandFloat(0.f, 400.f)), RandFloat(900.f, 1500.f));
				bs.vel = Vec(-side * RandFloat(250.f, 650.f), attack * (drift + RandFloat(0.f, 300.f)), RandFloat(-100.f, 300.f));
				Vec offset = Vec(side * RandFloat(180.f, 380.f), -attack * RandFloat(0.f, 200.f), -RandFloat(220.f, 400.f));
				cs.pos = bs.pos + offset;
				cs.pos.x = RS_CLAMP(cs.pos.x, -SIDE_WALL_X + 200.f, SIDE_WALL_X - 200.f);
				Vec toBall = (bs.pos - cs.pos).Normalized();
				cs.vel = bs.vel + toBall * RandFloat(150.f, 450.f);
				// roof away from the ball (wheels toward it), rolled up to ~35 degrees off
				Vec up = (toBall * -1.f + Vec(RandFloat(-0.5f, 0.5f), RandFloat(-0.5f, 0.5f), RandFloat(-0.3f, 0.3f))).Normalized();
				Vec fwd = Vec(0, attack, 0);
				if (fabsf(fwd.Dot(up)) > 0.95f) fwd = Vec(0, 0, 1);
				cs.rotMat = RotMat::LookAt((fwd - up * fwd.Dot(up)).Normalized(), up);
				cs.isOnGround = false;
				cs.hasJumped = true;
				cs.airTime = RandFloat(0.2f, 0.5f);
				cs.airTimeSinceJump = cs.airTime;
			}
			cs.boost = RandFloat(50.f, 100.f);
			arena->ball->SetState(bs);
			setup->SetState(cs);

			std::vector<Vec> placed = { cs.pos };
			for (int t = 0; t < 2; t++)
				for (Car* car : teamCars[t]) {
					if (car == setup) continue;
					Vec ownGoal = (t == (int)Team::BLUE) ? BLUE_GOAL_BACK : ORANGE_GOAL_BACK;
					Vec shadow = Vec(bs.pos.x, bs.pos.y, 0);
					Vec toGoal = ownGoal - shadow;
					float goalTheta = atan2f(toGoal.y, toGoal.x);
					Vec pos = {};
					for (int a = 0; a < 24; a++) {
						float theta = goalTheta + RandFloat(-M_PI / 2, M_PI / 2);
						float dist = RandFloat(supportMinDist, supportMaxDist);
						pos = shadow + Vec(cosf(theta) * dist, sinf(theta) * dist, 0);
						pos.x = RS_CLAMP(pos.x, -3700.f, 3700.f);
						pos.y = RS_CLAMP(pos.y, -4700.f, 4700.f);
						pos = ClampToCorners(pos);
						pos.z = 17.f;
						bool overlap = false;
						for (Vec& o : placed) if ((pos - o).Length() < 350.f) overlap = true;
						if (!overlap) break;
					}
					placed.push_back(pos);
					CarState sup = {};
					sup.pos = pos;
					Vec toBall = bs.pos - pos;
					sup.rotMat = Angle(atan2f(toBall.y, toBall.x), 0, 0).ToRotMat();
					sup.boost = RandFloat(30.f, 100.f);
					car->SetState(sup);
				}
		}
	};
}
