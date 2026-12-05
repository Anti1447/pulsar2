#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/KickoffOutcomeReward.h>
#include <RLGymCPP/Rewards/CommonRewards.h>

using namespace RLGC;
using namespace RewardTest;

// Re-audit of the two kickoff rewards at Pulsar3 timing (30 Hz), 2026-12-04: docs/reward_scenarios/KickoffRewards_2026-12-04.md.
// Values are raw (before the weight: Outcome 30 unwrapped, Race 60 ZeroSum 0.3).
namespace {
	constexpr float DT30 = 4.0f / 120.0f;

	GameState Frame(bool blueTouch, bool orangeTouch, Vec orangePos = Vec(0, 1000, 17), Vec ball = Vec(0, 0, 93), Vec ballVel = Vec(0, 0, 0)) {
		GameState gs; gs.deltaTime = DT30;
		Player b = MakePlayer(1, 0, Team::BLUE, Vec(0, -300, 17)); b.ballTouchedStep = blueTouch;
		Player o = MakePlayer(2, 1, Team::ORANGE, orangePos); o.ballTouchedStep = orangeTouch;
		gs.players = { b, o }; gs.ball.pos = ball; gs.ball.vel = ballVel;
		return gs;
	}
	GameState Spawn() { return Frame(false, false); }
	std::vector<float> Step(Reward& r, GameState gs) { r.PreStep(gs); return r.GetAllRewards(gs, false); }
}

TEST(Kickoff30Hz_race_window_45_pays_nothing_at_2_2_seconds) {
	KickoffRaceReward r; r.Reset(Spawn());
	for (int k = 1; k < 66; k++) Step(r, Frame(false, false));
	const auto out = Step(r, Frame(true, false));
	CHECK_NEAR(out[0], 0.f, 1e-6f);
}

TEST(Kickoff30Hz_race_contested_touch_at_step_30_pays_one_third_and_hangback_pays_nothing) {
	KickoffRaceReward r; r.Reset(Spawn());
	for (int k = 1; k < 30; k++) Step(r, Frame(false, false));
	CHECK_NEAR(Step(r, Frame(true, false))[0], 1.f / 3.f, 1e-4f);
	KickoffRaceReward h; h.Reset(Spawn());
	for (int k = 1; k < 30; k++) Step(h, Frame(false, false, Vec(0, 2000, 17)));
	CHECK_NEAR(Step(h, Frame(true, false, Vec(0, 2000, 17)))[0], 0.f, 1e-6f);
}

TEST(Kickoff30Hz_outcome_standoff_charges_both_once_at_3_5_seconds) {
	KickoffOutcomeReward r; r.Reset(Spawn());
	int paidAt = -1; float sum0 = 0, sum1 = 0;
	for (int k = 1; k <= 200; k++) {
		const auto out = Step(r, Frame(false, false));
		if (out[0] != 0 && paidAt < 0) paidAt = k;
		sum0 += out[0]; sum1 += out[1];
	}
	CHECK(paidAt >= 105 && paidAt <= 106);
	CHECK_NEAR(sum0, -0.6f, 1e-5f);
	CHECK_NEAR(sum1, -0.6f, 1e-5f);
}

// The free ride: one side goes while the other hangs back. Neither is paid, and the one who hung back is also spared the standoff charge.
TEST(Kickoff30Hz_outcome_uncontested_touch_spares_both_sides) {
	KickoffOutcomeReward r; r.Reset(Spawn());
	float sum0 = 0, sum1 = 0;
	for (int k = 1; k <= 200; k++) {
		const auto out = Step(r, Frame(k == 96, false, Vec(0, 2000, 17)));
		sum0 += out[0]; sum1 += out[1];
	}
	CHECK_NEAR(sum0, 0.f, 1e-6f);
	CHECK_NEAR(sum1, 0.f, 1e-6f);
}

TEST(Kickoff30Hz_outcome_contested_good_and_bad_results) {
	for (float side : { 1.f, -1.f }) {
		KickoffOutcomeReward r; r.Reset(Spawn());
		float sum0 = 0, sum1 = 0;
		for (int k = 1; k <= 200; k++) {
			const Vec ball(0, k > 72 ? 1250 * side : 0, 93), vel(0, k > 72 ? 1150 * side : 0, 0);
			const auto out = Step(r, Frame(k == 72, side < 0 && k == 100, Vec(0, 1000, 17), ball, vel));
			sum0 += out[0]; sum1 += out[1];
		}
		const float want = side > 0 ? 0.625f : -0.325f; // see the report, O4 / O5
		CHECK_NEAR(sum0, want, 1e-4f);
		CHECK_NEAR(sum1, -want, 1e-4f);
	}
}

// The 2026-12-04 Pulsar3 setting: gate off, so going alone is scored by the result. Ball still at the centre at resolve: possess 0.2 + first touch 0.15.
TEST(Kickoff30Hz_outcome_gate_off_scores_an_uncontested_touch) {
	KickoffOutcomeReward::Config cfg; cfg.contestDistUU = 1e9f;
	KickoffOutcomeReward r(cfg); r.Reset(Spawn());
	float sum0 = 0, sum1 = 0;
	for (int k = 1; k <= 200; k++) {
		const auto out = Step(r, Frame(k == 96, false, Vec(0, 4000, 17)));
		sum0 += out[0]; sum1 += out[1];
	}
	CHECK_NEAR(sum0, 0.35f, 1e-4f);
	CHECK_NEAR(sum1, -0.35f, 1e-4f);
}
