#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/PlayerBall/FlipResetSetupReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetApproachReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetQualityReward.h>
#include <RLGymCPP/Rewards/PlayerBall/GoalwardAirTouchReward.h>
#include <RLGymCPP/StateSetters/WallSetupState.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

using namespace RLGC;
using namespace RewardTest;

// Flip reset chain (2026-11-28). Report: docs/reward_scenarios/FlipResetChain_2026-11-28.md.
// First part: fabricated states (logic). Last part: real RocketSim arenas (engine flags and the wall setter).

namespace {
	constexpr float DT30 = 4.f / 120.f;

	struct F {
		Vec ball = Vec(0, 1000, 1200), ballVel = Vec(0, 0, 0);
		Vec car = Vec(0, 880, 1100), carVel = Vec(0, 0, 0);
		Vec up = Vec(0, 0, -1);     // set from the ball unless overridden
		bool wheelsToBall = true;
		bool ground = false, touch = false, spent = true, flipping = false, demoed = false;
	};

	template <class R>
	std::vector<float> Play(R& reward, const std::vector<F>& fr, Team team = Team::BLUE, float dt = DT30) {
		std::vector<GameState> st(fr.size());
		for (size_t i = 0; i < fr.size(); i++) {
			const F& f = fr[i];
			st[i].deltaTime = dt;
			Player p = MakePlayer(1, 0, team, f.car);
			p.vel = f.carVel; p.isOnGround = f.ground; p.ballTouchedStep = f.touch; p.isDemoed = f.demoed;
			// spent: jumped and flipped; otherwise the flip is free (never jumped)
			p.hasJumped = f.spent; p.hasFlipped = f.spent; p.hasDoubleJumped = false; p.airTimeSinceJump = 0; p.isFlipping = f.flipping;
			Vec toBall = (f.ball - f.car).Normalized();
			p.rotMat.up = f.wheelsToBall ? toBall * -1.f : f.up;
			p.rotMat.forward = Vec(1, 0, 0); p.rotMat.right = Vec(0, 1, 0);
			st[i].players.push_back(p);
			st[i].ball.pos = f.ball; st[i].ball.vel = f.ballVel;
		}
		for (size_t i = 1; i < st.size(); i++) { st[i].prev = &st[i - 1]; st[i].players[0].prev = &st[i - 1].players[0]; }
		reward.Reset(st[0]);
		std::vector<float> out;
		for (auto& s : st) out.push_back(reward.GetReward(s.players[0], s, false));
		return out;
	}
	float Sum(const std::vector<float>& v) { float t = 0; for (float x : v) t += x; return t; }
	int Count(const std::vector<float>& v) { int n = 0; for (float x : v) if (x != 0) n++; return n; }

	// spent approach, wheel contact (car reads grounded on the ball), flip restored
	std::vector<F> ResetSeq(const F& base = F()) {
		F a = base; a.spent = true;
		F t = base; t.touch = true; t.ground = true; t.spent = false;
		F r = base; r.spent = false;
		return { a, a, t, r, r };
	}
	float Quality(const std::vector<F>& v, Team team = Team::BLUE) { FlipResetQualityReward q; return Sum(Play(q, v, team)); }
}

// ------------------------------- strict reset -------------------------------

TEST(FlipChain_reset_pays_once_with_quality) {
	FlipResetQualityReward q;
	auto out = Play(q, ResetSeq());
	CHECK_EQ(Count(out), 1);
	CHECK(out[3] > 0.6f && out[3] <= 1.0f);     // paid on the false -> true step
}

