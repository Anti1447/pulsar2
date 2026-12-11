#include "TestFramework.h"
#include "RewardTestUtil.h"
#include <RLGymCPP/Rewards/SupportingPlayerBoostMaintenanceReward.h>
#include <RLGymCPP/Rewards/Player/CarEnergyPotentialReward.h>
#include <RLGymCPP/Rewards/ZeroSumReward.h>
#include <RLGymCPP/Rewards/BoostStealReward.h>
#include <RLGymCPP/Rewards/Player/GuardedPickupBoostReward.h>

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/MatchLoop.h"
#include <RLGymCPP/EnvSet/EnvSet.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/StateSetters/SeededPairState.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>

#include <cstdio>
#include <cmath>
#include <filesystem>

using namespace RLGC;
using namespace GGL;
using namespace RewardTest;

namespace {
	// ball at the origin; blue cars at x = the given distances, orange cars far away
	GameState MakeTeams(const std::vector<float>& blueDist, const std::vector<float>& blueBoost) {
		GameState gs;
		gs.deltaTime = STEP_DT;
		gs.ball.pos = Vec(0, 0, 93);
		int idx = 0;
		for (size_t i = 0; i < blueDist.size(); i++, idx++) {
			Player p = MakePlayer(idx + 1, idx, ::Team::BLUE, Vec(blueDist[i], 0, 93));
			p.boost = blueBoost[i];
			gs.players.push_back(p);
		}
		for (size_t i = 0; i < blueDist.size(); i++, idx++)
			gs.players.push_back(MakePlayer(idx + 1, idx, ::Team::ORANGE, Vec(0, 3000.f + 500.f * i, 17)));
		return gs;
	}
	float R(GameState& gs, int i) {
		SupportingPlayerBoostMaintenanceReward r;
		r.Reset(gs);
		return r.GetReward(gs.players[i], gs, false);
	}
}

TEST(SupportingBoostScenarios) {
	{ GameState g = MakeTeams({ 500 }, { 100 }); CHECK_NEAR(R(g, 0), 0.f, 1e-6); }                         // 1v1 never pays
	{ GameState g = MakeTeams({ 500, 2000 }, { 100, 100 }); CHECK_NEAR(R(g, 0), 0.f, 1e-6); CHECK_NEAR(R(g, 1), 0.5f, 1e-6); } // first man 0, support capped
	const float boosts[] = { 0.f, 39.9f, 40.f, 55.f, 70.f, 100.f };
	const float want[] = { 0.f, 0.f, 0.f, 0.25f, 0.5f, 0.5f };                                         // cap is reached at 70, not 100
	for (int k = 0; k < 6; k++) { GameState g = MakeTeams({ 500, 2000 }, { 100, boosts[k] }); CHECK_NEAR(R(g, 1), want[k], 1e-5); }
	{ GameState g = MakeTeams({ 500, 2000, 3000 }, { 0, 100, 100 }); CHECK_NEAR(R(g, 1), 0.5f, 1e-6); CHECK_NEAR(R(g, 2), 0.5f, 1e-6); } // both supporters
	{ GameState g = MakeTeams({ 1000, 1000 }, { 100, 100 }); CHECK_NEAR(R(g, 0), 0.f, 1e-6); CHECK_NEAR(R(g, 1), 0.f, 1e-6); } // exact tie pays nobody
	// demo guards (audit fix)
	{ GameState g = MakeTeams({ 500, 2000 }, { 100, 100 }); g.players[1].isDemoed = true; CHECK_NEAR(R(g, 1), 0.f, 1e-6); } // a demoed car is not paid
	{ GameState g = MakeTeams({ 500, 2000 }, { 100, 100 }); g.players[0].isDemoed = true; CHECK_NEAR(R(g, 1), 0.f, 1e-6); } // a demoed teammate is not the first man: the only living car is
	{ GameState g = MakeTeams({ 500, 2000, 3000 }, { 100, 100, 100 }); g.players[0].isDemoed = true; CHECK_NEAR(R(g, 1), 0.f, 1e-6); CHECK_NEAR(R(g, 2), 0.5f, 1e-6); }
	// as registered (ZeroSum, spirit 0.6): the two sides net to zero, and equal support on both sides pays nobody
	auto wrapped = [](GameState& g) {
		ZeroSumReward z(new SupportingPlayerBoostMaintenanceReward(), 0.6f);
		Reward& r = z; r.Reset(g); return r.GetAllRewards(g, false);
	};
	{ GameState g = MakeTeams({ 500, 4000, 4000 }, { 0, 100, 100 }); for (int i = 3; i < 6; i++) g.players[i].boost = 0;
	  auto v = wrapped(g); float sum = 0; for (float x : v) sum += x; CHECK_NEAR(sum, 0.f, 1e-5); CHECK(v[1] > 0 && v[3] < 0); }
	{ GameState g = MakeTeams({ 500, 4000, 4000 }, { 100, 100, 100 }); for (int i = 3; i < 6; i++) { g.players[i].boost = 100; g.players[i].pos = Vec(0, 500.f + 1750.f * (i - 3) - (i == 5 ? 0 : 0), 93); }
	  g.players[4].pos = Vec(0, 4000, 93); g.players[5].pos = Vec(0, -4000, 93);
	  auto v = wrapped(g); for (float x : v) CHECK(fabsf(x) < 0.31f); float sum = 0; for (float x : v) sum += x; CHECK_NEAR(sum, 0.f, 1e-5); }
}

