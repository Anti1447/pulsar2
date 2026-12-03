#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/ZeroSumReward.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

using namespace RLGC;
using namespace RewardTest;

// Audit probe of CarEnergyPotentialReward for the "bots flip for no reason when low on boost" report (2026-12-01).
// Question: what does a REAL dodge do to the potential, how does that compare with spending boost, and what does the
// 3v3 ZeroSum wrapper do with it. Engine runs use the real RocketSim car at Pulsar3 timing (tickSkip 4, 30 Hz),
// gamma 0.99846, boost scale 2.0, weight 35, team spirit 0.2.
// The numbers are printed (read them with ./GigaLearnTests); the CHECKs only pin the structure.

namespace {
	constexpr float GP3 = 0.99846f;        // PULSAR3_GAMMA
	constexpr float BOOST_SCALE = 2.0f;
	float g_scale = BOOST_SCALE;     // the tests below switch to the linear 1.5 curve for a moment (see Linear test); this resets on scope exit
	bool g_linear = false;
	struct CurveGuard { CurveGuard(float scale, bool linear) { g_scale = scale; g_linear = linear; } ~CurveGuard() { g_scale = BOOST_SCALE; g_linear = false; } };
	constexpr float WEIGHT = 35.f;
	constexpr float SPIRIT = 0.2f;
	constexpr float OWN3 = (1.f - SPIRIT) + SPIRIT / 3.f; // share of a car's own raw reward in 3v3

	void InitRS() {
		static bool done = false;
		if (done) return;
		for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
			if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
		done = true;
	}

	float PhiOf(const CarState& cs) {
		Player p = MakePlayer(1, 0, Team::BLUE, cs.pos); p.vel = cs.vel; p.boost = cs.boost;
		return CarEnergyPotentialReward::Phi(p, g_scale, g_linear);
	}
	float PhiAt(float speed, float boost, float z = 17.f) {
		Player p = MakePlayer(1, 0, Team::BLUE, Vec(0, 0, z)); p.vel = Vec(speed, 0, 0); p.boost = boost;
		return CarEnergyPotentialReward::Phi(p, g_scale, g_linear);
	}

	enum class Mode { COAST, THROTTLE, BOOST, FLIP_ONCE, FLIP_REPEAT };
	struct Run { std::vector<float> phi, speed, boost; int flips = 0; };

	Run Drive(Mode mode, float v0, float boost0, int steps) {
		InitRS();
		Arena* arena = Arena::Create(GameMode::SOCCAR);
		Car* car = arena->AddCar(Team::BLUE);
		CarState cs; cs.pos = Vec(0, -4700, 17); cs.vel = Vec(0, v0, 0); cs.rotMat = Angle(1.5708f, 0, 0).ToRotMat(); cs.boost = boost0;
		car->SetState(cs);
		BallState bs; bs.pos = Vec(3000, 4000, 93); arena->ball->SetState(bs);
		for (BoostPad* pad : arena->GetBoostPads()) { BoostPadState ps; ps.isActive = false; ps.cooldown = 1000.f; pad->SetState(ps); } // the centre small pad is on the run line
		Run r;
		auto snap = [&] { CarState s = car->GetState(); r.phi.push_back(PhiOf(s)); r.speed.push_back(s.vel.Length()); r.boost.push_back(s.boost); };
		snap();
		const bool flipMode = mode == Mode::FLIP_ONCE || mode == Mode::FLIP_REPEAT;
		int seq = 0, groundWait = 0; // seq: 0 idle, 1 jump pressed, 2 released, 3 dodge pressed, 4 airborne until landing
		for (int t = 0; t < steps; t++) {
			CarState s = car->GetState();
			CarControls c;
			c.throttle = mode == Mode::COAST ? 0.f : 1.f;
			c.boost = mode == Mode::BOOST;
			if (flipMode) {
				if (seq == 0 && s.isOnGround && ++groundWait >= 3 && (mode == Mode::FLIP_REPEAT || r.flips == 0)) { seq = 1; }
				if (seq == 1) { c.jump = true; seq = 2; }
				else if (seq == 2) { c.jump = false; seq = 3; }
				else if (seq == 3) { c.jump = true; c.pitch = -1.f; r.flips++; seq = 4; }
				else if (seq == 4) { if (s.isOnGround) { seq = 0; groundWait = 0; } }
			}
			car->controls = c;
			arena->Step(4);
			snap();
		}
		delete arena;
		return r;
	}

	// Discounted shaped return of the run = sum gamma^t (gamma * phi[t+1] - phi[t]) = gamma^T phi[T] - phi[0]
	float Ret(const Run& r) {
		double sum = 0, d = 1;
		for (size_t t = 0; t + 1 < r.phi.size(); t++) { sum += d * (GP3 * r.phi[t + 1] - r.phi[t]); d *= GP3; }
		return (float)sum;
	}
	float PeakStep(const Run& r) {
		float best = 0;
		for (size_t t = 0; t + 1 < r.phi.size(); t++) best = std::max(best, GP3 * r.phi[t + 1] - r.phi[t]);
		return best;
	}
	float W(float raw) { return raw * WEIGHT * OWN3; } // weighted reward units the car itself feels in 3v3
}

