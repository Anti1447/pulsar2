#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"

#include <RLGymCPP/EnvSet/EnvSet.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>

#include <cstdio>
#include <filesystem>

using namespace RLGC;
using namespace GGL;

// Boost economy per game mode for a Pulsar3 checkpoint (2026-11-29): self-play from kickoffs, tick 4, sampled actions, CPU. Read only.
//   GGL_BOOST_CKPT = checkpoint folder holding POLICY.lt; GGL_BOOST_LABEL = printed name.
TEST(BoostByMode_selfplay) {
	const char* folder = std::getenv("GGL_BOOST_CKPT");
	if (!folder || !folder[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	const char* label = std::getenv("GGL_BOOST_LABEL");
	static int s_team;
	for (int team = 1; team <= 3; team++) {
		s_team = team;
		const int arenas = 96 / team, steps = 30 * 60 * 5;   // 5 game minutes per arena
		EnvSetConfig cfg = {};
		cfg.numArenas = arenas; cfg.tickSkip = 4; cfg.actionDelay = 0; cfg.saveRewards = false;
		cfg.envCreateFn = [](int) {
			EnvCreateResult r = {};
			r.arena = Arena::Create(GameMode::SOCCAR);
			for (int i = 0; i < s_team; i++) { r.arena->AddCar(Team::BLUE); r.arena->AddCar(Team::ORANGE); }
			r.actionParser = new DefaultAction();
			r.obsBuilder = new AdvancedObsPadded(3, true, 8);
			r.stateSetter = new KickoffState();
			r.terminalConditions = { new NoTouchCondition(20), new GoalScoreCondition() };
			r.rewards = { { new TimeCostReward(), 1.f } };
			return r;
		};
		EnvSet env(cfg);
		GGLBotOpponent bot(GGLBotKind::PULSAR2, folder, torch::Device(torch::kCPU));
		bot.temperature = 1.f;
		torch::manual_seed(5 + team);
		const int n = env.state.numPlayers;
		std::vector<bool> all(n, true);
		std::vector<uint8_t> prevTerm(arenas, 1);
		std::vector<int> actions(n, 0);
		double sum = 0, got = 0, used = 0; int64_t rows = 0, low = 0, high = 0, pickups = 0, big = 0;
		for (int step = 0; step < steps; step++) {
			bot.Act(env.state.gameStates, all, prevTerm, actions);
			env.StepFirstHalf(false);
			env.StepSecondHalf(IList(actions.begin(), actions.end()), false);
			env.Sync();
			for (int a = 0; a < arenas; a++) {
				for (const Player& p : env.state.gameStates[a].players) {
					sum += p.boost; rows++; if (p.boost < 10) low++; if (p.boost > 50) high++;
					if (p.prev && !p.isDemoed && !p.prev->isDemoed) {
						const float d = p.boost - p.prev->boost;
						if (d > 0.5f) { got += d; pickups++; if (d > 20) big++; } else if (d < 0) used -= d;
					}
				}
				prevTerm[a] = env.state.terminals[a];
			}
			env.Reset();
		}
		const double playerMin = rows / 30.0 / 60.0;
		std::printf("BOOST %s %dv%d mean=%.1f under10=%.0f%% over50=%.0f%% gained_per_min=%.0f used_per_min=%.0f pickups_per_min=%.1f (over20: %.1f)\n",
			label ? label : "", team, team, sum / rows, 100.0 * low / rows, 100.0 * high / rows, got / playerMin, used / playerMin, pickups / playerMin, big / playerMin);
		std::fflush(stdout);
	}
}