namespace {
	// one car, two frames: boost `before` at `pos`, then `after` at the same place; returns the reward of the second frame
	float Steal(::Team team, Vec pos, float before, float after) {
		BoostStealReward r;
		GameState g; g.deltaTime = STEP_DT;
		g.players.push_back(MakePlayer(1, 0, team, pos));
		g.players[0].boost = before;
		r.Reset(g);
		CHECK_NEAR(r.GetReward(g.players[0], g, false), 0.f, 1e-6); // first sight of a car never pays
		g.players[0].boost = after;
		return r.GetReward(g.players[0], g, false);
	}
}

TEST(BoostStealScenarios) {
	const Vec oppCorner(3072, 4096, 17), ownCorner(3072, -4096, 17), side(3584, 0, 17);
	CHECK_NEAR(Steal(::Team::BLUE, oppCorner, 0, 100), 0.23f, 1e-5);        // (0.18 + 0.05) x 1.0
	CHECK_NEAR(Steal(::Team::BLUE, oppCorner, 40, 100), 0.126f, 1e-5);      // (0.18 + 0.03) x 0.6
	CHECK_NEAR(Steal(::Team::BLUE, oppCorner, 80, 100), 0.038f, 1e-5);      // (0.18 + 0.01) x 0.2
	CHECK_NEAR(Steal(::Team::BLUE, oppCorner, 100, 100), 0.f, 1e-6);        // nothing gained
	CHECK_NEAR(Steal(::Team::BLUE, oppCorner, 60, 30), 0.f, 1e-6);          // spending is not charged
	CHECK_NEAR(Steal(::Team::ORANGE, ownCorner, 0, 100), 0.23f, 1e-5);      // mirrored for orange
	CHECK_NEAR(Steal(::Team::BLUE, ownCorner, 0, 100), 0.f, 1e-6);          // own pad
	CHECK_NEAR(Steal(::Team::BLUE, side, 0, 100), 0.115f, 1e-5);            // middle big pad: half of the corner value (0.23 x 0.5), 2026-12-06
	CHECK_NEAR(Steal(::Team::ORANGE, side, 0, 100), 0.115f, 1e-5);          // either team, no own side
	CHECK_NEAR(Steal(::Team::BLUE, Vec(-3584, 0, 17), 40, 100), 0.063f, 1e-5); // the other middle pad, (0.18 + 0.03) x 0.6 x 0.5
	CHECK_NEAR(Steal(::Team::BLUE, Vec(3584, 0, 17), 100, 100), 0.f, 1e-6); // nothing gained on a middle pad
	CHECK_NEAR(Steal(::Team::BLUE, Vec(3584, 250, 17), 0, 100), 0.f, 1e-6); // outside the radius (3D distance with height)
	CHECK_NEAR(Steal(::Team::BLUE, Vec(0, 0, 17), 0, 100), 0.f, 1e-6);      // kickoff spot is no pad
	CHECK_NEAR(Steal(::Team::BLUE, Vec(3072, 4096 - 240, 17), 0, 100), 0.23f, 1e-5);
	CHECK_NEAR(Steal(::Team::BLUE, Vec(3072, 4096 - 250, 17), 0, 100), 0.f, 1e-6); // 3D distance: the 56 uu height counts
	CHECK_NEAR(Steal(::Team::BLUE, Vec(2688, 4608, 17), 0, 33.3f), 0.f, 1e-6);     // demo respawn spot
}

TEST(PickupAt15Scenarios) { // GuardedPickupBoost: weight x (sqrt(after/100) - sqrt(before/100)), before any ZeroSum wrapper
	auto pay = [](float before, float after, bool demoed) {
		GuardedPickupBoostReward r;
		GameState g; g.deltaTime = STEP_DT;
		Player prev = MakePlayer(1, 0, ::Team::BLUE, Vec(0, 0, 17)); prev.boost = before;
		Player now = prev; now.boost = after; now.isDemoed = demoed; now.prev = &prev;
		g.players.push_back(now);
		return 15.f * r.GetReward(g.players[0], g, false);
	};
	CHECK_NEAR(pay(0, 12, false), 5.196f, 1e-2);    // small pad when empty
	CHECK_NEAR(pay(50, 62, false), 1.206f, 1e-2);   // small pad at half
	CHECK_NEAR(pay(0, 100, false), 15.f, 1e-3);     // big pad when empty
	CHECK_NEAR(pay(80, 100, false), 1.584f, 1e-2);
	CHECK_NEAR(pay(60, 30, false), 0.f, 1e-6);      // spending is not charged
	CHECK_NEAR(pay(0, 33.3f, true), 0.f, 1e-6);     // demo guard
}

