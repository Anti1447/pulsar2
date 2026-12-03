#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Framework.h>
#include <RLGymCPP/EnvSet/EnvSet.h>
#include <RLGymCPP/Lab/LabEnv.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/TeammateSpacingPenalty.h>
#include <RLGymCPP/Rewards/Events/TeammateBumpPenalty.h>

#include <vector>

using namespace RLGC;
using namespace RewardTest;

// TeammateSpacingPenalty (re-added 2026-12-01 at the old values: 1000 uu in 2v2, 1500 uu in 3v3, weight 3 x stepScale) and the new
// TeammateBumpPenalty (-1 on the step a car bumps a teammate, weight 10). Hand values:
//   spacing p = 1 - d/T per living teammate, result = -min(sum p, 1); 0 in 1v1, when demoed, and at kickoff (ball near centre, slow).
//   2v2 T = 1000: d 500 -> -0.5, d 1000 -> 0.   3v3 T = 1500: d 750 -> -0.5, two mates at 500 -> p 0.667 each -> clamp -1.

namespace {
	GameState Roster(int blue, int orange, Vec ball = Vec(0, 3000, 93)) {
		GameState g; g.deltaTime = STEP_DT; g.ball.pos = ball; g.ball.vel = Vec(500, 0, 0);
		for (int i = 0; i < blue; i++) g.players.push_back(MakePlayer(1 + i, i, Team::BLUE, Vec(-4000.f + 3000.f * i, -2000, 17)));
		for (int i = 0; i < orange; i++) g.players.push_back(MakePlayer(100 + i, blue + i, Team::ORANGE, Vec(4000, 2000.f + 100.f * i, 17)));
		return g;
	}
	float Spacing(const GameState& g, int who = 0) { TeammateSpacingPenalty r; return r.GetReward(g.players[who], g, false); }
}

TEST(TeammateSpacing_1v1_has_no_teammates) {
	GameState g = Roster(1, 1);
	CHECK_EQ(Spacing(g), 0.f);
}

TEST(TeammateSpacing_2v2_scales_with_distance_and_stops_at_the_threshold) {
	GameState g = Roster(2, 2);
	g.players[0].pos = Vec(0, 0, 17);
	g.players[1].pos = Vec(500, 0, 17);   CHECK_NEAR(Spacing(g), -0.5f, 1e-5f);
	g.players[1].pos = Vec(900, 0, 17);   CHECK_NEAR(Spacing(g), -0.1f, 1e-5f);
	g.players[1].pos = Vec(1000, 0, 17);  CHECK_EQ(Spacing(g), 0.f);
	g.players[1].pos = Vec(1100, 0, 17);  CHECK_EQ(Spacing(g), 0.f);
	g.players[1].pos = Vec(0, 0, 17);     CHECK_NEAR(Spacing(g), -1.f, 1e-5f);  // overlapping
}

TEST(TeammateSpacing_3v3_uses_1500_and_clamps_the_sum_at_minus_one) {
	GameState g = Roster(3, 3);
	g.players[0].pos = Vec(0, 0, 17);
	g.players[1].pos = Vec(750, 0, 17);  g.players[2].pos = Vec(4000, 0, 17);   CHECK_NEAR(Spacing(g), -0.5f, 1e-5f);
	g.players[1].pos = Vec(500, 0, 17);  g.players[2].pos = Vec(0, 500, 17);    CHECK_NEAR(Spacing(g), -1.f, 1e-5f);   // 0.667 + 0.667 clamps
	g.players[1].pos = Vec(1400, 0, 17); g.players[2].pos = Vec(0, 1400, 17);   CHECK_NEAR(Spacing(g), -2.f * (1.f - 1400.f / 1500.f), 1e-5f);
}

TEST(TeammateSpacing_gates_demo_kickoff_and_enemies) {
	GameState g = Roster(2, 2);
	g.players[0].pos = Vec(0, 0, 17); g.players[1].pos = Vec(300, 0, 17);
	CHECK(Spacing(g) < 0.f);
	g.players[1].isDemoed = true;  CHECK_EQ(Spacing(g), 0.f);   // a demoed teammate is skipped
	g.players[1].isDemoed = false; g.players[0].isDemoed = true; CHECK_EQ(Spacing(g), 0.f); // and a demoed car pays nothing
	g.players[0].isDemoed = false;
	g.ball.pos = Vec(0, 0, 93); g.ball.vel = Vec(0, 0, 0);       CHECK_EQ(Spacing(g), 0.f);   // kickoff spawns are not a choice
	g.ball.pos = Vec(0, 3000, 93); g.ball.vel = Vec(0, 0, 0);    CHECK(Spacing(g) < 0.f);     // the gate needs the ball near the centre
	g = Roster(2, 2); g.players[0].pos = Vec(0, 0, 17); g.players[1].pos = Vec(5000, 0, 17); g.players[2].pos = Vec(100, 0, 17); // an enemy next to car 0
	CHECK_EQ(Spacing(g), 0.f);
}

