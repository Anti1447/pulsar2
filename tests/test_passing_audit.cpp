// Audit probes for PassingSetupReward and ReceivingPassReward (2026-12-09).
// Report: docs/reward_scenarios/PassingRewards_2026-12-09.md. Several checks PIN CURRENT FLAWED BEHAVIOR
// (marked FLAW): when a flaw is fixed, update the expected value here.
#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/PassingSetupRewards.h>

using namespace RLGC;
using namespace RewardTest;

namespace {
	constexpr float DT30 = 4.0f / 120.0f; // Pulsar3: tickSkip 4

	// car 1 = A (blue), car 2 = B (blue), car 3 = opponent
	GameState Base(Vec ballPos, Vec ballVel, Vec a, Vec b, Vec opp) {
		GameState gs;
		gs.deltaTime = DT30;
		gs.ball.pos = ballPos; gs.ball.vel = ballVel;
		gs.players = { MakePlayer(1, 0, Team::BLUE, a), MakePlayer(2, 1, Team::BLUE, b), MakePlayer(3, 2, Team::ORANGE, opp) };
		return gs;
	}
	void Touch(GameState& gs, int who) { for (int i = 0; i < 3; i++) gs.players[i].ballTouchedStep = (i == who); }
	float Step(ReceivingPassReward& r, GameState& gs, int who) { r.PreStep(gs); return r.GetReward(gs.players[who], gs, false); }

	const Vec A(0, -1000, 17), B(0, 500, 17), OPP_FAR(-3500, 4000, 17);
	const Vec BALL(0, -900, 100), TO_B(0, 1000, 0);

	float SetupPay(Vec ballPos, Vec ballVel, Vec mate, Vec opp) {
		auto path = BallPath(ballPos, ballVel);
		GameState gs = Base(ballPos, ballVel, Vec(ballPos.x, ballPos.y - 100, 17), mate, opp);
		gs.ballPred = &path; Touch(gs, 0);
		PassingSetupReward r; r.Reset(gs); r.PreStep(gs);
		return r.GetReward(gs.players[0], gs, false);
	}
	Vec Landing(Vec p, Vec v) { Vec l = BallPath(p, v)[180].pos; return Vec(l.x + 100, l.y, 17); }
	const Vec MATE_FAR(3500, -4500, 17);
}

// ---------- ReceivingPassReward ----------

TEST(Receiving_waiting_receiver_collects_capped_1_5_per_arm) {
	ReceivingPassReward r; GameState gs = Base(BALL, TO_B, A, B, OPP_FAR); r.Reset(gs);
	Touch(gs, 0);
	float total = Step(r, gs, 1);
	CHECK_NEAR(total, 0.68f, 1e-4f); // 0.5 + 0.6 * 0.3, for standing still
	Touch(gs, -1);
	for (int i = 0; i < 10; i++) total += Step(r, gs, 1);
	CHECK_NEAR(total, 1.5f, 1e-4f);
}

TEST(Receiving_FLAW_every_teammate_touch_resets_the_cap) {
	// Teammate keeps nudging the ball toward a stationary receiver: no catch ever happens.
	ReceivingPassReward r; GameState gs = Base(BALL, TO_B, A, B, OPP_FAR); r.Reset(gs);
	Touch(gs, 0);
	float total = 0; for (int i = 0; i < 30; i++) total += Step(r, gs, 1); // 1 s
	CHECK_NEAR(total, 30 * 0.68f, 1e-3f); // 20.4 per second for standing still
}

TEST(Receiving_catch_pays_and_opponent_touch_cancels) {
	{ ReceivingPassReward r; GameState gs = Base(BALL, TO_B, A, B, OPP_FAR); r.Reset(gs);
	  Touch(gs, 0); Step(r, gs, 1); Touch(gs, 1);
	  CHECK_NEAR(Step(r, gs, 1), 0.68f + 1.5f, 1e-4f); }
	{ ReceivingPassReward r; GameState gs = Base(BALL, TO_B, A, B, OPP_FAR); r.Reset(gs);
	  Touch(gs, 0); Step(r, gs, 1); Touch(gs, 2); Step(r, gs, 1); Touch(gs, 1);
	  CHECK_EQ(Step(r, gs, 1), 0.0f); }
}