// Real engine: a car with an empty tank drives over an opponent corner pad at several speeds and offsets; how often does the pickup get paid?
TEST(BoostStealEngineDetection) {
	bool ok = false;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); ok = true; break; }
	if (!ok) return;
	int pickups = 0, paid = 0;
	for (float speed : { 500.f, 1000.f, 1400.f, 1800.f, 2200.f })
		for (float offset : { 0.f, 60.f, 120.f, 160.f, 200.f })
			for (int phase = 0; phase < 4; phase++) {
				Arena* arena = Arena::Create(GameMode::SOCCAR);
				Car* car = arena->AddCar(::Team::BLUE);
				CarState cs = {};
				cs.pos = Vec(3072 - offset, 3300 - phase * speed / 120.f, 17);
				cs.vel = Vec(0, speed, 0); cs.boost = 0;
				cs.rotMat = Angle((float)M_PI / 2, 0, 0).ToRotMat();
				car->SetState(cs);
				car->controls.throttle = 1;
				BoostStealReward r;
				GameState g; g.deltaTime = 4.f / 120.f;
				g.players.push_back(MakePlayer(1, 0, ::Team::BLUE, cs.pos));
				g.players[0].boost = 0;
				r.Reset(g); r.GetReward(g.players[0], g, false);
				float last = 0; bool got = false, rewarded = false;
				for (int step = 0; step < 150 && !got; step++) {
					arena->Step(4);
					const CarState s = car->GetState();
					g.players[0].pos = s.pos; g.players[0].boost = s.boost;
					const float v = r.GetReward(g.players[0], g, false);
					if (s.boost - last > 50) { got = true; rewarded = v > 0; }
					last = s.boost;
				}
				pickups += got; paid += rewarded;
				if (got && !rewarded) std::printf("STEALMISS speed=%.0f offset=%.0f phase=%d endDist=%.0f\n", speed, offset, phase, g.players[0].pos.Dist(Vec(3072, 4096, 73)));
				delete arena;
			}
	std::printf("STEALENGINE pickups=%d paid=%d\n", pickups, paid);
	CHECK(pickups > 0);
}

// Real engine, middle big pad (3584, 0): an empty car driving over it is paid at half the corner value, for both teams
TEST(BoostStealMiddleEngineDetection) {
	bool ok = false;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); ok = true; break; }
	if (!ok) return;
	int pickups = 0, paid = 0; float maxPay = 0;
	for (::Team team : { ::Team::BLUE, ::Team::ORANGE })
	for (float speed : { 500.f, 1000.f, 1800.f })
		for (float offset : { 0.f, 80.f, 160.f })
			for (int phase = 0; phase < 4; phase++) {
				Arena* arena = Arena::Create(GameMode::SOCCAR);
				Car* car = arena->AddCar(team);
				CarState cs = {};
				cs.pos = Vec(3584 - offset, -900 - phase * speed / 120.f, 17);
				cs.vel = Vec(0, speed, 0); cs.boost = 0;
				cs.rotMat = Angle((float)M_PI / 2, 0, 0).ToRotMat();
				car->SetState(cs);
				car->controls.throttle = 1;
				BoostStealReward r;
				GameState g; g.deltaTime = 4.f / 120.f;
				g.players.push_back(MakePlayer(1, 0, team, cs.pos));
				g.players[0].boost = 0;
				r.Reset(g); r.GetReward(g.players[0], g, false);
				float last = 0; bool got = false, rewarded = false;
				for (int step = 0; step < 200 && !got; step++) {
					arena->Step(4);
					const CarState st = car->GetState();
					g.players[0].pos = st.pos; g.players[0].boost = st.boost;
					const float v = r.GetReward(g.players[0], g, false);
					if (st.boost - last > 50) { got = true; rewarded = v > 0; if (v > maxPay) maxPay = v; }
					last = st.boost;
				}
				pickups += got; paid += rewarded;
				delete arena;
			}
	std::printf("STEALMIDDLE pickups=%d paid=%d maxPay=%.3f\n", pickups, paid, maxPay);
	CHECK(pickups > 0);
	CHECK(maxPay < 0.1151f); // never above half the empty-tank corner value 0.23 x 0.5
}

