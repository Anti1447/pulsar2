// Offline study (bump share): how much |weight x reward| do BumpImpulseReward and the two demo rewards pay per step, live policy vs
// GalactusV2 / ChronosV2 / itself at the trainer's 30 Hz. Same match rules as concede.cpp; no CSV, prints per-step magnitudes.
// usage: bump_share <our ckpt dir> <galactus|chronos|self> <team size> <games>
// (derived from concede.cpp:  Same game rules as the in-trainer kickoff gauntlet
// (PlayMatch), our policy and the bot both argmax, CPU only. Dumps the last 6 s before every goal.
// usage: concede <our ckpt dir> <galactus|chronos> <team size> <games> <out.csv>
#include "GGLBotOpponent.h"
#include "DecimatedOpponent.h"
#include "MatchLoop.h"

#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/Events/BumpImpulseReward.h>
#include <RLGymCPP/Rewards/ZeroSumReward.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>

#include <cstdio>
#include <deque>
#include <memory>
#include <string>

using namespace RLGC;
using namespace GGL;

static int s_team = 1;

int main(int argc, char** argv) {
	if (argc != 5) return 2;
	const std::string ckpt = argv[1], botName = argv[2];
	s_team = std::atoi(argv[3]);
	const int games = std::atoi(argv[4]);
	torch::set_num_threads(2);
	RocketSim::Init("build/collision_meshes");

	EnvSetConfig cfg = {};
	cfg.numArenas = games;
	cfg.tickSkip = 4;
	cfg.actionDelay = 0;
	cfg.saveRewards = true;
	cfg.envCreateFn = [](int) {
		EnvCreateResult r = {};
		r.arena = Arena::Create(GameMode::SOCCAR);
		for (int i = 0; i < s_team; i++) { r.arena->AddCar(Team::BLUE); r.arena->AddCar(Team::ORANGE); }
		r.actionParser = new DefaultAction();
		r.obsBuilder = new AdvancedObsPadded(3, false, 8);
		r.stateSetter = new KickoffState();
		r.terminalConditions = { new NoTouchCondition(10), new GoalScoreCondition() };
		r.rewards = { { new ZeroSumReward(new BumpImpulseReward(), 0.3f), 1.f }, { new ZeroSumReward(new DemoReward(), 0.3f), 168.75f }, { new ZeroSumReward(new OffensiveDemoReward(), 0.3f), 100.f } };
		return r;
	};
	EnvSet env(cfg);

	const torch::Device cpu(torch::kCPU);
	GGLBotOpponent ours(GGLBotKind::PULSAR2, ckpt, cpu);
	ours.temperature = 0.f;
	// slot shuffling ON, as in the gauntlet arenas (it is also what makes argmax games differ from each other)
	for (int i = 0; i < games; i++) ours.pulsarObs.push_back(std::make_unique<AdvancedObsPadded>(3, true, 8));
	std::unique_ptr<GGLBotOpponent> selfBot;
	std::unique_ptr<DecimatedOpponent> decBot;
	if (botName == "self") {
		selfBot = std::make_unique<GGLBotOpponent>(GGLBotKind::PULSAR2, ckpt, cpu);
		selfBot->temperature = 0.f;
		for (int i = 0; i < games; i++) selfBot->pulsarObs.push_back(std::make_unique<AdvancedObsPadded>(3, true, 8));
	} else {
		auto inner = std::make_shared<GGLBotOpponent>(botName == "galactus" ? GGLBotKind::GALACTUS_V2 : GGLBotKind::CHRONOS_V2,
			"rlbot-run/" + botName + "_v2", cpu);
		inner->temperature = 0.f;
		decBot = std::make_unique<DecimatedOpponent>(inner, 4, 0, 8, 4);
		decBot->temperature = 0.f;
	}

	std::vector<int> steps(games, 0);
	std::vector<char> done(games, 0);
	double mag[3] = { 0, 0, 0 }; long totalSteps = 0;

	MatchConfig mc;
	mc.playersPerTeam = s_team;
	mc.maxSeconds = s_team >= 2 ? 90.f : 60.f;
	mc.alternateSides = true;
	mc.onStep = [&](EnvSet& e) {
		for (int a = 0; a < games; a++) {
			if (done[a]) continue;
			steps[a]++;
			totalSteps++;
			if (a < (int)e.state.rewardMagnitudes.size() && e.state.rewardMagnitudes[a].size() == 3)
				for (int i = 0; i < 3; i++) mag[i] += e.state.rewardMagnitudes[a][i];
			if (e.state.terminals[a] || steps[a] >= (int)(mc.maxSeconds * 30)) done[a] = 1;
		}
	};

	ScopedRandSeed seed(424242u + s_team);
	MatchResult r = botName == "self" ? PlayMatch(env, ours, *selfBot, games, mc) : PlayMatch(env, ours, *decBot, games, mc);
	std::printf("%s %dv%d games=%d steps=%ld | per step |weight x reward| summed over players: BUMP(w1) %.6f  DEMO(w168.75) %.6f  OFFDEMO(w100) %.6f\n", botName.c_str(), s_team, s_team, r.games, totalSteps,
		mag[0] / totalSteps, mag[1] / totalSteps, mag[2] / totalSteps);
	return 0;
}
