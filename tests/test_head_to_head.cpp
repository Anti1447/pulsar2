#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"

#include <RLGymCPP/EnvSet/EnvSet.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>

#include <cmath>
#include <cstdio>
#include <filesystem>

using namespace RLGC;
using namespace GGL;

// Head to head between two Pulsar3 checkpoints (2026-11-28, control arm of the short goal critic experiment): tick 4, kickoffs, sampled actions
// (temperature 1), half of the arenas with A as blue and half with A as orange. Reports A's share of goals per team size. Read only, CPU.
//   GGL_H2H_A, GGL_H2H_B = checkpoint folders (the folder holding POLICY.lt). GGL_H2H_GOALS = goals to collect per mode (default 2000).
//   GGL_H2H_MODES = team sizes, e.g. "1" (default) or "123".
TEST(HeadToHead_two_checkpoints) {
	const char* a = std::getenv("GGL_H2H_A");
	const char* b = std::getenv("GGL_H2H_B");
	if (!a || !a[0] || !b || !b[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	const char* ge = std::getenv("GGL_H2H_GOALS");
	const int64_t target = ge ? std::stoll(ge) : 2000;
	const char* me = std::getenv("GGL_H2H_MODES");
	const std::string modes = me ? me : "1";
	for (char mc : modes) {
		const int team = mc - '0';
		const int arenas = 128;
		static int s_team; s_team = team;
		EnvSetConfig cfg = {};
		cfg.numArenas = arenas;
		cfg.tickSkip = 4;
		cfg.actionDelay = 0;
		cfg.saveRewards = false;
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
		GGLBotOpponent botA(GGLBotKind::PULSAR2, a, torch::Device(torch::kCPU)), botB(GGLBotKind::PULSAR2, b, torch::Device(torch::kCPU));
		botA.temperature = botB.temperature = 1.f;
		torch::manual_seed(100 + team);
		const int n = env.state.numPlayers;
		std::vector<uint8_t> prevTerm(arenas, 1);
		std::vector<int> actions(n, 0);
		int64_t goalsA = 0, goalsB = 0, steps = 0;
		while (goalsA + goalsB < target && steps < 400000) {
			std::vector<bool> maskA(n), maskB(n);
			int g = 0;
			for (int i = 0; i < arenas; i++)
				for (const Player& p : env.state.gameStates[i].players) {
					const bool aSide = (p.team == Team::BLUE) == (i % 2 == 0);
					maskA[g] = aSide; maskB[g] = !aSide; g++;
				}
			botA.Act(env.state.gameStates, maskA, prevTerm, actions);
			botB.Act(env.state.gameStates, maskB, prevTerm, actions);
			env.StepFirstHalf(false);
			env.StepSecondHalf(IList(actions.begin(), actions.end()), false);
			env.Sync();
			for (int i = 0; i < arenas; i++) {
				const auto& gs = env.state.gameStates[i];
				if (gs.goalScored) {
					const bool blueScored = gs.ball.pos.y > 0;
					if (blueScored == (i % 2 == 0)) goalsA++; else goalsB++;
				}
				prevTerm[i] = env.state.terminals[i];
			}
			env.Reset();
			steps++;
		}
		const double total = (double)(goalsA + goalsB), share = total ? goalsA / total : 0.5;
		std::printf("H2H %dv%d goals_A=%lld goals_B=%lld share_A=%.2f%% standard_error=%.2f%% game_minutes=%.0f\n", team, team,
			(long long)goalsA, (long long)goalsB, 100 * share, total ? 100 * std::sqrt(share * (1 - share) / total) : 0.0, arenas * steps * 4 / 120.0 / 60.0);
		std::fflush(stdout);
		CHECK(goalsA + goalsB > 0);
	}
}
