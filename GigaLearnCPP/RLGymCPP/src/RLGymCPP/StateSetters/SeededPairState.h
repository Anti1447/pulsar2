#pragma once
#include "StateSetter.h"
#include "../Math.h"
#include <random>

namespace RLGC {
	// SEEDED RANDOM STARTS for the gauntlet (user, 2026-12-02): a random ball, random cars (ground or air, moving, random boost), but the SAME layout on every
	// run and for every bot, drawn from this setter's own engine (not RocketSim's thread-local one, which the arena threads would each seed differently).
	// Arenas come in PAIRS: arena 2k and 2k+1 get one layout, the second turned 180 degrees about the vertical axis with the teams swapped, so the side
	// the match loop gives us (blue in even arenas, orange in odd ones, GGL::MatchConfig::alternateSides) sees exactly the same situation in both games.
	// The pair index and the seed fix the layout; nothing else (no reset counter) does, so every reset of the arena repeats it.
	class SeededPairState : public StateSetter {
	public:
		unsigned seed;
		int arenaIdx;
		SeededPairState(unsigned seed, int arenaIdx) : seed(seed), arenaIdx(arenaIdx) {}

		struct Ent { Vec pos, vel, angVel; float yaw = 0, pitch = 0, roll = 0, boost = 0; };

		static void Mirror(Ent& e) { // 180 degrees about z: x,y flip for position, velocity and the horizontal spin; heading turns by pi
			e.pos.x = -e.pos.x; e.pos.y = -e.pos.y;
			e.vel.x = -e.vel.x; e.vel.y = -e.vel.y;
			e.angVel.x = -e.angVel.x; e.angVel.y = -e.angVel.y;
			e.yaw += (float)M_PI;
			if (e.yaw > (float)M_PI) e.yaw -= 2.f * (float)M_PI;
		}

		virtual void ResetArena(Arena* arena) {
			arena->ResetToRandomKickoff(); // boost pads and everything else back to a clean state; cars and ball are overwritten below
			std::mt19937 rng(seed * 2654435761u + (unsigned)(arenaIdx / 2) * 40503u + 12345u);
			auto U = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
			auto fieldPos = [&](float zLo, float zHi) {
				Vec p;
				do { p = Vec(U(-3500.f, 3500.f), U(-4300.f, 4300.f), U(zLo, zHi)); } while (!InsideCorners(p));
				return p;
			};

			// Draw the layout in a fixed order: ball, then blue slots, then orange slots
			const int perTeam = (int)arena->_cars.size() / 2;
			Ent ball;
			ball.pos = fieldPos(CommonValues::BALL_RADIUS, 900.f);
			{
				float ang = U(-(float)M_PI, (float)M_PI), sp = U(0.f, 1800.f);
				ball.vel = Vec(cosf(ang) * sp, sinf(ang) * sp, U(-300.f, 600.f));
				if (ball.pos.z < CommonValues::BALL_RADIUS + 20.f) ball.vel.z = fabsf(ball.vel.z);
			}
			std::vector<Ent> slot[2];
			for (int t = 0; t < 2; t++)
				for (int j = 0; j < perTeam; j++) {
					Ent e;
					bool air = U(0.f, 1.f) < 0.25f;
					e.pos = fieldPos(air ? 300.f : 17.f, air ? 1200.f : 17.f);
					e.yaw = U(-(float)M_PI, (float)M_PI);
					float sp = U(0.f, 1400.f);
					e.vel = Vec(cosf(e.yaw) * sp, sinf(e.yaw) * sp, 0.f);
					if (air) { e.pitch = U(-0.5f, 0.5f); e.roll = U(-0.5f, 0.5f); e.vel.z = U(-300.f, 300.f); }
					e.boost = U(20.f, 100.f);
					slot[t].push_back(e);
				}

			const bool odd = (arenaIdx % 2) == 1;
			if (odd) { // turn the whole layout and swap the teams
				Mirror(ball);
				for (auto& v : slot) for (auto& e : v) Mirror(e);
				std::swap(slot[0], slot[1]);
			}

			BallState bs = {};
			bs.pos = ball.pos; bs.vel = ball.vel;
			arena->ball->SetState(bs);

			int seen[2] = { 0, 0 };
			for (Car* car : arena->_cars) {
				int t = (int)car->team;
				int j = seen[t]++;
				if (j >= (int)slot[t].size()) continue;
				const Ent& e = slot[t][j];
				CarState cs = {};
				cs.pos = e.pos; cs.vel = e.vel; cs.angVel = e.angVel;
				cs.rotMat = Angle(e.yaw, e.pitch, e.roll).ToRotMat();
				cs.boost = e.boost;
				car->SetState(cs);
			}
		}
	};
}