// Size estimate on real play (GGL_SUPPORT_CKPT = Pulsar3 checkpoint): self-play from seeded random starts; compares this reward at weight 1 with
// CarEnergy (weight 25, ZeroSum 0.2), whose share of the whole stack is known from training.
TEST(SupportingBoostSize) {
	const char* ckpt = std::getenv("GGL_SUPPORT_CKPT");
	if (!ckpt || !ckpt[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	torch::set_num_threads(8);
	const torch::Device cpu(torch::kCPU);
	GGLBotOpponent a(GGLBotKind::PULSAR2, ckpt, cpu), b(GGLBotKind::PULSAR2, ckpt, cpu);
	const int games = 128;
	for (int teamSize = 1; teamSize <= 3; teamSize++) {
		static int s_team; s_team = teamSize;
		EnvSetConfig cfg = {};
		cfg.numArenas = games; cfg.tickSkip = 4; cfg.actionDelay = 0; cfg.saveRewards = false;
		cfg.envCreateFn = [](int) {
			EnvCreateResult r = {};
			r.arena = Arena::Create(GameMode::SOCCAR);
			for (int i = 0; i < s_team; i++) { r.arena->AddCar(::Team::BLUE); r.arena->AddCar(::Team::ORANGE); }
			r.actionParser = new DefaultAction();
			r.obsBuilder = new AdvancedObsPadded(3, true, 8);
			r.stateSetter = new KickoffState();
			r.terminalConditions = { new NoTouchCondition(20), new GoalScoreCondition() };
			r.rewards = { { new TimeCostReward(), 1.f } };
			return r;
		};
		EnvSet env(cfg);
		for (int i = 0; i < games; i++) env.stateSetters[i] = { new SeededPairState(7200, i) };
		RocketSim::Math::GetRandEngine().seed(77);
		std::vector<std::unique_ptr<Reward>> support;
		for (int i = 0; i < games; i++) support.emplace_back(new ZeroSumReward(new SupportingPlayerBoostMaintenanceReward(), teamSize > 1 ? 0.6f : 0.3f));
		std::vector<std::unique_ptr<Reward>> energy;
		std::vector<std::unique_ptr<BoostStealReward>> steal;
		for (int i = 0; i < games; i++) steal.emplace_back(new BoostStealReward());
		std::vector<std::vector<float>> before(games);
		double stealSum = 0, stealPaid = 0, oppBig = 0;
		for (int i = 0; i < games; i++) energy.emplace_back(new ZeroSumReward(new CarEnergyPotentialReward(0.99846f, 1.5f, true), 0.2f));
		std::vector<char> done(games, 0), started(games, 0);
		double n = 0, supSum = 0, ceSum = 0, paid = 0, over40 = 0, boost = 0;
		MatchConfig m; m.playersPerTeam = teamSize; m.maxSeconds = 30; m.alternateSides = true;
		m.onStep = [&](EnvSet& e) {
			for (int g = 0; g < games; g++) {
				if (done[g]) continue;
				GameState& gs = e.state.gameStates[g];
				const bool term = e.state.terminals[g] != 0;
				if (!started[g]) {
					energy[g]->Reset(gs); support[g]->Reset(gs); steal[g]->Reset(gs); started[g] = 1;
					for (const Player& pl : gs.players) { steal[g]->GetReward(pl, gs, false); before[g].push_back(pl.boost); }
					continue;
				}
				energy[g]->PreStep(gs);
				const std::vector<float> ce = energy[g]->GetAllRewards(gs, term);
				const std::vector<float> sv = support[g]->GetAllRewards(gs, term);
				for (int p = 0; p < (int)gs.players.size(); p++) {
					const float s = sv[p];
					const Player& pl = gs.players[p];
					const float st = steal[g]->GetReward(pl, gs, term);
					stealSum += 30.0 * st; stealPaid += st > 0;
					const float oppY = pl.team == ::Team::BLUE ? pl.pos.y : -pl.pos.y;
					oppBig += pl.boost - before[g][p] > 12.5f && pl.boost > 99.f && oppY > 3600 && fabsf(pl.pos.x) > 2500;
					before[g][p] = pl.boost;
					n++; supSum += fabs(s); ceSum += 25.0 * fabs(ce[p]); paid += s > 0; over40 += gs.players[p].boost > 40; boost += gs.players[p].boost;
				}
				if (term) done[g] = 1;
			}
		};
		PlayMatch(env, a, b, games, m);
		std::printf("SUPSIZE,%d,perStep=%.5f,carEnergyAbs=%.5f,paid%%=%.1f,over40%%=%.1f,boost=%.1f,stealPerStep=%.7f,stealPaid/carMin=%.4f,oppCornerPickups/carMin=%.4f\n", teamSize, supSum / n, ceSum / n, 100 * paid / n, 100 * over40 / n, boost / n, stealSum / n, stealPaid / (n / 1800), oppBig / (n / 1800));
		std::fflush(stdout);
	}
}