TEST(FlipChain_reset_rejects_free_flip_wall_roof_low_and_ground) {
	auto v = ResetSeq(); for (F& f : v) f.spent = false; v[2].ground = true;       // drove off a wall: never lost the flip
	CHECK_NEAR(Quality(v), 0.f, 1e-6f);
	F wall; wall.ball = Vec(3980, 1000, 1200); wall.car = Vec(3950, 880, 1100);   CHECK_NEAR(Quality(ResetSeq(wall)), 0.f, 1e-6f);
	F low; low.ball = Vec(0, 1000, 390); low.car = Vec(0, 920, 310);              CHECK_NEAR(Quality(ResetSeq(low)), 0.f, 1e-6f);
	F floor; floor.ball = Vec(0, 1000, 450); floor.car = Vec(0, 880, 290);        CHECK_NEAR(Quality(ResetSeq(floor)), 0.f, 1e-6f);
	F roof; roof.wheelsToBall = false; roof.up = Vec(0, 0.5f, 0.866f);            CHECK_NEAR(Quality(ResetSeq(roof)), 0.f, 1e-6f);
	auto untouched = ResetSeq(); untouched[2].touch = false;                      CHECK_NEAR(Quality(untouched), 0.f, 1e-6f);
}

TEST(FlipChain_reset_quality_orders_angle_and_side) {
	F good;                                                     // car below and behind (away from the orange goal)
	F wrongSide = good; wrongSide.car = Vec(0, 1120, 1100);
	F level = good; level.car = Vec(0, 840, 1200);
	F tilted = good; tilted.wheelsToBall = false;
	{ Vec u = (good.car - good.ball).Normalized(); tilted.up = (u + Vec(0.8f, 0, 0)).Normalized(); } // about 39 deg off
	const float g = Quality(ResetSeq(good));
	CHECK(g > Quality(ResetSeq(wrongSide)) + 0.1f);
	CHECK(g > Quality(ResetSeq(level)) + 0.05f);
	CHECK(g > Quality(ResetSeq(tilted)) + 0.1f);
	CHECK(Quality(ResetSeq(tilted)) > 0.f);
}

TEST(FlipChain_reset_chain_pays_more_each_time_without_cooldown) {
	auto one = ResetSeq();
	std::vector<F> v;
	for (int k = 0; k < 6; k++) for (const F& f : one) v.push_back(f);   // back to back: 0.167 s per cycle, flip used before each
	FlipResetQualityReward q;
	auto out = Play(q, v);
	CHECK_EQ(Count(out), 6);
	const float base = Quality(one);
	const float mult[6] = { 1.f, 1.5f, 2.f, 2.5f, 3.f, 3.f };
	for (int k = 0; k < 6; k++) CHECK_NEAR(out[5 * k + 3], base * mult[k], 1e-5f);
	// wheels bouncing on the ball without using the flip: still one reset
	std::vector<F> bounce = one;
	for (int k = 0; k < 10; k++) { bounce.push_back(one[2]); bounce.push_back(one[3]); }
	CHECK_EQ(Count(Play(q, bounce)), 1);
	// landing ends the chain: the next one is a first reset again
	std::vector<F> landed = one; F ground; ground.car = Vec(0, -1000, 17); ground.ground = true; ground.spent = false; landed.push_back(ground);
	for (const F& f : one) landed.push_back(f);
	auto o2 = Play(q, landed);
	CHECK_EQ(Count(o2), 2);
	CHECK_NEAR(o2[9], base, 1e-5f);
}

TEST(FlipChain_reset_arm_window) {
	FlipResetQualityReward q;
	// the flip comes back 5 steps (0.167 s) after the touch: paid; 8 steps (0.27 s): not
	for (int gap : { 4, 8 }) {
		F air; F t; t.touch = true; t.ground = true; t.spent = false; F wait = t; wait.touch = false; F r; r.spent = false;
		std::vector<F> v = { air, air, t };
		for (int i = 0; i < gap; i++) v.push_back(wait);
		v.push_back(r);
		CHECK_EQ(Count(Play(q, v)), gap == 4 ? 1 : 0);
	}
}

TEST(FlipChain_reset_orange_mirror) {
	F b; F o = b; o.ball = Vec(0, -1000, 1200); o.car = Vec(0, -880, 1100);
	CHECK_NEAR(Quality(ResetSeq(o), Team::ORANGE), Quality(ResetSeq(b)), 1e-5f);
}

