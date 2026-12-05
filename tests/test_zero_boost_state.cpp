// Zero-boost reset slice (docs/ZERO_BOOST_RESET_PLAN.md): the real ZeroBoostState on real engine arenas. Run from the repo root (meshes).
#include "TestFramework.h"
#include <RLGymCPP/StateSetters/ZeroBoostState.h>
#include <RLGymCPP/StateSetters/BallNearCarState.h>
#include <RLGymCPP/StateSetters/RandomState.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>

using namespace RLGC;

namespace {
	bool InitSim() {
		for (const char* path : { "build/collision_meshes", "collision_meshes", "../build/collision_meshes" })
			if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); return true; }
		return false;
	}
	Arena* MakeArena(int team) {
		Arena* arena = Arena::Create(GameMode::SOCCAR);
		for (int i = 0; i < team; i++) { arena->AddCar(::Team::BLUE); arena->AddCar(::Team::ORANGE); }
		return arena;
	}
	struct Tally { int resets = 0, allZero = 0, mixed = 0; float boostSum = 0; };
	// "mixed": some but not all cars at exactly 0 - the wrapper must never produce that on its own (kickoff inner state: all cars 33)
	Tally Run(StateSetter& setter, int team, int resets) {
		Arena* arena = MakeArena(team);
		Tally t;
		for (int i = 0; i < resets; i++) {
			setter.ResetArena(arena);
			int zero = 0;
			for (Car* car : arena->_cars) { float b = car->GetState().boost; zero += b == 0; t.boostSum += b; }
			t.resets++;
			t.allZero += zero == (int)arena->_cars.size();
			t.mixed += zero > 0 && zero < (int)arena->_cars.size();
		}
		delete arena;
		return t;
	}
}

TEST(ZeroBoostStateTeamShare) {
	CHECK(InitSim());
	KickoffState kickoff;
	for (int team : { 2, 3 }) {
		ZeroBoostState z(&kickoff, 0.27f);
		Tally t = Run(z, team, 8000);
		float share = t.allZero / (float)t.resets;
		printf("  %dv%d share all at 0: %.4f\n", team, team, share);
		CHECK_NEAR(share, 0.27f, 0.02f); // binomial sd 0.005
		CHECK_EQ(t.mixed, 0);
		// the other resets keep the kickoff's 33.3 boost
		CHECK_NEAR(t.boostSum / ((t.resets - t.allZero) * team * 2), 100.f / 3, 0.5f);
	}
}

TEST(ZeroBoostStateOneSidedShare) {
	CHECK(InitSim());
	KickoffState kickoff;
	for (int team : { 2, 3 }) {
		ZeroBoostState z(&kickoff, 0.27f, 0.27f);
		Arena* arena = MakeArena(team);
		const int resets = 12000;
		int allZero = 0, blueEmpty = 0, orangeEmpty = 0, untouched = 0;
		for (int i = 0; i < resets; i++) {
			z.ResetArena(arena);
			int n[2] = { 0, 0 }, zero[2] = { 0, 0 }, full[2] = { 0, 0 }, kick[2] = { 0, 0 };
			for (Car* car : arena->_cars) {
				const int s = car->team == ::Team::BLUE ? 0 : 1;
				const float b = car->GetState().boost;
				n[s]++; zero[s] += b == 0; full[s] += b == 100; kick[s] += fabsf(b - 100.f / 3) < 0.1f;
			}
			if (zero[0] == n[0] && zero[1] == n[1]) allZero++;
			else if (zero[0] == n[0] && full[1] == n[1]) blueEmpty++;
			else if (zero[1] == n[1] && full[0] == n[0]) orangeEmpty++;
			else if (kick[0] == n[0] && kick[1] == n[1]) untouched++;
		}
		delete arena;
		printf("  %dv%d all0 %.4f blueEmpty %.4f orangeEmpty %.4f untouched %.4f\n", team, team, allZero / (float)resets, blueEmpty / (float)resets,
			orangeEmpty / (float)resets, untouched / (float)resets);
		CHECK_EQ(allZero + blueEmpty + orangeEmpty + untouched, resets); // no other pattern exists
		CHECK_NEAR(allZero / (float)resets, 0.27f, 0.02f);
		CHECK_NEAR(blueEmpty / (float)resets, 0.135f, 0.015f);
		CHECK_NEAR(orangeEmpty / (float)resets, 0.135f, 0.015f);
	}
	ZeroBoostState oneOnly(&kickoff, 0.f, 1.f);
	Arena* duel = MakeArena(1);
	for (int i = 0; i < 300; i++) {
		oneOnly.ResetArena(duel);
		for (Car* car : duel->_cars) CHECK_NEAR(car->GetState().boost, 100.f / 3, 0.1f);
	}
	delete duel;
}

TEST(ZeroBoostStateNever1v1AndOffAndAlways) {
	CHECK(InitSim());
	KickoffState kickoff;
	ZeroBoostState always(&kickoff, 1.f), off(&kickoff, 0.f);
	CHECK_EQ(Run(always, 1, 500).allZero, 0);
	for (int team : { 2, 3 }) {
		CHECK_EQ(Run(always, team, 200).allZero, 200);
		CHECK_EQ(Run(off, team, 500).allZero, 0);
	}
}

TEST(ZeroBoostStateChangesOnlyBoost) {
	CHECK(InitSim());
	BallNearCarState nearBall(600, 900);
	RandomState random(true, true, false);
	for (StateSetter* inner : { (StateSetter*)&nearBall, (StateSetter*)&random }) {
		Arena* a = MakeArena(3);
		Arena* b = MakeArena(3);
		ZeroBoostState z(inner, 1.f);
		for (int i = 0; i < 50; i++) {
			// same engine seed => same inner reset; the wrapper's own draw comes after it
			RocketSim::Math::GetRandEngine().seed(1000 + i);
			inner->ResetArena(a);
			RocketSim::Math::GetRandEngine().seed(1000 + i);
			z.ResetArena(b);
			BallState ba = a->ball->GetState(), bb = b->ball->GetState();
			CHECK_NEAR((ba.pos - bb.pos).Length(), 0, 0.01f);
			CHECK_NEAR((ba.vel - bb.vel).Length(), 0, 0.01f);
			auto it = b->_cars.begin();
			for (Car* ca : a->_cars) {
				Car* cb = nullptr;
				for (Car* c : b->_cars) if (c->id == ca->id) cb = c;
				CHECK(cb != nullptr);
				CarState sa = ca->GetState(), sb = cb->GetState();
				CHECK_NEAR((sa.pos - sb.pos).Length(), 0, 0.01f);
				CHECK_NEAR((sa.vel - sb.vel).Length(), 0, 0.01f);
				CHECK_EQ(sb.boost, 0.f);
			}
		}
		delete a;
		delete b;
	}
}
