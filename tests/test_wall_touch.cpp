#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/ZeroSumReward.h>
#include <RLGymCPP/Rewards/PlayerBall/WallTouchReward.h>

#include <cmath>
#include <cstdio>
#include <filesystem>

using namespace RLGC;
using namespace RewardTest;

// Scenarios of docs/reward_scenarios/WallTouchReward_2026-12-01.md. Hand values: dir = unit(goal (0,5120,321) - previous ball).
//   A (hit): previous ball (3980,0,750) at rest -> dir (-0.6124, 0.7878, -0.0660); the touch adds 500 uu/s along dir, car 600 up
//     -> hit 0.5, |ball - car| 806 -> catch 0, height at z 750 = 0.75 -> 0.375
//   B (catch): car (0,0,600), ball (0,100,560), previous (0,-200,300) at z 1300 -> rel 107.70 -> catch 0.86538, height 1;
//     hit about 0.18 (smaller) -> 0.86538

namespace {
	struct F {
		Vec car = Vec(4079, 0, 600), carVel = Vec(0, 0, 600), up = Vec(-1, 0, 0);
		Vec ball = Vec(3980, 0, 750), ballVel = Vec(0, 0, 0);
		bool ground = true, touch = false, demoed = false;
	};
	F Rest() { return F(); }
	F Floor() { F f; f.car = Vec(2000, 0, 17); f.up = Vec(0, 0, 1); f.carVel = Vec(0, 0, 0); return f; }
	F HitA() { F f; f.touch = true; f.ballVel = Vec(-306.19f, 393.90f, -33.00f); return f; }

	std::vector<float> Run(const std::vector<F>& frames, Team team = Team::BLUE, WallTouchReward* given = nullptr) {
		WallTouchReward own; WallTouchReward& r = given ? *given : own;
		std::vector<GameState> st(frames.size());
		for (size_t i = 0; i < frames.size(); i++) {
			const F& f = frames[i];
			st[i].deltaTime = 4.f / 120.f;
			Player p = MakePlayer(1, 0, team, f.car);
			p.vel = f.carVel; p.isOnGround = f.ground; p.ballTouchedStep = f.touch; p.isDemoed = f.demoed;
			p.rotMat = RotMat::GetIdentity(); p.rotMat.up = f.up;
			st[i].players.push_back(p); st[i].ball.pos = f.ball; st[i].ball.vel = f.ballVel;
		}
		for (size_t i = 1; i < st.size(); i++) st[i].prev = &st[i - 1];
		if (!given) r.Reset(st[0]);
		std::vector<float> out;
		for (auto& s : st) { r.PreStep(s); out.push_back(r.GetReward(s.players[0], s, false)); }
		return out;
	}
	float Touch(F f, Team team = Team::BLUE) { return Run({ Rest(), f }, team)[1]; }
	float Sum(const std::vector<float>& v) { float s = 0; for (float x : v) s += x; return s; }
}

TEST(WallTouch_hit_toward_goal_pays_height_times_hit) {
	CHECK_NEAR(Touch(HitA()), 0.375f, 0.001f);
}

TEST(WallTouch_catch_pays_when_the_ball_moves_with_the_car) {
	F prev; prev.ball = Vec(3980, 0, 1300); prev.ballVel = Vec(0, -200, 300);
	F now = prev; now.touch = true; now.ballVel = Vec(0, 100, 560);
	CHECK_NEAR(Run({ prev, now })[1], 0.86538f, 0.001f);
}

TEST(WallTouch_a_hit_away_from_goal_and_away_from_the_car_pays_nothing_and_keeps_the_payment) {
	F away = HitA(); away.ballVel = Vec(306.19f, -393.90f, 33.00f); away.carVel = Vec(0, 900, 0);
	auto v = Run({ Rest(), away, Rest(), HitA() });
	CHECK_EQ(v[1], 0.f);
	CHECK(v[3] > 0.3f);
}

TEST(WallTouch_orange_mirrors_blue) {
	F prev; prev.car.x = -4079; prev.up = Vec(1, 0, 0); prev.ball = Vec(-3980, 0, 750);
	F now = prev; now.touch = true; now.ballVel = Vec(306.19f, -393.90f, -33.00f);
	CHECK_NEAR(Run({ prev, now }, Team::ORANGE)[1], 0.375f, 0.001f);
}

TEST(WallTouch_height_boundaries) {
	CHECK_EQ(WallTouchReward::HeightCredit(299), 0.f);
	CHECK_NEAR(WallTouchReward::HeightCredit(300), 0.5f, 1e-5f);
	CHECK_NEAR(WallTouchReward::HeightCredit(750), 0.75f, 1e-5f);
	CHECK_NEAR(WallTouchReward::HeightCredit(1200), 1.f, 1e-5f);
	CHECK_NEAR(WallTouchReward::HeightCredit(1900), 1.f, 1e-5f);
	F low = HitA(); low.ball.z = 299; CHECK_EQ(Touch(low), 0.f);
}

