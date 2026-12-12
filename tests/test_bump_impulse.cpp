#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/Events/BumpImpulseReward.h>
#include <RLGymCPP/Rewards/ZeroSumReward.h>

#include <cmath>

using namespace RLGC;
using namespace RewardTest;

// BumpImpulseReward (docs/reward_scenarios/BumpImpulseReward_2026-12-11.md). Fixtures at the Pulsar3 step: 30 Hz, dt = 4/120.

namespace {
	constexpr float DT = 4.f / 120.f;
	using B = BumpImpulseReward;

	struct Frame {
		Vec bumperPos{ 0, 0, 17 }, victimPos{ 100, 0, 17 };
		Vec victimVel{ 0, 0, 0 };
		bool victimGround = true;
		bool bump = false, demo = false, teamBump = false;
		int victim2 = 0;       // 1 = add a second enemy (carId 3) that is also flagged bumped
	};

	std::vector<GameState> Build(const std::vector<Frame>& fr) {
		std::vector<GameState> st; st.reserve(fr.size());
		for (auto& f : fr) {
			GameState gs; gs.deltaTime = DT;
			gs.players.push_back(MakePlayer(1, 0, Team::BLUE, f.bumperPos));
			gs.players.push_back(MakePlayer(2, 1, Team::ORANGE, f.victimPos));
			gs.players[1].vel = f.victimVel; gs.players[1].isOnGround = f.victimGround;
			gs.players[0].eventState.bump = f.bump && !f.teamBump; gs.players[0].eventState.demo = f.demo;
			gs.players[0].eventState.teamBump = f.teamBump;
			gs.players[1].eventState.bumped = f.bump && !f.teamBump; gs.players[1].eventState.demoed = f.demo;
			st.push_back(gs);
		}
		for (size_t i = 1; i < st.size(); i++) {
			st[i].prev = &st[i - 1];
			for (size_t k = 0; k < st[i].players.size(); k++) st[i].players[k].prev = &st[i - 1].players[k];
		}
		return st;
	}

	// two frames: idle, then the hit frame. The victim's velocity before the hit is vBefore, after is vAfter.
	float OneHit(Vec vBefore, Vec vAfter, bool groundBefore, bool groundAfter, float zBefore = 17.f, bool demo = false) {
		std::vector<Frame> fr(2);
		fr[0].victimVel = vBefore; fr[0].victimGround = groundBefore; fr[0].victimPos.z = zBefore;
		fr[1].victimVel = vAfter; fr[1].victimGround = groundAfter; fr[1].victimPos.z = zBefore; fr[1].bump = true; fr[1].demo = demo;
		auto st = Build(fr);
		B r; r.Reset(st[0]);
		r.PreStep(st[0]); r.GetReward(st[0].players[0], st[0], false);
		r.PreStep(st[1]);
		return r.GetReward(st[1].players[0], st[1], false);
	}
}

// Easy: a hard ground hit pays; a brush pays nothing. impulse = 1800 - 1700 x dt (56.7) = 1743.3, value = (1743.3 - 1100) / 1500 = 0.4289
TEST(BumpImpulse_ground_hit_pays_the_scaled_impulse) {
	CHECK_NEAR(OneHit({ 0, 0, 0 }, { 1800, 0, 0 }, true, true), 0.4289f, 0.002f);
}
TEST(BumpImpulse_full_and_over_full_pay_exactly_one_on_the_ground) {
	CHECK_NEAR(OneHit({ 0, 0, 0 }, { 3000, 0, 0 }, true, true), 1.0f, 1e-5f);
	CHECK_NEAR(OneHit({ 0, 0, 0 }, { 0, 6000, 0 }, true, true), 1.0f, 1e-5f);
}
TEST(BumpImpulse_a_brush_or_the_free_acceleration_alone_pays_nothing) {
	CHECK_NEAR(OneHit({ 0, 0, 0 }, { 1100, 0, 0 }, true, true), 0.f, 1e-6f);   // 1100 - 56.7 = 1043 < 1100
	CHECK_NEAR(OneHit({ 0, 0, 0 }, { 50, 0, 0 }, true, true), 0.f, 1e-6f);    // throttle alone
}

