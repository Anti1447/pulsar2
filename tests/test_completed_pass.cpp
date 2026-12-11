// CompletedPassReward: pays only a pass that reached an eligible teammate.
#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/CompletedPassReward.h>

using namespace RLGC;
using namespace RewardTest;

namespace {
	constexpr float DT30 = 4.0f / 120.0f;

	struct Game {
		GameState gs;
		CompletedPassReward r;
		float total[4] = {};
		// 0 = A (blue), 1 = B (blue), 2 = C (blue), 3 = opponent
		Game() {
			gs.deltaTime = DT30;
			gs.players = { MakePlayer(1, 0, Team::BLUE, Vec(0, -1100, 17)), MakePlayer(2, 1, Team::BLUE, Vec(0, 500, 17)),
			               MakePlayer(3, 2, Team::BLUE, Vec(3000, -4000, 17)), MakePlayer(4, 3, Team::ORANGE, Vec(-3000, 3000, 17)) };
			r.Reset(gs);
			r.TakeCompletions();
		}
		void Step(int toucher, Vec ball, Vec vel = Vec(0, 1200, 0), int toucher2 = -1) {
			gs.ball.pos = ball; gs.ball.vel = vel;
			for (int i = 0; i < 4; i++) gs.players[i].ballTouchedStep = (i == toucher || i == toucher2);
			r.PreStep(gs);
			for (int i = 0; i < 4; i++) total[i] += r.GetReward(gs.players[i], gs, false);
		}
		void Idle(int steps) { for (int i = 0; i < steps; i++) Step(-1, gs.ball.pos); }
		float Sum() const { return total[0] + total[1] + total[2] + total[3]; }
	};

	const Vec REL(0, -1000, 100), REC(0, 400, 100);
	// goalward progress from REL to REC is 1400 uu (both on the centre line, z equal)
	float ExpectedForward() {
		Vec g = CommonValues::ORANGE_GOAL_CENTER;
		return 1.f + ((g - REL).Length() - (g - REC).Length()) / 3000.f;
	}
}

TEST(CompletedPass_pays_passer_and_receiver_once) {
	Game g; g.Step(0, REL); g.Idle(20); g.Step(1, REC);
	CHECK_NEAR(g.total[0], ExpectedForward(), 1e-4f);
	CHECK_NEAR(g.total[1], ExpectedForward(), 1e-4f);
	CHECK_EQ(g.total[2], 0.f);
	CHECK_EQ(g.total[3], 0.f);
	CHECK_EQ(g.r.TakeCompletions(), 1);
	float after = g.Sum(); g.Step(1, REC); g.Idle(30);
	CHECK_EQ(g.Sum(), after);
}

TEST(CompletedPass_back_pass_pays_base_only) {
	Game g; g.gs.players[1].pos = Vec(0, -2500, 17);
	g.Step(0, REL, Vec(0, -1200, 0)); g.Idle(20); g.Step(1, Vec(0, -2400, 100));
	CHECK_NEAR(g.total[0], 1.f, 1e-4f);
	CHECK_NEAR(g.total[1], 1.f, 1e-4f);
}

TEST(CompletedPass_never_pays_without_arrival) {
	{ Game g; g.Step(0, REL); g.Idle(100); CHECK_EQ(g.Sum(), 0.f); }                       // nobody gets it
	{ Game g; g.Step(0, REL); g.Step(3, Vec(0, -200, 100)); g.Step(1, REC); CHECK_EQ(g.Sum(), 0.f); } // intercepted
	{ Game g; g.Step(0, REL); g.Idle(80); g.Step(1, REC); CHECK_EQ(g.Sum(), 0.f); }        // 2.7 s: too late
	{ Game g; g.Step(0, REL); g.Step(1, Vec(0, -300, 100)); CHECK_EQ(g.Sum(), 0.f); }      // 700 uu: too short
	{ Game g; g.Step(0, REL, Vec(0, 300, 0)); g.Step(1, REC); CHECK_EQ(g.Sum(), 0.f); }    // slow release
}

TEST(CompletedPass_travel_and_spacing_boundaries) {
	{ Game g; g.Step(0, REL); g.Step(1, REL + Vec(0, 799, 0)); CHECK_EQ(g.Sum(), 0.f); }
	{ Game g; g.Step(0, REL); g.Step(1, REL + Vec(0, 801, 0)); CHECK(g.Sum() > 0.f); }
	{ Game g; g.gs.players[1].pos = Vec(0, -1000 + 700, 100); g.Step(0, REL); g.Step(1, REC); CHECK_EQ(g.Sum(), 0.f); }
}

TEST(CompletedPass_carry_and_escort_do_not_pay) {
	// A carries the ball a long way, touching every step; B is far at first, then takes it right off A's nose.
	Game g;
	for (int i = 0; i < 90; i++) g.Step(0, REL + Vec(0, 40.f * i, 0));
	CHECK_EQ(g.Sum(), 0.f);
	g.gs.players[1].pos = REL + Vec(0, 40.f * 89 + 100, 17);
	g.Step(0, REL + Vec(0, 40.f * 89, 0));          // B is within 800 uu at this release
	g.Step(1, REL + Vec(0, 40.f * 89 + 100, 0));
	CHECK_EQ(g.Sum(), 0.f);
}

TEST(CompletedPass_double_commit_and_contest_do_not_pay) {
	{ Game g; g.Step(0, REL); g.Step(1, REC, Vec(0, 1200, 0), 0); CHECK_EQ(g.Sum(), 0.f); }
	{ Game g; g.Step(0, REL); g.Step(1, REC, Vec(0, 1200, 0), 3); CHECK_EQ(g.Sum(), 0.f); }
}

TEST(CompletedPass_ping_pong_is_capped_by_team_cooldown) {
	// Perfect exchange every 1 s for 12 s (12 receptions); the 3 s cooldown allows at most 4-5.
	Game g;
	for (int k = 0; k < 13; k++) {
		bool aTurn = (k % 2 == 0);
		g.gs.players[0].pos = Vec(0, aTurn ? -1000.f : -1500.f, 17);
		g.gs.players[1].pos = Vec(0, aTurn ? 900.f : 500.f, 17);
		g.Step(aTurn ? 0 : 1, aTurn ? REL : REC, Vec(0, aTurn ? 1500.f : -1500.f, 0));
		g.Idle(29);
	}
	int n = g.r.TakeCompletions();
	CHECK(n >= 3 && n <= 5);
}

TEST(CompletedPass_reset_forgets_the_pending_pass) {
	Game g; g.Step(0, REL); g.r.Reset(g.gs); g.Step(1, REC);
	CHECK_EQ(g.Sum(), 0.f);
}

TEST(CompletedPass_1v1_never_pays) {
	Game g; g.gs.players = { g.gs.players[0], g.gs.players[3] };
	g.gs.players[0].ballTouchedStep = true; g.gs.ball.pos = REL; g.gs.ball.vel = Vec(0, 1200, 0);
	g.r.PreStep(g.gs); CHECK_EQ(g.r.GetReward(g.gs.players[0], g.gs, false), 0.f);
	g.gs.ball.pos = REC; g.r.PreStep(g.gs); CHECK_EQ(g.r.GetReward(g.gs.players[0], g.gs, false), 0.f);
}
