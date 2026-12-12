// Head-to-head of two checkpoints at the trainer's 30 Hz, same match rules as the in-trainer gauntlet (PlayMatch, kickoff starts,
// sides alternate so each plays half the games blue). CPU only.
// usage: head2head <ckpt A dir> <ckpt B dir> <team size> [games=200] [seed]
// ALWAYS argmax (user decision 2026-12-12: argmax only for testing; it is the gauntlet rule and the fastest). Games still differ because every
// arena starts from a random kickoff (ResetToRandomKickoff); measured: 200 and 400 argmax games read the same share (52.0% both).
// Prints A's wins / B's wins / draws from A's side, first-touch shares, touch steps, boost, and a 95% Wilson interval on A's share.
#include "GGLBotOpponent.h"
#include "MatchLoop.h"

#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

using namespace RLGC;
using namespace GGL;

static int s_team = 1;

int main(int argc, char** argv) {
	if (argc < 4) { std::fprintf(stderr, "usage: head2head <A> <B> <team> [games=200] [seed]\n"); return 2; }
	const std::string ckA = argv[1], ckB = argv[2];
	s_team = std::atoi(argv[3]);
	const int games = argc > 4 ? std::atoi(argv[4]) : 200;
	const float temp = 0.f;
	const unsigned seedv = argc > 5 ? (unsigned)std::atoi(argv[5]) : 777u;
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
	GGLBotOpponent A(GGLBotKind::PULSAR2, ckA, cpu), B(GGLBotKind::PULSAR2, ckB, cpu);
	A.temperature = temp; B.temperature = temp;
	for (int i = 0; i < games; i++) {
		A.pulsarObs.push_back(std::make_unique<AdvancedObsPadded>(3, true, 8));
		B.pulsarObs.push_back(std::make_unique<AdvancedObsPadded>(3, true, 8));
	}
	MatchConfig mc;
	mc.playersPerTeam = s_team;
	mc.maxSeconds = s_team >= 2 ? 90.f : 60.f;
	mc.alternateSides = true;
	ScopedRandSeed seed(seedv);
	MatchResult r = PlayMatch(env, A, B, games, mc);

	const double n = r.games, share = (r.winsA + 0.5 * r.draws) / n;
	const double z = 1.96, den = 1 + z * z / n, centre = (share + z * z / (2 * n)) / den;
	const double half = z * std::sqrt(share * (1 - share) / n + z * z / (4 * n * n)) / den;
	std::printf("A=%s\nB=%s\n%dv%d temp=%.1f seed=%u games=%d | A wins %d  B wins %d  draws %d | A share %.1f%% (95%% CI %.1f-%.1f)\n",
		ckA.c_str(), ckB.c_str(), s_team, s_team, temp, seedv, r.games, r.winsA, r.winsB, r.draws, 100 * share, 100 * (centre - half), 100 * (centre + half));
	std::printf("first touch A %d  B %d  both %d | touch steps A %.0f B %.0f | speed A %.0f B %.0f | boost A %.1f B %.1f | mean game %.1f s\n",
		r.firstTouchA, r.firstTouchB, r.firstTouchBoth, r.touchStepsA, r.touchStepsB, r.speedA / std::max(1.0, r.stepsTotal), r.speedB / std::max(1.0, r.stepsTotal),
		r.boostA / std::max(1.0, r.stepsTotal), r.boostB / std::max(1.0, r.stepsTotal), r.seconds / n);
	return 0;
}
