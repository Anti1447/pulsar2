#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"

#include <RLGymCPP/EnvSet/EnvSet.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetSetupReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetApproachReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetQualityReward.h>
#include <RLGymCPP/Rewards/PlayerBall/GoalwardAirTouchReward.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/StateSetters/RandomState.h>
#include <RLGymCPP/StateSetters/BallNearCarState.h>
#include <RLGymCPP/StateSetters/AirDrillState.h>
#include <RLGymCPP/StateSetters/AirPlayState.h>
#include <RLGymCPP/StateSetters/WallSetupState.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>

#include <cstdio>
#include <filesystem>

using namespace RLGC;
using namespace GGL;

// How often the flip reset chain rewards fire for an existing 278-obs Pulsar3 policy, per setter (2026-11-28). 1v1, tick 4, sampled actions, CPU.
// Read only. Off unless GGL_FLIPCHAIN_RATES names a checkpoint folder.
TEST(FlipChainRates_policy_rollout) {
	const char* folder = std::getenv("GGL_FLIPCHAIN_RATES");
	if (!folder || !folder[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	const char* names[6] = { "BallNearCar", "AirDrill", "AirPlay", "Kickoff", "Random", "WallSetup" };
	const float share[6] = { 0.15625f, 0.15625f, 0.15625f, 0.25f, 0.15625f, 0.125f };
	const int arenasPer = 24, steps = 4500;
	const float weights[4] = { 15.f, 30.f, 60.f, 30.f };
	const char* terms[4] = { "setup", "approach", "reset", "goalward_touch" };
	for (int setterId = 0; setterId < 6; setterId++) {
		EnvSetConfig cfg = {};
		cfg.numArenas = arenasPer;
		cfg.tickSkip = 4;
		cfg.actionDelay = 0;
		cfg.saveRewards = false;
		cfg.envCreateFn = [setterId](int) {
			EnvCreateResult r = {};
			r.arena = Arena::Create(GameMode::SOCCAR);
			r.arena->AddCar(Team::BLUE);
			r.arena->AddCar(Team::ORANGE);
			r.actionParser = new DefaultAction();
			r.obsBuilder = new AdvancedObsPadded(3, true, 8);
			StateSetter* s = nullptr;
			switch (setterId) {
			case 0: s = new BallNearCarState(600, 900); break;
			case 1: s = new AirDrillState(); break;
			case 2: s = new AirPlayState(); break;
			case 3: s = new KickoffState(); break;
			case 4: s = new RandomState(true, true, false); break;
			default: s = new WallSetupState(); break;
			}
			r.stateSetter = s;
			r.terminalConditions = { new NoTouchCondition(20), new GoalScoreCondition() };
			r.rewards = { { new FlipResetSetupReward(true), 1.f }, { new FlipResetApproachReward(true), 1.f },
				{ new FlipResetQualityReward(), 1.f }, { new GoalwardAirTouchReward(), 1.f } };
			return r;
		};
		EnvSet env(cfg);
		GGLBotOpponent bot(GGLBotKind::PULSAR2, folder, torch::Device(torch::kCPU));
		bot.temperature = 1.f;
		torch::manual_seed(11 + setterId);
		// Per-player copies of the four rewards, stepped on the same states, so each term can be read on its own.
		const int n = env.state.numPlayers;
		struct Set { FlipResetSetupReward a{ true }; FlipResetApproachReward b{ true }; FlipResetQualityReward c; GoalwardAirTouchReward d; };
		std::vector<Set> sets(arenasPer);
		std::vector<uint8_t> fresh(arenasPer, 1);
		std::vector<bool> all(n, true);
		std::vector<int> actions(n, 0);
		double pay[4] = {}, zsAbs[4] = {};
		int64_t events[4] = {}, decisions = 0, goals = 0, episodes = 0;
		for (int step = 0; step < steps; step++) {
			bot.Act(env.state.gameStates, all, fresh, actions);
			env.StepFirstHalf(false);
			env.StepSecondHalf(IList(actions.begin(), actions.end()), false);
			env.Sync();
			for (int a = 0; a < arenasPer; a++) {
				auto& gs = env.state.gameStates[a];
				if (fresh[a]) { sets[a].a.Reset(gs); sets[a].b.Reset(gs); sets[a].c.Reset(gs); sets[a].d.Reset(gs); }
				Reward* rw[4] = { &sets[a].a, &sets[a].b, &sets[a].c, &sets[a].d };
				float v[2][4] = {};
				for (int j = 0; j < 2; j++)
					for (int k = 0; k < 4; k++) {
						v[j][k] = rw[k]->GetReward(gs.players[j], gs, env.state.terminals[a] != 0);
						pay[k] += v[j][k];
						if (v[j][k] != 0) events[k]++;
					}
				for (int j = 0; j < 2; j++)
					for (int k = 0; k < 4; k++) zsAbs[k] += std::abs(v[j][k] - v[1 - j][k]) * weights[k];
				decisions += 2;
				if (gs.goalScored) goals++;
				fresh[a] = env.state.terminals[a] != 0;
				if (fresh[a]) episodes++;
			}
			env.Reset();
		}
		std::printf("RATES setter=%s mix=%.3f decisions=%lld episodes=%lld goals=%lld goal_size_per_decision=%.4f\n", names[setterId], share[setterId],
			(long long)decisions, (long long)episodes, (long long)goals, goals * 2 * 138.75 / decisions);
		for (int k = 0; k < 4; k++)
			std::printf("RATES   %-15s events_per_million=%.1f raw_per_decision=%.6f weighted_zero_sum_size=%.4f\n", terms[k],
				1e6 * events[k] / decisions, pay[k] / decisions, zsAbs[k] / decisions);
	}
}