TEST(Receiving_FLAW_blasting_it_at_own_goal_pays_the_conversion_bonus) {
	ReceivingPassReward r; GameState gs = Base(BALL, TO_B, A, B, OPP_FAR); r.Reset(gs);
	Touch(gs, 0); Step(r, gs, 1);
	gs.ball.vel = Vec(0, -1500, 0); Touch(gs, 1); // toward blue's own goal
	CHECK_NEAR(Step(r, gs, 1), 1.5f + 2.0f + 0.3f, 1e-4f);
}

TEST(Receiving_miss_penalty_only_when_far) {
	auto run = [](Vec ballLater) {
		ReceivingPassReward r; GameState gs = Base(BALL, TO_B, A, B, OPP_FAR); r.Reset(gs);
		Touch(gs, 0); Step(r, gs, 1); Touch(gs, -1);
		gs.ball.pos = ballLater; gs.ball.vel = Vec(0, 0, 0);
		float total = 0; for (int i = 0; i < 45; i++) total += Step(r, gs, 1);
		return total;
	};
	CHECK_NEAR(run(Vec(0, 3000, 100)), -0.3f, 1e-4f);
	CHECK_NEAR(run(Vec(0, 900, 100)), 0.0f, 1e-4f);
}

TEST(Receiving_no_teammate_pays_zero) {
	ReceivingPassReward r; GameState gs = Base(BALL, TO_B, A, B, OPP_FAR);
	gs.players.erase(gs.players.begin() + 1); r.Reset(gs);
	gs.players[0].ballTouchedStep = true;
	r.PreStep(gs);
	CHECK_EQ(r.GetReward(gs.players[0], gs, false), 0.0f);
}

// ---------- PassingSetupReward ----------

TEST(Setup_FLAW_airborne_touch_to_an_opponent_still_pays) {
	// Opponent sits on the landing spot, teammate is across the pitch.
	Vec p(0, -1000, 300), v(0, 800, 600); // stays up past the 2 s horizon
	CHECK_NEAR(SetupPay(p, v, MATE_FAR, Landing(p, v)), 1.5f, 1e-3f);
}

TEST(Setup_FLAW_rolling_ground_ball_counts_as_clean_lob) {
	Vec p(0, -1000, 92.75f), v(0, 900, 0);
	CHECK_NEAR(SetupPay(p, v, MATE_FAR, Landing(p, v)), 1.5f, 1e-3f);
}

TEST(Setup_FLAW_multi_bounce_ball_still_gets_the_one_bounce_bonus) {
	// hitGround is sticky in BallPredCache, so the bounce count can never exceed 1.
	Vec p(0, -1000, 150), v(0, 600, -700);
	CHECK_NEAR(SetupPay(p, v, MATE_FAR, Landing(p, v)), 0.8f, 1e-3f);
}

TEST(Setup_FLAW_ground_dribble_is_an_income_stream) {
	Vec p(0, -1000, 92.75f), v(0, 900, 0);
	auto path = BallPath(p, v);
	GameState gs = Base(p, v, Vec(0, -1100, 17), MATE_FAR, Landing(p, v));
	gs.ballPred = &path; Touch(gs, 0);
	PassingSetupReward r; r.Reset(gs);
	float total = 0; int paid = 0;
	for (int i = 0; i < 300; i++) { // 10 s of continuous touches at 30 Hz
		r.PreStep(gs); float x = r.GetReward(gs.players[0], gs, false);
		total += x; if (x > 0) paid++;
	}
	CHECK(paid >= 18 && paid <= 21); // once per 0.5 s cooldown
	CHECK(total > 27.0f);
}
