#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/WavedashChainReward.h>
#include <RLGymCPP/Telemetry/WavedashTickProbe.h>
#include <cstdio>
#include <vector>

using namespace RLGC;

// WavedashChainReward speed scaling (2026-12-10). Fabricated tick-mode landings for the multiplier, then a real RocketSim v3 car for
// how close together two productive dashes can land. The engine case needs build/collision_meshes (run from the repo root).

namespace {
	using Reward_ = WavedashChainReward;

	struct Link { int tick; float value = 1.f, aim = 1.f; }; // landing tick (1/120 s), WavedashGain value, aim cos

	// feeds landings to a tick-mode reward at tickSkip 4 and returns what each landing was paid
	std::vector<float> Pays(const std::vector<Link>& links, float window, Reward_::SpeedScale speed, Reward_::AntiFarm anti = Reward_::AntiFarm()) {
		Reward_ reward(anti, true, window, speed);
		Player p = RewardTest::MakePlayer(1, 0, Team::BLUE, Vec(0, 0, 17));
		Player prev = p;
		p.prev = &prev;
		GameState s = {};
		s.deltaTime = 4 / 120.f;
		s.players = { p };
		reward.Reset(s);
		std::vector<float> out;
		size_t next = 0;
		for (int step = 0; next < links.size(); step++) {
			Player& q = s.players[0];
			q.tickDodgeLandings = 0; q.tickDashTick = -1; q.tickDashValue = 0; q.tickDashAim = 0;
			const bool here = links[next].tick / 4 == step;
			if (here) {
				q.tickDodgeLandings = 1; q.tickDashTick = links[next].tick % 4;
				q.tickDashValue = links[next].value; q.tickDashAim = links[next].aim;
			}
			reward.PreStep(s);
			const float pay = reward.GetReward(q, s, false);
			if (here) { out.push_back(pay); next++; }
			else CHECK_NEAR(pay, 0.f, 0.f);
		}
		return out;
	}
	// pay of the second link, `gapTicks` after the first
	float Second(int gapTicks, float window = 0.75f, Reward_::SpeedScale speed = { 5.f, 0.25f }) {
		return Pays({ { 40 }, { 40 + gapTicks } }, window, speed)[1];
	}
}

TEST(WavedashChainSpeed_off_by_default_pays_as_before) {
	for (int gap : { 12, 30, 54, 90 })
		CHECK_NEAR(Second(gap, 0.75f, {}), 1.f, 1e-5f);
	const auto v = Pays({ { 40 }, { 70 }, { 100 }, { 130 }, { 160 } }, 0.75f, {});
	const float expected[] = { 0, 1, 2, 3, 3 };
	for (int i = 0; i < 5; i++) CHECK_NEAR(v[i], expected[i], 1e-5f);
}

TEST(WavedashChainSpeed_ramp_from_window_edge_to_fast) {
	CHECK_NEAR(Second(90), 1.0f, 0.01f);  // 0.75 s
	CHECK_NEAR(Second(72), 2.2f, 0.01f);  // 0.60 s
	CHECK_NEAR(Second(54), 3.4f, 0.01f);  // 0.45 s
	CHECK_NEAR(Second(30), 5.0f, 0.01f);  // 0.25 s
	CHECK_NEAR(Second(12), 5.0f, 1e-5f);  // 0.10 s: no more than the cap
	CHECK_NEAR(Second(91), 0.f, 0.f);     // past the window
	CHECK(Second(66) > Second(67));       // one tick faster pays more
}

TEST(WavedashChainSpeed_total_multiplier_is_capped) {
	// 0.45 s apart: speed 3.4, so link 2 = 3.4, link 3 = min(5, 6.8), link 4+ = min(5, 10.2)
	const auto v = Pays({ { 40 }, { 94 }, { 148 }, { 202 }, { 256 } }, 0.75f, { 5.f, 0.25f });
	const float expected[] = { 0.f, 3.4f, 5.f, 5.f, 5.f };
	for (int i = 0; i < 5; i++) CHECK_NEAR(v[i], expected[i], 0.01f);
	// slow chain keeps the old link multiplier
	const auto w = Pays({ { 40 }, { 130 }, { 220 }, { 310 } }, 0.75f, { 5.f, 0.25f });
	const float slow[] = { 0, 1, 2, 3 };
	for (int i = 0; i < 4; i++) CHECK_NEAR(w[i], slow[i], 0.01f);
}

TEST(WavedashChainSpeed_keeps_aim_weak_dash_and_cooldown) {
	Reward_::AntiFarm anti; anti.aimFloor = 0.25f; anti.cooldownSecs = 4;
	const Reward_::SpeedScale speed = { 5.f, 0.25f };
	CHECK_NEAR(Pays({ { 40 }, { 70, 1.f, 0.f } }, 0.75f, speed, anti)[1], 1.25f, 0.01f); // 5 x 0.25
	CHECK_NEAR(Pays({ { 40 }, { 70, 0.6f } }, 0.75f, speed, anti)[1], 3.0f, 0.01f);      // value still scales it
	CHECK_NEAR(Pays({ { 40 }, { 70, 0.1f }, { 100 } }, 0.75f, speed, anti)[2], 0.f, 0.f); // weak dodge ends the chain
	// a second chain 2 s after a paid link is muted however fast it is
	const auto v = Pays({ { 40 }, { 70 }, { 310 }, { 340 } }, 0.75f, speed, anti);
	CHECK_NEAR(v[1], 5.f, 0.01f);
	CHECK_NEAR(v[3], 0.f, 0.f);
}

