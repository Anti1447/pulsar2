// Offline bump statistics for one checkpoint playing itself at the trainer's 30 Hz (argmax, kickoff starts, gauntlet match rules). Same
// numbers as the trainer's bump telemetry (Player Nv N/Enemy Bumps per Min, Bump Mean Reward, Bump Mean Impulse, Bump Paid Share,
// Bump Airborne Low Share) so a checkpoint from BEFORE the bump reward can be compared with one trained under it. CPU only.
// usage: bump_stats <ckpt dir> <team size> [games=200] [seed] [opponent=self|galactus|chronos]
// Counts only OUR cars (the checkpoint's side; sides alternate by arena parity), so a run against a bot reads our behaviour, not theirs.
#include "GGLBotOpponent.h"
#include "DecimatedOpponent.h"
#include "MatchLoop.h"

#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/Rewards/Events/BumpImpulseReward.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>

#include <cstdio>
#include <memory>
#include <string>

using namespace RLGC;
using namespace GGL;

static int s_team = 1;

int main(int argc, char** argv) {
	if (argc < 3) { std::fprintf(stderr, "usage: bump_stats <ckpt> <team> [games=200] [seed]\n"); return 2; }
	const std::string ck = argv[1];
	s_team = std::atoi(argv[2]);
	const int games = argc > 3 ? std::atoi(argv[3]) : 200;
	const unsigned seedv = argc > 4 ? (unsigned)std::atoi(argv[4]) : 99u;
	const std::string oppName = argc > 5 ? argv[5] : "self";
	torch::set_num_threads(2);
	RocketSim::Init("build/collision_meshes");

	EnvSetConfig cfg = {};
	cfg.numArenas = games;
	cfg.tickSkip = 4;
	cfg.actionDelay = 0;
	cfg.envCreateFn = [](int) {
		EnvCreateResult r = {};
		r.arena = Arena::Create(GameMode::SOCCAR);
		for (int i = 0; i < s_team; i++) { r.arena->AddCar(Team::BLUE); r.arena->AddCar(Team::ORANGE); }
		r.actionParser = new DefaultAction();
		r.obsBuilder = new AdvancedObsPadded(3, false, 8);
		r.stateSetter = new KickoffState();
		r.terminalConditions = { new NoTouchCondition(10), new GoalScoreCondition() };
		return r;
	};
	EnvSet env(cfg);

	const torch::Device cpu(torch::kCPU);
	GGLBotOpponent A(GGLBotKind::PULSAR2, ck, cpu), B(GGLBotKind::PULSAR2, ck, cpu);
	A.temperature = 0.f; B.temperature = 0.f;
	for (int i = 0; i < games; i++) {
		A.pulsarObs.push_back(std::make_unique<AdvancedObsPadded>(3, true, 8));
		B.pulsarObs.push_back(std::make_unique<AdvancedObsPadded>(3, true, 8));
	}
	std::unique_ptr<DecimatedOpponent> decBot;
	if (oppName != "self") {
		auto inner = std::make_shared<GGLBotOpponent>(oppName == "galactus" ? GGLBotKind::GALACTUS_V2 : GGLBotKind::CHRONOS_V2, "rlbot-run/" + oppName + "_v2", cpu);
		inner->temperature = 0.f;
		decBot = std::make_unique<DecimatedOpponent>(inner, 4, 0, 8, 4);
		decBot->temperature = 0.f;
	}

	std::vector<BumpImpulseReward> mem(games);
	std::vector<int> steps(games, 0);
	std::vector<char> done(games, 0);
	double playerSteps = 0, dt = 0, bumps = 0, sumPays = 0, sumImpulse = 0, paid = 0, airLow = 0, demos = 0, touches = 0;

	MatchConfig mc;
	mc.playersPerTeam = s_team;
	mc.maxSeconds = s_team >= 2 ? 90.f : 60.f;
	mc.alternateSides = true;
	mc.onStep = [&](EnvSet& e) {
		for (int a = 0; a < games; a++) {
			if (done[a]) continue;
			const GameState& gs = e.state.gameStates[a];
			if (steps[a] == 0) mem[a].Reset(gs);
			steps[a]++;
			mem[a].PreStep(gs);
			dt = gs.deltaTime;
			for (const Player& p : gs.players) {
				if ((int)p.team != a % 2) continue;   // our cars only (A is blue in even arenas, orange in odd)
				playerSteps++;
				demos += p.eventState.demo;
				touches += p.ballTouchedStep;
				const BumpImpulseReward::Sample s = mem[a].Evaluate(p, gs, true);
				if (!s.valid) continue;
				bumps++; sumPays += s.pays; sumImpulse += s.impulse; paid += s.pays > 0.f; airLow += s.airMult > 1.f;
			}
			if (e.state.terminals[a] || steps[a] >= (int)(mc.maxSeconds * 30)) done[a] = 1;
		}
	};
	ScopedRandSeed seed(seedv);
	MatchResult r = decBot ? PlayMatch(env, A, *decBot, games, mc) : PlayMatch(env, A, B, games, mc);
	const double perMin = 60.0 / dt;
	std::printf("%s vs %s | %dv%d games=%d player-steps=%.0f | enemy bumps/player-min %.3f  demos/player-min %.4f  | per bump: mean reward %.3f  mean impulse %.0f  paid share %.3f  airborne-low share %.3f | touch ratio %.4f | bumps=%.0f\n",
		ck.c_str(), oppName.c_str(), s_team, s_team, r.games, playerSteps, bumps / playerSteps * perMin, demos / playerSteps * perMin,
		bumps ? sumPays / bumps : 0.0, bumps ? sumImpulse / bumps : 0.0, bumps ? paid / bumps : 0.0, bumps ? airLow / bumps : 0.0, touches / playerSteps, bumps);
	return 0;
}