TEST(CarEnergyFlip_engine_a_forward_dodge_adds_energy_for_free_at_every_speed_below_supersonic) {
	std::printf("  flip with 0 boost (3 s): v0 | speed gain | peak step | own-weighted peak step | own-weighted advantage over plain throttle\n");
	for (float v0 : { 0.f, 500.f, 1000.f, 1400.f }) {
		Run thr = Drive(Mode::THROTTLE, v0, 0.f, 90), flip = Drive(Mode::FLIP_ONCE, v0, 0.f, 90);
		float maxSpeed = 0; for (float s : flip.speed) maxSpeed = std::max(maxSpeed, s);
		float gain = maxSpeed - thr.speed.back();
		float adv = Ret(flip) - Ret(thr); // = gamma^T (phiT_flip - phiT_thr)
		std::printf("    %5.0f | flip peak %.0f vs throttle end %.0f | %.4f | %.2f | %.2f\n", v0, maxSpeed, thr.speed.back(), PeakStep(flip), W(PeakStep(flip)), W(adv));
		CHECK_EQ(flip.flips, 1);
	}
	Run thr = Drive(Mode::THROTTLE, 1000.f, 0.f, 90), flip = Drive(Mode::FLIP_ONCE, 1000.f, 0.f, 90);
	CHECK(Ret(flip) > Ret(thr)); // a flip beats driving on at 1000 uu/s for the same 3 s: the potential pays it
}

TEST(CarEnergyFlip_the_potential_prices_the_last_boost_points_far_above_mid_tank) {
	// Boost per point, in weighted reward units (x35), scale 2.0: slope of the sqrt curve is steepest near empty.
	float c01 = (PhiAt(0, 1) - PhiAt(0, 0)) * WEIGHT, c1020 = (PhiAt(0, 11) - PhiAt(0, 10)) * WEIGHT, c5051 = (PhiAt(0, 51) - PhiAt(0, 50)) * WEIGHT, c99 = (PhiAt(0, 100) - PhiAt(0, 99)) * WEIGHT;
	std::printf("  one boost point costs (weighted, before the 3v3 own share): 0->1 %.2f | 10->11 %.2f | 50->51 %.2f | 99->100 %.2f\n", c01, c1020, c5051, c99);
	CHECK(c01 > 3.f * c5051);
	CHECK(c5051 > c99);
	// Using 10 boost (0.3 s of boosting, about +300 uu/s from 1000) when low, against what the speed pays
	float spend = (PhiAt(1000, 10) - PhiAt(1000, 0)) * WEIGHT;           // fuel left in the tank: 10 -> 0 loses this
	float speedGain = (PhiAt(1300, 0) - PhiAt(1000, 0)) * WEIGHT;
	std::printf("  spending the last 10 boost for +300 uu/s from 1000: fuel %.2f vs speed %.2f (weighted)\n", spend, speedGain);
	CHECK(spend > speedGain); // boosting when low is a net loss in the potential; a flip is not
}

TEST(CarEnergyFlip_engine_boost_versus_flip_when_low) {
	std::printf("  3 s from 1000 uu/s: end energy (phi) | own-weighted shaped return\n");
	for (float b0 : { 0.f, 10.f, 30.f, 100.f }) {
		Run thr = Drive(Mode::THROTTLE, 1000.f, b0, 90), bst = Drive(Mode::BOOST, 1000.f, b0, 90), flip = Drive(Mode::FLIP_ONCE, 1000.f, b0, 90);
		std::printf("    boost %3.0f: throttle %.3f %.2f | boost-all-the-way %.3f %.2f | one flip %.3f %.2f\n", b0,
			thr.phi.back(), W(Ret(thr)), bst.phi.back(), W(Ret(bst)), flip.phi.back(), W(Ret(flip)));
		if (b0 == 0.f) CHECK_NEAR(Ret(bst), Ret(thr), 1e-4f); // nothing to boost with
	}
	Run thr = Drive(Mode::THROTTLE, 1000.f, 10.f, 90), bst = Drive(Mode::BOOST, 1000.f, 10.f, 90), flip = Drive(Mode::FLIP_ONCE, 1000.f, 10.f, 90);
	CHECK(Ret(flip) > Ret(bst)); // low on boost, the flip is the better move in the potential
	(void)thr;
}

TEST(CarEnergyFlip_engine_flipping_at_every_landing_income_rate) {
	Run thr = Drive(Mode::THROTTLE, 1000.f, 0.f, 180), rep = Drive(Mode::FLIP_REPEAT, 1000.f, 0.f, 180);
	float avgThr = 0, avgRep = 0; for (float s : thr.speed) avgThr += s / thr.speed.size(); for (float s : rep.speed) avgRep += s / rep.speed.size();
	float adv = Ret(rep) - Ret(thr);
	std::printf("  6 s from 1000 uu/s, 0 boost: %d flips, mean speed %.0f vs %.0f plain, own-weighted advantage %.2f (%.2f per second)\n", rep.flips, avgRep, avgThr, W(adv), W(adv) / 6.f);
	CHECK(rep.flips >= 2);
	CHECK(avgRep > avgThr);
}

