#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/CommonRewards.h>

#include <cmath>
#include <cstdio>
#include <filesystem>

using namespace RLGC;
using namespace RewardTest;

// REAL ENGINE calibration of BumpImpulseReward (docs/reward_scenarios/BumpImpulseReward_2026-12-11.md): the victim's velocity change on the
// step a non-demo bump fires, for rams from 300 to 1900 uu/s, a grounded victim and a victim 45 uu up (airborne, about to land), stepped at the
// Pulsar3 decision rate (4 ticks) and at 8. The reward's own formula: horizontal change always, vertical only when airborne before and after
// (gravity added back), minus 1700 x dt. Run from the repo root (collision meshes).
namespace {
	struct Hit { int calls = 0; bool demo = false; float impulse = 0, rawDv = 0; };
	struct Info { int calls = 0; bool demo = false; };
	void OnBump(Arena*, Car*, Car*, bool isDemo, void* u) { auto* i = (Info*)u; i->calls++; i->demo |= isDemo; }

	Hit Ram(float speed, float victimZ, int tickSkip, bool boost = false) {
		static bool inited = false;
		if (!inited) {
			for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
				if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
			inited = true;
		}
		Arena* arena = Arena::Create(GameMode::SOCCAR);
		Car* a = arena->AddCar(Team::BLUE);
		Car* b = arena->AddCar(Team::ORANGE);
		for (BoostPad* pad : arena->GetBoostPads()) { BoostPadState ps; ps.isActive = false; ps.cooldown = 1000.f; pad->SetState(ps); }
		CarState ca; ca.pos = Vec(-600, 0, 17); ca.vel = Vec(speed, 0, 0); ca.rotMat = Angle(0, 0, 0).ToRotMat(); ca.boost = boost ? 100 : 0; a->SetState(ca);
		CarState cb; cb.pos = Vec(0, 0, victimZ); cb.vel = Vec(0, 0, 0); cb.rotMat = Angle(3.14159f, 0, 0).ToRotMat(); cb.boost = 0; b->SetState(cb);
		BallState bs; bs.pos = Vec(0, 4000, 93); arena->ball->SetState(bs);
		Info info; arena->SetCarBumpCallback(OnBump, &info);
		a->controls.throttle = 1; a->controls.boost = boost;
		Hit h; const float dt = tickSkip / 120.f;
		for (int i = 0; i < 40; i++) {
			CarState before = b->GetState();
			int callsBefore = info.calls;
			arena->Step(tickSkip);
			CarState after = b->GetState();
			if (info.calls > callsBefore && h.calls == 0) {
				h.calls = info.calls - callsBefore; h.demo = info.demo;
				Vec dv = after.vel - before.vel;
				bool airBoth = !before.isOnGround && !after.isOnGround;
				float vz = airBoth ? dv.z + 650.f * dt : 0.f;
				float mag = sqrtf(dv.x * dv.x + dv.y * dv.y + vz * vz);
				h.rawDv = dv.Length();
				h.impulse = fmaxf(0.f, mag - 1700.f * dt);
			}
		}
		delete arena;
		return h;
	}
}

TEST(BumpImpulseEngine_impulse_scale_by_ram_speed_and_victim_height) {
	std::printf("  ram speed | ground@4 impulse | ground@8 | air45@4 | air45@8   (uu/s; '-' = no bump callback, 'D' = demo)\n");
	for (float v : { 300.f, 500.f, 700.f, 900.f, 1100.f, 1400.f, 1900.f }) {
		Hit g4 = Ram(v, 17, 4), g8 = Ram(v, 17, 8), a4 = Ram(v, 45, 4), a8 = Ram(v, 45, 8);
		auto f = [](const Hit& h) { static char buf[4][24]; static int k = 0; k = (k + 1) % 4; if (!h.calls) snprintf(buf[k], 24, "%8s", "-"); else snprintf(buf[k], 24, "%7.0f%c", h.impulse, h.demo ? 'D' : ' '); return buf[k]; };
		std::printf("  %9.0f | %s | %s | %s | %s\n", v, f(g4), f(g8), f(a4), f(a8));
	}
	Hit r = Ram(1900.f, 17, 4);
	CHECK(r.calls >= 1);
	CHECK(!r.demo);
}