TEST(WavedashChainSpeed_ramp_with_the_five_times_point_at_a_tenth) {
	const Reward_::SpeedScale speed = { 5.f, 0.1f };
	CHECK_NEAR(Second(90, 0.75f, speed), 1.0f, 0.01f);
	CHECK_NEAR(Second(54, 0.75f, speed), 2.846f, 0.01f); // 0.45 s
	CHECK_NEAR(Second(30, 0.75f, speed), 4.077f, 0.01f); // 0.25 s
	CHECK_NEAR(Second(12, 0.75f, speed), 5.0f, 0.01f);   // 0.10 s
}

// the proposed live setting: 5x at 0.15 s, the fastest productive gap found on the decision grid
TEST(WavedashChainSpeed_proposed_setting) {
	const Reward_::SpeedScale speed = { 5.f, 0.15f };
	CHECK_NEAR(Second(72, 0.75f, speed), 2.0f, 0.01f);   // 0.60 s
	CHECK_NEAR(Second(54, 0.75f, speed), 3.0f, 0.01f);   // 0.45 s
	CHECK_NEAR(Second(30, 0.75f, speed), 4.333f, 0.01f); // 0.25 s
	CHECK_NEAR(Second(18, 0.75f, speed), 5.0f, 0.01f);   // 0.15 s
}

TEST(WavedashChainSpeed_demo_and_reset_clear_the_clock) {
	Reward_ reward(Reward_::AntiFarm(), true, 0.75f, { 5.f, 0.25f });
	CHECK_NEAR(reward.SpeedMult(0.25f), 5.f, 1e-5f);
	CHECK_NEAR(reward.SpeedMult(2.f), 1.f, 0.f);
	CHECK_NEAR(Reward_().SpeedMult(0.1f), 1.f, 0.f);
}

namespace {
	using namespace RocketSim;

	struct Pattern { bool wall; float v0; int wait, hold, dodgeAt, tilt, dodgeYaw; bool boost; int dodgePitch = -1, period = 0, press = 2, grid = 1; }; // grid: controls may only change every `grid` ticks // period 0: closed loop (restart on landing)
	struct Gaps { float any = 1e9f, productive = 1e9f; int pairs = 0; };

	// closed loop on a real car: after each landing wait, jump, tilt, dodge; landings found by the same tick probe the trainer uses
	Gaps Run(Arena* arena, Car* car, const Pattern& p) {
		CarState s = CarState();
		s.boost = 100;
		if (p.wall) {
			s.pos = Vec(4096 - 17, -4000, 600); s.vel = Vec(0, p.v0, 0);
			s.rotMat.forward = Vec(0, 1, 0); s.rotMat.up = Vec(-1, 0, 0); s.rotMat.right = Vec(0, 0, -1);
		} else {
			s.pos = Vec(2500, -4500, 17); s.vel = Vec(0, p.v0, 0); s.rotMat = Angle(1.5707963f, 0, 0).ToRotMat();
		}
		car->SetState(s);
		for (int t = 0; t < 8; t++) { CarControls c = {}; c.throttle = 1; car->controls = c; arena->Step(1); }

		WavedashTickProbe::Car probe;
		WavedashTickProbe::BeginStep(probe, car->GetState());
		Gaps g;
		int phase = 0, lastAny = -1, lastProductive = -1;
		for (int t = 0; t < 420; t++, phase++) {
			CarControls c = {}; c.throttle = 1;
			const int k = (p.period ? t % p.period : phase) - p.wait;
			if (k >= 0 && k < p.hold) c.jump = true;
			if (k >= p.hold && k < p.dodgeAt) {
				if (p.wall) c.roll = (float)-p.tilt; else c.pitch = (float)p.tilt;
				c.boost = p.boost;
			}
			if (k >= p.dodgeAt && k < p.dodgeAt + p.press) { c.jump = true; c.pitch = (float)p.dodgePitch; c.yaw = (float)p.dodgeYaw; }
			car->controls = c;
			arena->Step(1);
			const CarState now = car->GetState();
			if (WavedashTickProbe::Tick(probe, now)) {
				WavedashTickProbe::Landed(probe, now, Vec(0, 0, 93), 0);
				if (lastAny >= 0) g.pairs++;
				if (lastAny >= 0) g.any = RS_MIN(g.any, (t - lastAny) / 120.f);
				lastAny = t;
				if (probe.value >= WavedashChainReward::MIN_VALUE) {
					if (lastProductive >= 0) g.productive = RS_MIN(g.productive, (t - lastProductive) / 120.f);
					lastProductive = t;
				} else {
					lastProductive = -1; // a weak dodge landing ends the chain
				}
				phase = -((p.grid - 1 - t % p.grid) + 1);
			}
		}
		return g;
	}
}