// 3v3 wiring at team spirit 0.2 (this term, since 23.3B): blue car 0 gains raw +0.2, nobody else changes.
//   own 0.8*0.2 + 0.2*(0.2/3) = 0.17333; each teammate 0.2*(0.2/3) = 0.01333; each orange car -0.2/3 = -0.06667
TEST(CarEnergyFlip_zero_sum_3v3_externalities_at_team_spirit_0p2) {
	GameState a, b; a.deltaTime = b.deltaTime = STEP_DT;
	for (GameState* g : { &a, &b })
		for (int i = 0; i < 6; i++) {
			Player p = MakePlayer(1 + i, i, i < 3 ? Team::BLUE : Team::ORANGE, Vec(0, i < 3 ? -2000.f : 2000.f, 17));
			p.vel = Vec(0, 0, 0); p.boost = 50;
			if (g == &b && i == 0) p.vel = Vec(0, 1150.f, 0); // +0.25 of KE
			g->players.push_back(p);
		}
	b.prev = &a; for (int i = 0; i < 6; i++) b.players[i].prev = &a.players[i];
	Reward* zs = new ZeroSumReward(new CarEnergyPotentialReward(1.0f, BOOST_SCALE), SPIRIT);
	zs->Reset(a); zs->PreStep(b);
	auto out = zs->GetAllRewards(b, false);
	delete zs;
	CHECK_NEAR(out[0], 0.8f * 0.25f + 0.2f * 0.25f / 3.f, 1e-4f);
	CHECK_NEAR(out[1], 0.2f * 0.25f / 3.f, 1e-4f);
	CHECK_NEAR(out[3], -0.25f / 3.f, 1e-4f);
	float sum = 0; for (float v : out) sum += v;
	CHECK_NEAR(sum, 0.f, 1e-5f);
	std::printf("  raw +0.25: own %.4f, teammate %.4f each, orange %.4f each (sum %.5f)\n", out[0], out[1], out[3], sum);
}

// The fix chosen after the audit (user-directed 2026-12-02): linear stored-boost energy at scale 1.5 (boost/100 x 1.5).
TEST(CarEnergyFlip_linear_curve_prices_every_boost_point_the_same_and_makes_boosting_break_even) {
	CurveGuard guard(1.5f, true);
	float c01 = (PhiAt(0, 1) - PhiAt(0, 0)) * WEIGHT, c5051 = (PhiAt(0, 51) - PhiAt(0, 50)) * WEIGHT, c99 = (PhiAt(0, 100) - PhiAt(0, 99)) * WEIGHT;
	std::printf("  linear 1.5: one boost point costs (weighted): 0->1 %.3f | 50->51 %.3f | 99->100 %.3f\n", c01, c5051, c99);
	CHECK_NEAR(c01, 0.525f, 1e-3f); CHECK_NEAR(c5051, 0.525f, 1e-3f); CHECK_NEAR(c99, 0.525f, 1e-3f);
	CHECK_NEAR(PhiAt(0, 100), 1.5f, 1e-5f); CHECK_NEAR(PhiAt(0, 50), 0.75f, 1e-5f); CHECK_NEAR(PhiAt(0, 0), 0.f, 1e-6f);
	float spend = (PhiAt(1000, 10) - PhiAt(1000, 0)) * WEIGHT, speedGain = (PhiAt(1300, 0) - PhiAt(1000, 0)) * WEIGHT;
	std::printf("  spending the last 10 boost for +300 uu/s from 1000: fuel %.2f vs speed %.2f (net %.2f weighted, was -13.3)\n", spend, speedGain, speedGain - spend);
	CHECK(fabsf(speedGain - spend) < 1.5f);
	// a big pad from empty and a small pad from empty (weighted, before the 3v3 share)
	std::printf("  pad from empty: big %.1f (was 70.0), small 12 boost %.1f (was 20.2)\n", (PhiAt(0, 100) - PhiAt(0, 0)) * WEIGHT, (PhiAt(0, 12) - PhiAt(0, 0)) * WEIGHT);
	for (float b0 : { 0.f, 10.f, 30.f, 100.f }) {
		Run thr = Drive(Mode::THROTTLE, 1000.f, b0, 90), bst = Drive(Mode::BOOST, 1000.f, b0, 90), flip = Drive(Mode::FLIP_ONCE, 1000.f, b0, 90);
		std::printf("    boost %3.0f: throttle %.2f | boost-all-the-way %.2f | one flip %.2f (own-weighted shaped return)\n", b0, W(Ret(thr)), W(Ret(bst)), W(Ret(flip)));
	}
	// exact PBRS still: the discounted sum along a real run equals gamma^T phi_T - phi_0
	Run r = Drive(Mode::BOOST, 1000.f, 50.f, 60);
	double sum = 0, d = 1; for (size_t t = 0; t + 1 < r.phi.size(); t++) { sum += d * (GP3 * r.phi[t + 1] - r.phi[t]); d *= GP3; }
	CHECK_NEAR((float)sum, (float)(d * r.phi.back() - r.phi.front()), 1e-4f);
}