// Boundary at the real constants (0.9x / 1.1x of MIN_IMPULSE 150, before the 56.7 allowance)
TEST(BumpImpulse_min_impulse_boundary) {
	const float allow = B::FREE_ACCEL * DT;
	CHECK_NEAR(OneHit({ 0, 0, 0 }, { allow + 0.9f * B::MIN_IMPULSE, 0, 0 }, true, true), 0.f, 1e-6f);
	CHECK(OneHit({ 0, 0, 0 }, { allow + 1.1f * B::MIN_IMPULSE, 0, 0 }, true, true) > 0.f);
}

// The user's second ask: a recovering opponent that is not on the ground yet. Same hit, victim airborne and low: exactly x2 (counterfactual pair).
TEST(BumpImpulse_airborne_low_victim_pays_double_the_same_hit) {
	const float ground = OneHit({ 0, 0, 0 }, { 1800, 0, 0 }, true, true);
	const float air = OneHit({ 0, 0, 0 }, { 1800, 0, -650 * DT }, false, false, 300.f);   // gravity-only fall in z, hit adds 1800 horizontal
	CHECK_NEAR(air, 2.f * ground, 0.002f);
}
// An airborne victim high up is an air challenge, not a trip: no bonus.
TEST(BumpImpulse_airborne_high_victim_has_no_bonus) {
	const float ground = OneHit({ 0, 0, 0 }, { 1800, 0, 0 }, true, true);
	const float high = OneHit({ 0, 0, 0 }, { 1800, 0, -650 * DT }, false, false, B::AIR_Z_MAX * 1.1f);
	CHECK_NEAR(high, ground, 0.002f);
	const float edge = OneHit({ 0, 0, 0 }, { 1800, 0, -650 * DT }, false, false, B::AIR_Z_MAX * 0.9f);
	CHECK_NEAR(edge, 2.f * ground, 0.002f);
}

// Confounds the victim brings by itself must not pay the bumper:
TEST(BumpImpulse_gravity_alone_on_an_airborne_victim_is_not_an_impulse) {
	CHECK_NEAR(OneHit({ 0, 0, 0 }, { 0, 0, -650 * DT }, false, false, 300.f), 0.f, 1e-6f);
}
TEST(BumpImpulse_a_landing_on_the_hit_step_adds_no_vertical_impulse) {
	// victim falling at -1200 uu/s lands (vz -> 0) on the same step as a clean brush: vertical stop ignored, nothing paid
	CHECK_NEAR(OneHit({ 0, 0, -1200 }, { 60, 0, 0 }, false, true, 300.f), 0.f, 1e-6f);
}
TEST(BumpImpulse_vertical_knock_counts_only_while_airborne) {
	// victim airborne both frames, knocked up by 1800 on top of gravity: counted as impulse (1800 - 56.7), then x2 (low)
	const float p = OneHit({ 0, 0, 0 }, { 0, 0, 1800 - 650 * DT }, false, false, 300.f);
	CHECK_NEAR(p, 2.f * ((1800.f - B::FREE_ACCEL * DT - B::MIN_IMPULSE) / (B::FULL_IMPULSE - B::MIN_IMPULSE)), 0.01f);
}

// Wrong kind of hit pays nothing: demos (already paid by DemoReward) and teammate hits.
TEST(BumpImpulse_demo_step_pays_nothing) {
	CHECK_NEAR(OneHit({ 0, 0, 0 }, { 3000, 0, 0 }, true, true, 17.f, true), 0.f, 1e-6f);
}
TEST(BumpImpulse_teammate_hit_pays_nothing) {
	std::vector<Frame> fr(2);
	fr[1].victimVel = { 3000, 0, 0 }; fr[1].bump = true; fr[1].teamBump = true;
	auto st = Build(fr);
	B r; r.Reset(st[0]); r.PreStep(st[0]); r.PreStep(st[1]);
	CHECK_NEAR(r.GetReward(st[1].players[0], st[1], false), 0.f, 1e-6f);
}
TEST(BumpImpulse_the_victim_and_a_bystander_without_the_flag_get_nothing) {
	std::vector<Frame> fr(2);
	fr[1].victimVel = { 3000, 0, 0 }; fr[1].bump = true;
	auto st = Build(fr);
	B r; r.Reset(st[0]); r.PreStep(st[0]); r.PreStep(st[1]);
	CHECK_NEAR(r.GetReward(st[1].players[1], st[1], false), 0.f, 1e-6f);   // the victim is not the bumper
}