TEST(WallTouch_needs_a_touch_a_wall_and_a_live_car) {
	F f = HitA(); f.touch = false; CHECK_EQ(Touch(f), 0.f);
	f = HitA(); f.ground = false; CHECK_EQ(Touch(f), 0.f);                                   // airborne beside the wall
	f = HitA(); f.up = Vec(0, 0, 1); CHECK_EQ(Touch(f), 0.f);                                // floor
	f = HitA(); f.up = Vec(0, 0, -1); f.car.z = 2027; CHECK_EQ(Touch(f), 0.f);               // ceiling
	f = HitA(); f.demoed = true; CHECK_EQ(Touch(f), 0.f);
	f = HitA(); f.car = Vec(0, 0, 800); CHECK_EQ(Touch(f), 0.f);                             // sideways in open air, wheels "grounded" on the ball
	CHECK_EQ(Run({ HitA() })[0], 0.f);                                                       // no previous state
}

TEST(WallTouch_wall_margin_back_wall_and_corner) {
	F f = HitA(); f.car.x = 3897; CHECK(Touch(f) > 0);
	f.car.x = 3895; CHECK_EQ(Touch(f), 0.f);
	f = HitA(); f.car = Vec(1500, 5103, 600); f.up = Vec(0, -1, 0); CHECK(Touch(f) > 0);     // back wall
	f = HitA(); f.car = Vec(3300, 4740, 600); f.up = Vec(-0.7071f, -0.7071f, 0); CHECK(Touch(f) > 0); // corner
}

TEST(WallTouch_one_payment_per_wall_ride) {
	F air = Rest(); air.ground = false;
	F ceil = Rest(); ceil.up = Vec(0, 0, -1); ceil.car.z = 2027;
	auto v = Run({ Rest(), HitA(), HitA(), air, HitA(), ceil, HitA(), Floor(), Rest(), HitA() });
	CHECK(v[1] > 0);
	CHECK_EQ(v[2], 0.f);  // same ride
	CHECK_EQ(v[4], 0.f);  // air time does not re-arm
	CHECK_EQ(v[6], 0.f);  // nor does the ceiling
	CHECK(v[9] > 0);      // the floor does
}

TEST(WallTouch_a_weak_touch_uses_the_ride_payment) { // known limit of the design, pinned so a change is deliberate
	F weak = Rest(); weak.touch = true; weak.carVel = Vec(0, 0, 790); // ball at rest, 790 apart: catch 0.0125
	auto v = Run({ Rest(), weak, HitA() });
	CHECK_NEAR(v[1], 0.75f * 0.0125f, 1e-4f);
	CHECK_EQ(v[2], 0.f);
}

TEST(WallTouch_reset_rearms) {
	WallTouchReward r; GameState init; init.players.push_back(MakePlayer(1, 0, Team::BLUE, Vec()));
	r.Reset(init);
	CHECK(Run({ Rest(), HitA() }, Team::BLUE, &r)[1] > 0);
	CHECK_EQ(Run({ Rest(), HitA() }, Team::BLUE, &r)[1], 0.f);
	r.Reset(init);
	CHECK(Run({ Rest(), HitA() }, Team::BLUE, &r)[1] > 0);
}

TEST(WallTouch_farm_staying_on_the_wall_and_tapping_pays_once) {
	std::vector<F> frames = { Rest() };
	for (int i = 0; i < 300; i++) frames.push_back(HitA()); // 10 s of touching every step
	CHECK_NEAR(Sum(Run(frames)), 0.375f, 0.001f);
}

TEST(WallTouch_zero_sum_1v1_and_each_car_has_its_own_payment) {
	WallTouchReward* raw = new WallTouchReward(); Reward* zs = new ZeroSumReward(raw, 0.6f);
	std::vector<GameState> st(3);
	for (auto& s : st) {
		F f = HitA();
		Player a = MakePlayer(1, 0, Team::BLUE, f.car); a.vel = f.carVel; a.rotMat = RotMat::GetIdentity(); a.rotMat.up = f.up; a.ballTouchedStep = true;
		Player b = MakePlayer(2, 1, Team::ORANGE, Vec(0, 3000, 17)); b.rotMat = RotMat::GetIdentity();
		s.players = { a, b }; s.ball.pos = f.ball; s.ball.vel = f.ballVel;
	}
	st[0].ball.vel = Vec(); st[1].prev = &st[0]; st[2].prev = &st[1];
	zs->Reset(st[0]);
	auto first = zs->GetAllRewards(st[1], false);
	CHECK_NEAR(first[0], 0.375f, 0.001f);
	CHECK_NEAR(first[0] + first[1], 0.f, 1e-6f);
	auto second = zs->GetAllRewards(st[2], false);
	CHECK_EQ(second[0], 0.f);
	delete zs;
}