TEST(TeammateSpacing_is_never_positive_and_costs_at_most_weight_per_step) {
	float worst = 0, best = -1;
	GameState g = Roster(3, 3);
	for (int a = 0; a < 40; a++)
		for (int b = 0; b < 40; b++) {
			g.players[0].pos = Vec(0, 0, 17);
			g.players[1].pos = Vec(80.f * a, 0, 17); g.players[2].pos = Vec(0, 90.f * b, 17);
			float v = Spacing(g); worst = std::min(worst, v); best = std::max(best, v);
		}
	CHECK(best <= 0.f);
	CHECK(worst >= -1.f);
	std::printf("  spacing range over a 40x40 grid: %.3f .. %.3f; weighted at 3 x 0.5: worst %.2f per step\n", worst, best, worst * 3.f * 0.5f);
}

TEST(TeammateBump_reward_pays_the_bumper_only_and_ignores_enemy_hits) {
	GameState g = Roster(2, 2);
	TeammateBumpPenalty impl; Reward& r = impl; // the event reward's GetReward is private on the concrete class
	CHECK_EQ(r.GetReward(g.players[0], g, false), 0.f);
	g.players[0].eventState.teamBump = true;   g.players[1].eventState.teamBumped = true;
	CHECK_EQ(r.GetReward(g.players[0], g, false), -1.f);   // the bumper
	CHECK_EQ(r.GetReward(g.players[1], g, false), 0.f);    // the victim pays nothing
	g = Roster(2, 2);
	g.players[0].eventState.bump = true; g.players[2].eventState.bumped = true;   // an enemy hit
	CHECK_EQ(r.GetReward(g.players[0], g, false), 0.f);
	g = Roster(1, 1);
	CHECK_EQ(r.GetReward(g.players[0], g, false), 0.f);    // 1v1: no teammate flag can be set
}

// REAL EnvSet: a teammate hit must set teamBump on the bumper and teamBumped on the victim, in that arena only, and nothing else.
TEST(TeammateBump_envset_routes_a_teammate_hit_to_the_two_cars_only) {
	using namespace RocketSim;
	CHECK(Lab::InitEngine());
	const int N = 8;
	EnvSetConfig cfg = {};
	cfg.numArenas = N; cfg.tickSkip = 4; cfg.actionDelay = 0; cfg.saveRewards = false;
	cfg.envCreateFn = [&](int) {
		Arena* a = Arena::Create(GameMode::SOCCAR);
		a->AddCar(Team::BLUE); a->AddCar(Team::BLUE); a->AddCar(Team::ORANGE);
		EnvCreateResult r = {};
		r.arena = a;
		r.terminalConditions = { new GoalScoreCondition() };
		r.obsBuilder = new AdvancedObsPadded(3, false, 0);
		r.actionParser = new DefaultAction();
		r.stateSetter = new KickoffState();
		r.userInfo = NULL;
		return r;
	};
	EnvSet env(cfg);
	for (int k : { 0, 3, 7 }) {
		Arena* a = env.arenas[k];
		Car* bumper = nullptr; Car* victim = nullptr; int bumperPlayer = -1;
		for (size_t i = 0; i < a->_cars.size(); i++) {
			Car* c = a->_cars[i];
			if (c->team != Team::BLUE) continue;
			if (!bumper) { bumper = c; bumperPlayer = env.state.arenaPlayerStartIdx[k] + (int)i; } else victim = c;
		}
		CHECK(bumper && victim);
		CarState b = bumper->GetState();
		b.pos = Vec(0, -1270, 17); b.vel = Vec(0, 1500, 0); b.angVel = Vec(0, 0, 0); b.rotMat = Angle(1.57079633f, 0, 0).ToRotMat(); b.isOnGround = true; b.boost = 100; bumper->SetState(b);
		CarState v = victim->GetState();
		v.pos = Vec(0, -820, 17); v.vel = Vec(0, 0, 0); v.angVel = Vec(0, 0, 0); v.rotMat = Angle(1.57079633f, 0, 0).ToRotMat(); v.isOnGround = true; victim->SetState(v); // same heading: a hit from behind. Nose-to-nose, the engine credits the stationary car instead
		for (Car* c : a->_cars) if (c->team == Team::ORANGE) { CarState o = c->GetState(); o.pos = Vec(3000, 3000, 17); o.vel = Vec(0, 0, 0); c->SetState(o); }
		BallState bs = BallState(); bs.pos = Vec(2500, 3500, 93); a->ball->SetState(bs);

		const int n = env.state.numPlayers;
		env.controlOverrideMask.assign(n, 1);
		env.controlOverrides.assign(n, Action());
		env.controlOverrides[bumperPlayer].throttle = 1.0f;

		bool seen = false;
		for (int step = 0; step < 14 && !seen; step++) {
			env.StepFirstHalf(false);
			env.StepSecondHalf(IList(n, 0), false);
			for (const Player& p : env.state.gameStates[k].players)
				if (p.eventState.teamBump) {
					seen = true;
					CHECK_EQ(p.carId, bumper->id);
					CHECK(!p.eventState.bump && !p.eventState.demo);
				}
		}
		CHECK(seen);
		for (const Player& p : env.state.gameStates[k].players) {
			if (p.carId == victim->id) CHECK(p.eventState.teamBumped || !seen);
			CHECK(!p.eventState.demo && !p.eventState.demoed && !p.eventState.bump && !p.eventState.bumped); // enemy counters untouched
		}
		for (int j = 0; j < N; j++)
			if (j != k) for (const Player& p : env.state.gameStates[j].players) CHECK(!p.eventState.teamBump && !p.eventState.teamBumped);
	}
}
