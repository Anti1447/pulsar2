#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/StateSetters/SeededPairState.h>

#include <cmath>
#include <filesystem>

using namespace RLGC;

// Seeded random starts for the gauntlet (2026-12-02): same layout every run, mirrored pairs, inside the field.
namespace {
	struct Snap { Vec ball, ballVel; std::vector<Vec> pos, vel; std::vector<float> boost; std::vector<int> team; };

	Snap Take(unsigned seed, int arenaIdx, int perTeam) {
		static bool inited = false;
		if (!inited) {
			for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
				if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
			inited = true;
		}
		Arena* arena = Arena::Create(GameMode::SOCCAR);
		for (int i = 0; i < perTeam; i++) arena->AddCar(Team::BLUE);
		for (int i = 0; i < perTeam; i++) arena->AddCar(Team::ORANGE);
		SeededPairState s(seed, arenaIdx);
		s.ResetArena(arena);
		Snap o;
		o.ball = arena->ball->GetState().pos; o.ballVel = arena->ball->GetState().vel;
		for (Car* c : arena->_cars) {
			CarState cs = c->GetState();
			o.pos.push_back(cs.pos); o.vel.push_back(cs.vel); o.boost.push_back(cs.boost); o.team.push_back((int)c->team);
		}
		delete arena;
		return o;
	}
	bool Near(const Vec& a, const Vec& b) { return fabsf(a.x - b.x) < 0.5f && fabsf(a.y - b.y) < 0.5f && fabsf(a.z - b.z) < 0.5f; }
}

TEST(SeededPair_same_seed_and_arena_give_the_same_layout_every_time) {
	for (int per : { 1, 2, 3 }) {
		Snap a = Take(20261203, 4, per), b = Take(20261203, 4, per);
		CHECK(Near(a.ball, b.ball));
		for (size_t i = 0; i < a.pos.size(); i++) CHECK(Near(a.pos[i], b.pos[i]));
	}
}

TEST(SeededPair_odd_arena_is_the_even_one_turned_180_with_teams_swapped) {
	for (int per : { 1, 2, 3 }) {
		Snap e = Take(20261203, 6, per), o = Take(20261203, 7, per);
		CHECK(Near(o.ball, Vec(-e.ball.x, -e.ball.y, e.ball.z)));
		CHECK(Near(o.ballVel, Vec(-e.ballVel.x, -e.ballVel.y, e.ballVel.z)));
		// slot j of the odd arena's blue team = mirror of the even arena's orange slot j, and the other way round
		for (int j = 0; j < per; j++) {
			const Vec& eb = e.pos[j]; const Vec& eo = e.pos[per + j];
			const Vec& ob = o.pos[j]; const Vec& oo = o.pos[per + j];
			CHECK(Near(ob, Vec(-eo.x, -eo.y, eo.z)));
			CHECK(Near(oo, Vec(-eb.x, -eb.y, eb.z)));
			CHECK(fabsf(o.boost[j] - e.boost[per + j]) < 0.01f);
		}
	}
}

TEST(SeededPair_different_pairs_differ_and_everything_is_inside_the_field) {
	Snap a = Take(20261203, 0, 2), b = Take(20261203, 2, 2);
	CHECK(!Near(a.ball, b.ball));
	for (int k = 0; k < 24; k++) {
		Snap s = Take(20261203, 2 * k, 3);
		CHECK(InsideCorners(s.ball));
		CHECK(s.ball.z >= 90.f && s.ball.z <= 920.f);
		for (size_t i = 0; i < s.pos.size(); i++) {
			CHECK(InsideCorners(s.pos[i]));
			CHECK(s.pos[i].z >= 16.f && s.pos[i].z <= 1210.f);
			CHECK(s.boost[i] >= 19.f && s.boost[i] <= 100.01f);
		}
	}
}