// ENGINE: real contacts, so the flags are not invented.
namespace {
	void InitRocketSimWT() {
		static bool done = false;
		if (done) return;
		for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
			if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
		done = true;
	}
	struct Probe { int touches = 0, onWallTouches = 0, paidSteps = 0, grounded = 0, touchGrounded = 0; float paid = 0; };
	Probe Drive(Arena* arena, Car* car, int steps, int skip = 4) {
		Probe out; WallTouchReward r; GameState prev, cur;
		auto snap = [&](GameState& g) {
			CarState cs = car->GetState(); BallState bs = arena->ball->GetState();
			Player p = MakePlayer(1, 0, Team::BLUE, cs.pos);
			p.vel = cs.vel; p.isOnGround = cs.isOnGround; p.rotMat = cs.rotMat;
			p.ballTouchedStep = cs.ballHitInfo.isValid && cs.ballHitInfo.tickCountWhenHit >= arena->tickCount - skip;
			g = GameState(); g.players = { p }; g.ball.pos = bs.pos; g.ball.vel = bs.vel;
		};
		snap(prev); r.Reset(prev);
		for (int s = 0; s < steps; s++) {
			arena->Step(skip);
			snap(cur); cur.prev = &prev;
			const Player& p = cur.players[0];
			if (p.isOnGround) out.grounded++;
			if (p.isOnGround && p.ballTouchedStep) out.touchGrounded++;
			if (p.ballTouchedStep) { out.touches++; if (WallJumpToBallReward::OnWall(p)) out.onWallTouches++; }
			float v = r.GetReward(p, cur, false);
			if (v > 0) { out.paidSteps++; out.paid += v; }
			prev = cur; prev.prev = nullptr;
		}
		return out;
	}
}

TEST(WallTouch_engine_a_car_driving_along_a_wall_into_the_ball_is_paid_once) {
	InitRocketSimWT();
	Arena* arena = Arena::Create(GameMode::SOCCAR);
	Car* car = arena->AddCar(Team::BLUE);
	CarState cs; cs.pos = Vec(4079, -300, 700); cs.vel = Vec(0, 1200, 0); cs.rotMat = Angle(1.5708f, 0, 1.5708f).ToRotMat(); cs.boost = 100; car->SetState(cs);
	car->controls.throttle = 1; car->controls.boost = true;
	BallState bs; bs.pos = Vec(3995, 60, 700); bs.vel = Vec(0, 300, 0); arena->ball->SetState(bs);
	Probe p = Drive(arena, car, 30);
	std::printf("  wall drive into ball: touch steps %d, on-wall %d, paid steps %d, paid %.3f\n", p.touches, p.onWallTouches, p.paidSteps, p.paid);
	CHECK(p.onWallTouches >= 1);
	CHECK_EQ(p.paidSteps, 1);
	CHECK(p.paid > 0 && p.paid <= 1);
	delete arena;
}

TEST(WallTouch_engine_wheels_on_the_ball_in_open_air_pay_nothing) {
	InitRocketSimWT();
	int grounded = 0, both = 0; float paid = 0;
	for (float gap : { 100.f, 110.f, 120.f, 130.f }) {
		for (float closing : { 100.f, 400.f, 900.f }) {
			Arena* arena = Arena::Create(GameMode::SOCCAR);
			Car* car = arena->AddCar(Team::BLUE);
			CarState cs; cs.pos = Vec(0, 0, 900); cs.rotMat = Angle(1.5708f, 0, 1.5708f).ToRotMat(); // rolled on its side
			cs.vel = cs.rotMat.up * -closing; // wheels first into the ball
			car->SetState(cs);
			BallState bs; bs.pos = cs.pos + cs.rotMat.up * -gap; bs.vel = Vec(0, 0, 1); arena->ball->SetState(bs);
			Probe p = Drive(arena, car, 24, 1);
			grounded += p.grounded; both += p.touchGrounded; paid += p.paid;
			delete arena;
		}
	}
	std::printf("  wheels on ball in air: grounded ticks %d, grounded and touching %d, paid %.3f\n", grounded, both, paid);
	CHECK(grounded >= 1); // wheels on the ball do count as ground, so the wall-distance gate is needed
	CHECK_EQ(paid, 0.f);
}