TEST(WavedashChainSpeed_engine_fastest_chain_gap) {
	static bool inited = false;
	if (!inited) {
		for (const char* path : { "build/collision_meshes", "collision_meshes", "../collision_meshes" }) {
			try { RocketSim::Init(path); inited = true; break; } catch (...) {}
		}
	}
	Arena* arena = Arena::Create(GameMode::SOCCAR);
	Car* car = arena->AddCar(Team::BLUE);
	for (bool wall : { false, true }) {
		Gaps best; Pattern bestP = {};
		int tried = 0, withPairs = 0;
		auto take = [&](const Pattern& p) {
			const Gaps g = Run(arena, car, p);
			tried++;
			withPairs += g.pairs > 0;
			best.any = RS_MIN(best.any, g.any);
			if (g.productive < best.productive) { best.productive = g.productive; bestP = p; }
		};
		for (float v0 : { 500.f, 1000.f })
		for (int wait : { 0, 2, 6 })
		for (int hold : { 1, 4, 8 })
		for (int dodgeAt = hold + 1; dodgeAt <= 140; dodgeAt++)
		for (int tilt : { -1, 0, 1 })
		for (int yaw : { -1, 0, 1 })
		for (int dodgePitch : { -1, 1 })
		for (bool boost : { false, true })
			take({ wall, v0, wait, hold, dodgeAt, tilt, yaw, boost, dodgePitch, 0 });
		// the same input repeated on a fixed period (how the older chain tests drive it)
		for (float v0 : { 500.f, 1000.f })
		for (int period = 16; period <= 96; period += 2)
		for (int dodgeAt = 6; dodgeAt < period; dodgeAt += 2)
		for (int tilt : { -1, 0, 1 })
		for (int yaw : { -1, 0, 1 })
		for (bool boost : { false, true })
			take({ wall, v0, 0, 4, dodgeAt, tilt, yaw, boost, -1, period });
		printf("  %s: %d patterns (%d landed twice), fastest gap between dodge landings %.3f s, between PRODUCTIVE ones %.3f s (v0 %.0f wait %d hold %d dodgeAt %d tilt %d yaw %d dodgePitch %d period %d boost %d)\n",
			wall ? "wall" : "floor", tried, withPairs, best.any, best.productive, bestP.v0, bestP.wait, bestP.hold, bestP.dodgeAt, bestP.tilt, bestP.dodgeYaw, bestP.dodgePitch, bestP.period, (int)bestP.boost);
		CHECK(withPairs > 0);
	}
	delete arena;
}

// the same question for what a tickSkip 4 policy can actually press: every control change on a 4-tick boundary
TEST(WavedashChainSpeed_engine_fastest_gap_on_the_decision_grid) {
	Arena* arena = Arena::Create(GameMode::SOCCAR);
	Car* car = arena->AddCar(Team::BLUE);
	for (bool wall : { false, true }) {
		float best = 1e9f; int tried = 0, under015 = 0, under025 = 0, under045 = 0, under075 = 0;
		auto take = [&](const Pattern& p) {
			const Gaps g = Run(arena, car, p);
			tried++;
			under015 += g.productive <= 0.15f; under025 += g.productive <= 0.25f; under045 += g.productive <= 0.45f; under075 += g.productive <= 0.75f;
			best = RS_MIN(best, g.productive);
		};
		for (float v0 : { 500.f, 1000.f })
		for (int wait : { 0, 4, 8 })
		for (int hold : { 4, 8 })
		for (int dodgeAt = hold + 4; dodgeAt <= 140; dodgeAt += 4)
		for (int tilt : { -1, 0, 1 })
		for (int yaw : { -1, 0, 1 })
		for (int dodgePitch : { -1, 1 })
		for (bool boost : { false, true })
			take({ wall, v0, wait, hold, dodgeAt, tilt, yaw, boost, dodgePitch, 0, 4, 4 });
		for (float v0 : { 500.f, 1000.f })
		for (int period = 16; period <= 96; period += 4)
		for (int dodgeAt = 8; dodgeAt < period; dodgeAt += 4)
		for (int tilt : { -1, 0, 1 })
		for (int yaw : { -1, 0, 1 })
		for (bool boost : { false, true })
			take({ wall, v0, 0, 4, dodgeAt, tilt, yaw, boost, -1, period, 4, 4 });
		printf("  %s on the 4-tick grid: %d patterns, fastest productive gap %.3f s; patterns reaching <=0.15 s %d, <=0.25 s %d, <=0.45 s %d, <=0.75 s %d\n",
			wall ? "wall" : "floor", tried, best, under015, under025, under045, under075);
		CHECK(best < 1.f);
	}
	delete arena;
}