// ------------------------------- goalward air touch -------------------------------

namespace {
	F Hit(Vec ball = Vec(0, 1000, 1000), Vec vel = Vec(0, 1500, 0)) {
		F f; f.ball = ball; f.ballVel = vel; f.car = ball + Vec(0, -140, -60); f.touch = true; f.spent = false; return f;
	}
	float HitPay(const F& f) { F before = f; before.touch = false; before.ballVel = Vec(0, 0, 0); GoalwardAirTouchReward r; return Play(r, { before, f })[1]; }
}

TEST(FlipChain_goalward_touch_gates_and_factors) {
	CHECK_NEAR(HitPay(Hit()), 1.f, 1e-4f);
	CHECK_NEAR(HitPay(Hit(Vec(0, 1000, 1000), Vec(0, -1500, 0))), 0.f, 1e-6f);       // toward our own goal
	CHECK_NEAR(HitPay(Hit(Vec(0, 1000, 1000), Vec(1500, 0, 0))), 0.f, 1e-6f);        // sideways
	CHECK_NEAR(HitPay(Hit(Vec(3900, 1000, 1200))), 0.f, 1e-6f);                      // hugging the side wall
	CHECK_NEAR(HitPay(Hit(Vec(3521, 1000, 1000), Vec(-900, 1100, 0))), 0.5f, 0.01f); // 575 uu off the wall
	CHECK(HitPay(Hit(Vec(0, 4900, 500))) > 0.9f);                                    // in front of the goal mouth is not "a wall"
	CHECK_NEAR(HitPay(Hit(Vec(2500, 5000, 1200), Vec(-1500, 100, 0))), 0.f, 1e-6f);  // against the backboard
	CHECK_NEAR(HitPay(Hit(Vec(0, 1000, 390))), 0.f, 1e-6f);                          // low ball
	CHECK_NEAR(HitPay(Hit(Vec(0, 1000, 1900))), 0.f, 1e-6f);                         // at the ceiling
	CHECK_NEAR(HitPay(Hit(Vec(0, 1000, 1000), Vec(0, 250, 0))), 0.f, 1e-6f);         // too slow
	F g = Hit(); g.car = Vec(0, 860, 200); CHECK_NEAR(HitPay(g), 0.f, 1e-6f);        // car too low
	F o = Hit(Vec(0, -1000, 1000), Vec(0, -1500, 0)); o.car = Vec(0, -860, 940);
	GoalwardAirTouchReward r; F ob = o; ob.touch = false; ob.ballVel = Vec(0, 0, 0);
	CHECK_NEAR(Play(r, { ob, o }, Team::ORANGE)[1], 1.f, 1e-4f);
}

TEST(FlipChain_goalward_touch_juggle_is_bounded) {
	// one touch every 0.6 s for 12 s in the same airtime, each a full-value touch
	std::vector<F> v;
	for (int k = 0; k < 20; k++) {
		F q = Hit(); q.touch = false; q.ballVel = Vec(0, 0, 0);
		for (int i = 0; i < 17; i++) v.push_back(q);
		v.push_back(Hit());
	}
	GoalwardAirTouchReward r;
	CHECK_NEAR(Sum(Play(r, v)), 1.75f, 1e-4f);
	// touching on every step inside the cooldown pays once
	std::vector<F> w = { v[0] }; for (int i = 0; i < 10; i++) { w.push_back(v[0]); w.push_back(Hit()); }
	CHECK(Sum(Play(r, w)) <= 1.5f + 1e-4f);
}

TEST(FlipChain_finish_after_reset_pays_double_once) {
	auto v = ResetSeq();
	F flipHit = Hit(); flipHit.spent = true; flipHit.flipping = true;
	F idle = flipHit; idle.touch = false; idle.ballVel = Vec(0, 0, 0);
	v.push_back(idle); v.push_back(flipHit); v.push_back(idle); v.push_back(flipHit);
	GoalwardAirTouchReward r;
	auto out = Play(r, v);
	CHECK_NEAR(out[out.size() - 3], 2.f, 1e-4f);
	CHECK_NEAR(out.back(), 0.f, 1e-6f);               // cooldown, and the finish is spent
	// the same flip touch without a reset is a plain touch
	CHECK_NEAR(HitPay(flipHit), 1.f, 1e-4f);
}