// State: the per-pair cooldown. Hit at t=0 pays; again at +1 s pays 0 and does NOT restart the clock; +3.1 s after the FIRST pays again.
TEST(BumpImpulse_pair_cooldown_blocks_repeats_and_is_not_extended_by_the_blocked_hit) {
	const int N = 130;  // 4.33 s at 30 Hz
	std::vector<Frame> fr(N);
	auto hit = [&](int i) { fr[i].victimVel = { 3000, 0, 0 }; fr[i].bump = true; };
	hit(1);              // t = 1 step
	hit(1 + 30);         // +1.0 s: blocked
	hit(1 + 60);         // +2.0 s: blocked
	hit(1 + 94);         // +3.1 s after the first: pays again (3.1 > 3.0)
	auto st = Build(fr);
	B r; r.Reset(st[0]);
	std::vector<float> pay(N, 0.f);
	for (int i = 0; i < N; i++) { r.PreStep(st[i]); pay[i] = r.GetReward(st[i].players[0], st[i], false); }
	CHECK(pay[1] > 0.9f);
	CHECK_NEAR(pay[31], 0.f, 1e-6f);
	CHECK_NEAR(pay[61], 0.f, 1e-6f);
	CHECK(pay[95] > 0.9f);
}
TEST(BumpImpulse_reset_clears_the_cooldown) {
	std::vector<Frame> fr(3);
	fr[1].victimVel = { 3000, 0, 0 }; fr[1].bump = true; fr[2].victimVel = { 6000, 0, 0 }; fr[2].bump = true;
	auto st = Build(fr);
	B r; r.Reset(st[0]); r.PreStep(st[1]);
	CHECK(r.GetReward(st[1].players[0], st[1], false) > 0.9f);
	r.Reset(st[0]); r.PreStep(st[2]);
	CHECK(r.GetReward(st[2].players[0], st[2], false) > 0.9f);
}

// Zero-sum wrapper (1v1): the bumper's gain is the victim's loss, so it nets zero (mirror self-play cannot farm it).
TEST(BumpImpulse_zero_sum_wrapped_nets_zero_in_1v1) {
	std::vector<Frame> fr(2);
	fr[1].victimVel = { 1800, 0, 0 }; fr[1].bump = true;
	auto st = Build(fr);
	ZeroSumReward zsObj(new B(), 0.3f);
	Reward& zs = zsObj;
	zs.Reset(st[0]); zs.PreStep(st[0]); zs.GetAllRewards(st[0], false); zs.PreStep(st[1]);
	auto r = zs.GetAllRewards(st[1], false);
	CHECK(r[0] > 0.3f);
	CHECK_NEAR(r[0] + r[1], 0.f, 1e-6f);
}

// FARM PROBE: the theoretical ceiling. A perfect full-impulse airborne-low hit on one victim every cooldown, for 60 s, at the weights under
// consideration. Real play cannot reach it (victim must be airborne and low every 3 s, hit at >= 1000 uu/s); it bounds the exploit.
TEST(BumpImpulse_farm_ceiling_per_minute_is_bounded_by_the_pair_cooldown) {
	const float perHitMax = B::AIR_MULT;                         // 2.0 raw
	const float hitsPerMin = 60.f / B::PAIR_COOLDOWN_S;          // 20
	for (float w : { 5.f, 10.f }) {
		const float ceiling = w * perHitMax * hitsPerMin;
		std::printf("  ceiling at w=%g: %.0f per minute (%.0f%% of a goal per minute)\n", w, ceiling, 100.f * ceiling / 150.f);
		CHECK(ceiling <= 40.f * w);
	}
	CHECK(B::PAIR_COOLDOWN_S >= 3.0f);
}
