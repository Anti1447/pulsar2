#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/CommonRewards.h>

#include <cstdio>
#include <filesystem>

using namespace RLGC;
using namespace RewardTest;

// Engine question for the teammate bump penalty (2026-12-01): does RocketSim v3 fire the bump callback when two cars of the SAME team
// collide, and does it flag a teammate hit as a demo? EnvSet::_BumpCallback currently drops every same-team bump, so the penalty needs this.
namespace {
	struct BumpLog { int calls = 0, sameTeam = 0, demos = 0, bumperIsFast = 0; };

	void OnBump(Arena*, Car* bumper, Car* victim, bool isDemo, void* userInfo) {
		auto* log = (BumpLog*)userInfo;
		log->calls++;
		if (bumper->team == victim->team) log->sameTeam++;
		if (isDemo) log->demos++;
	}

	BumpLog Crash(Team teamB, float speed) {
		static bool inited = false;
		if (!inited) {
			for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
				if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
			inited = true;
		}
		BumpLog log;
		Arena* arena = Arena::Create(GameMode::SOCCAR);
		Car* a = arena->AddCar(Team::BLUE);
		Car* b = arena->AddCar(teamB);
		for (BoostPad* pad : arena->GetBoostPads()) { BoostPadState ps; ps.isActive = false; ps.cooldown = 1000.f; pad->SetState(ps); }
		CarState ca; ca.pos = Vec(-1500, 0, 17); ca.vel = Vec(speed, 0, 0); ca.rotMat = Angle(0, 0, 0).ToRotMat(); ca.boost = 100; a->SetState(ca);
		CarState cb; cb.pos = Vec(0, 0, 17); cb.vel = Vec(0, 0, 0); cb.rotMat = Angle(0, 0, 0).ToRotMat(); b->SetState(cb);
		BallState bs; bs.pos = Vec(0, 4000, 93); arena->ball->SetState(bs);
		arena->SetCarBumpCallback(OnBump, &log);
		a->controls.throttle = 1; a->controls.boost = true;
		for (int i = 0; i < 90; i++) arena->Step(4);
		delete arena;
		return log;
	}
}

TEST(TeammateBump_engine_enemy_hit_fires_the_callback_as_a_control) {
	BumpLog l = Crash(Team::ORANGE, 1800.f);
	std::printf("  enemy at 1800: calls %d, same-team %d, demos %d\n", l.calls, l.sameTeam, l.demos);
	CHECK(l.calls >= 1);
	CHECK_EQ(l.sameTeam, 0);
}

TEST(TeammateBump_engine_teammate_hit_reaches_the_callback_and_is_never_a_demo) {
	for (float speed : { 600.f, 1200.f, 1800.f, 2200.f }) {
		BumpLog l = Crash(Team::BLUE, speed);
		std::printf("  teammate at %.0f: calls %d, same-team %d, demos %d\n", speed, l.calls, l.sameTeam, l.demos);
	}
	BumpLog l = Crash(Team::BLUE, 1800.f);
	CHECK(l.calls >= 1);          // if this fails the callback never sees teammate hits and the penalty needs another detector
	CHECK_EQ(l.calls, l.sameTeam);
	CHECK_EQ(l.demos, 0);
}