// ------------------------------- wall stage of setup / approach -------------------------------

namespace {
	F Carry() { F f; f.car = Vec(4079, 2000, 500); f.ball = Vec(3980, 2050, 750); f.ballVel = Vec(0, 200, 700); f.carVel = Vec(0, 200, 700); f.ground = true; f.spent = false; return f; }
}

TEST(FlipChain_wall_carry_pays_only_in_chain_mode_and_is_bounded) {
	FlipResetSetupReward off, on(true);
	std::vector<F> v(30 * 30, Carry());
	CHECK_NEAR(Sum(Play(off, v)), 0.f, 1e-6f);
	const float total = Sum(Play(on, v));
	CHECK(total > 1.f && total <= 1.0f + 0.1f * 30.f + 0.05f);   // bucket 1.0 + refill over 30 s
	// same pay per second at 15 and 30 Hz
	std::vector<F> a(10, Carry()), b(20, Carry());
	CHECK_NEAR(Sum(Play(on, a, Team::BLUE, 2 * DT30)), Sum(Play(on, b, Team::BLUE, DT30)), 1e-4f);
	F falling = Carry(); falling.ballVel = Vec(0, 200, -100);
	CHECK_NEAR(Sum(Play(on, { falling, falling })), 0.f, 1e-6f);
	F own = Carry(); own.car.y = -2000; own.ball.y = -1950;
	CHECK_NEAR(Sum(Play(on, { own, own })), 0.f, 1e-6f);
}

TEST(FlipChain_launch_once_until_back_on_the_floor) {
	F hit = Carry(); hit.touch = true; hit.ballVel = Vec(-800, 600, -50);   // leaving the wall: not a carry
	F c = Carry();
	F floor; floor.car = Vec(3000, 2000, 17); floor.ground = true; floor.ball = Vec(0, 0, 1000);
	FlipResetSetupReward on(true);
	auto out = Play(on, { c, hit, c, hit, c, hit, floor, c, hit });
	int launches = 0; for (float x : out) if (x > 0.2f) launches++;
	CHECK_EQ(launches, 2);
}

TEST(FlipChain_approach_arms_from_a_wall_carry_and_pays_while_rising) {
	std::vector<F> v = { Carry(), Carry() };
	F air; air.ball = Vec(3300, 2100, 1000); air.ballVel = Vec(-400, 100, 300); air.car = Vec(3500, 2050, 750); air.carVel = Vec(-400, 100, 450); air.spent = true;
	F air2 = air; air2.ball = Vec(3287, 2103, 1008); air2.car = Vec(3470, 2060, 778);
	v.push_back(air); v.push_back(air2);
	FlipResetApproachReward off, on(true);
	CHECK_NEAR(Sum(Play(off, v)), 0.f, 1e-6f);
	CHECK(Sum(Play(on, v)) > 0.02f);
	std::vector<F> away = v; away.back().car = Vec(3560, 2030, 700);          // moving away from the intercept
	CHECK(Sum(Play(on, away)) < Sum(Play(on, v)));
}

// ------------------------------- engine -------------------------------

namespace {
	void InitEngine() {
		static bool done = false;
		if (done) return;
		for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
			if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
		done = true;
	}
	struct E { int pays = 0, engineResets = 0; float paid = 0; };
	// A car rises into a high ball at 30 Hz. spend: jumped and flipped beforehand; roofSign -1 = wheels toward the ball.
	E Rise(bool spend, float roofSign, float speed, float z0) {
		InitEngine();
		Arena* arena = Arena::Create(GameMode::SOCCAR);
		Car* car = arena->AddCar(Team::BLUE);
		BallState bs; bs.pos = Vec(0, 0, 1200);
		CarState cs = {};
		cs.pos = Vec(0, -40, z0);
		cs.rotMat = RotMat::LookAt(Vec(1, 0, 0), Vec(0, 0, roofSign));
		cs.vel = Vec(0, 0, speed); cs.isOnGround = false;
		if (spend) { cs.hasJumped = true; cs.hasFlipped = true; cs.airTime = 0.6f; cs.airTimeSinceJump = 0.6f; }
		car->SetState(cs); arena->ball->SetState(bs);
		FlipResetQualityReward reward;
		GameState gs(arena), prevGs;
		reward.Reset(gs);
		E r; bool prev = car->GetState().HasFlipReset();
		for (int step = 0; step < 60; step++) {
			arena->Step(4);
			prevGs = gs;
			gs.UpdateFromArena(arena, std::vector<Action>(1), &prevGs);
			float v = reward.GetReward(gs.players[0], gs, false);
			if (v > 0) { r.pays++; r.paid += v; }
			bool now = car->GetState().HasFlipReset();
			if (now && !prev) r.engineResets++;
			prev = now;
		}
		delete arena;
		return r;
	}
}

TEST(FlipChain_engine_reset_is_paid_once_and_wheels_only) {
	int trials = 0, withReset = 0, paidTrials = 0, over = 0, roofPays = 0, freePays = 0;
	float mean = 0;
	for (float speed : { 300.f, 550.f, 900.f, 1400.f, 2000.f })
		for (float z0 = 700; z0 < 800; z0 += 7) {
			E r = Rise(true, -1.f, speed, z0);
			trials++;
			if (r.engineResets > 0) { withReset++; if (r.pays > 0) paidTrials++; }
			if (r.pays > 1) over++;
			mean += r.paid;
			roofPays += Rise(true, 1.f, speed, z0).pays;
			freePays += Rise(false, -1.f, speed, z0).pays;
		}
	printf("  engine: %d trials, %d engine resets, %d paid, mean quality %.2f, roof pays %d, free-flip pays %d\n",
		trials, withReset, paidTrials, paidTrials ? mean / paidTrials : 0, roofPays, freePays);
	CHECK(withReset > 0);
	CHECK(paidTrials >= withReset * 9 / 10);
	CHECK_EQ(over, 0);
	CHECK_EQ(roofPays, 0);
	CHECK_EQ(freePays, 0);
}

TEST(FlipChain_engine_wall_setups_are_valid_and_hold) {
	InitEngine();
	struct Cfg { int blue, orange; };
	for (Cfg cfg : { Cfg{ 1, 1 }, Cfg{ 3, 3 }, Cfg{ 2, 1 } }) {
		Arena* a = Arena::Create(GameMode::SOCCAR);
		std::vector<Car*> cars;
		for (int i = 0; i < cfg.blue; i++) cars.push_back(a->AddCar(Team::BLUE));
		for (int i = 0; i < cfg.orange; i++) cars.push_back(a->AddCar(Team::ORANGE));
		WallSetupState setter;
		const int N = 2000;
		int wallStart = 0, airStart = 0, setupBlue = 0, stayed = 0, carryQual = 0, bad = 0, earlyTouch = 0;
		for (int n = 0; n < N; n++) {
			setter.ResetArena(a);
			BallState b = a->ball->GetState();
			if (fabsf(b.pos.x) > 4096 - 92 || fabsf(b.pos.y) > 4800 || b.pos.z < 400 || b.pos.z > 1960) bad++;
			Car* setup = nullptr; int air = 0;
			for (size_t i = 0; i < cars.size(); i++) {
				CarState s = cars[i]->GetState();
				if (fabsf(s.pos.x) > 4096 || fabsf(s.pos.y) > 5120 || fabsf(s.pos.x) + fabsf(s.pos.y) > 7950) bad++;
				if (s.pos.z > 100) { setup = cars[i]; air++; }
				for (size_t j = i + 1; j < cars.size(); j++) if ((s.pos - cars[j]->GetState().pos).Length() < 200) bad++;
				if ((s.pos - b.pos).Length() < 150) bad++;
			}
			if (air != 1) { bad++; continue; }
			CarState s = setup->GetState();
			const float sign = setup->team == Team::BLUE ? 1.f : -1.f;
			if (sign * s.pos.y < 0 || sign * b.pos.y < 0) bad++;         // attacking half of the setup car
			if (setup->team == Team::BLUE) setupBlue++;
			const bool onWall = s.isOnGround;
			if (onWall) {
				wallStart++;
				CarControls c; c.throttle = 1; c.boost = true; setup->controls = c;
				a->Step(24);                                              // 0.2 s
				CarState after = setup->GetState();
				if (after.isOnGround && after.pos.z > s.pos.z && fabsf(after.pos.x) > 3950) stayed++;
				Player p = MakePlayer(1, 0, setup->team, after.pos); p.isOnGround = after.isOnGround;
				GameState gs; gs.ball.pos = a->ball->GetState().pos; gs.ball.vel = a->ball->GetState().vel;
				if (FlipResetGeo::WallCarryQualifies(p, gs)) carryQual++;
				if (cars.size() && (a->ball->GetState().pos - after.pos).Length() < 130) earlyTouch++;
			} else {
				airStart++;
				if (s.HasFlipReset()) bad++;                              // the jump is spent: a reset is something to earn
				if ((-s.rotMat.up).Dot((b.pos - s.pos).Normalized()) < 0.5f) bad++;
				setup->controls = {};
			}
		}
		printf("  %dv%d: wall starts %d air starts %d, setup blue %d, still on wall and climbing after 0.2s %d, carry qualifies %d, ball touched %d, bad %d\n",
			cfg.blue, cfg.orange, wallStart, airStart, setupBlue, stayed, carryQual, earlyTouch, bad);
		CHECK_EQ(bad, 0);
		CHECK(wallStart > N * 68 / 100 && wallStart < N * 82 / 100);
		CHECK(setupBlue > N * 45 / 100 && setupBlue < N * 55 / 100);
		CHECK(stayed > wallStart * 95 / 100);
		delete a;
	}
}

// Can the under-the-ball start produce a paid reset at all? No input: the car drifts into the ball as spawned. 30 Hz, 2 s.
TEST(FlipChain_engine_air_under_start_can_reach_a_paid_reset) {
	InitEngine();
	Arena* a = Arena::Create(GameMode::SOCCAR);
	Car* cars[2] = { a->AddCar(Team::BLUE), a->AddCar(Team::ORANGE) };
	WallSetupState setter;
	int airStarts = 0, touched = 0, engine = 0, paid = 0;
	for (int n = 0; n < 1500; n++) {
		setter.ResetArena(a);
		int who = -1;
		for (int i = 0; i < 2; i++) if (!cars[i]->GetState().isOnGround) who = i;
		if (who < 0) continue;
		airStarts++;
		for (Car* c : cars) c->controls = {};
		FlipResetQualityReward reward;
		GameState gs(a), prevGs;
		reward.Reset(gs);
		bool t = false, e = false, p = false, prev = false;
		for (int step = 0; step < 60; step++) {
			a->Step(4);
			prevGs = gs;
			gs.UpdateFromArena(a, std::vector<Action>(2), &prevGs);
			for (int i = 0; i < 2; i++) {
				float v = reward.GetReward(gs.players[i], gs, false);
				if (i == who && v > 0) p = true;
			}
			if (gs.players[who].ballTouchedStep) t = true;
			bool now = cars[who]->GetState().HasFlipReset();
			if (now && !prev && t) e = true;
			prev = now;
		}
		touched += t; engine += e; paid += p;
	}
	printf("  air-under, no input: %d starts, %d touch the ball, %d engine resets after a touch, %d paid\n", airStarts, touched, engine, paid);
	CHECK(paid > 0);
	CHECK(paid <= engine);
	delete a;
}
