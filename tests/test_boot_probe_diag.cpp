#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/MatchLoop.h"

#include <RLGymCPP/EnvSet/EnvSet.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/StateSetters/ProbeBallState.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>

#include <cstdio>
#include <algorithm>
#include <filesystem>

using namespace RLGC;
using namespace GGL;

// Boot sanity probe diagnostic (2026-12-04, docs/ZERO_BOOST_RESET_PLAN.md incident): the probe (1v1 self-play, 3 kickoffs of 8 s, pass = a touch in 2)
// rejected checkpoints that play normally. Same question through the normal EnvSet over many kickoffs: how often is the ball touched within 8 s? Read only, CPU.
//   GGL_BP_START = kickoff (default) | probe (ProbeBallState, what the boot probe uses now); GGL_BP_NET = loaded (default) | uniform (all logits 0) |
//   fresh (every weight redrawn at its own scale) | noisy (weights + 1 std of noise). Calibration of the pass threshold.
//   GGL_BP_CKPT = checkpoint copy; GGL_BP_GAMES (default 128); GGL_BP_SECONDS (default 8).
TEST(BootProbeDiag) {
	const char* ckpt = std::getenv("GGL_BP_CKPT");
	if (!ckpt || !ckpt[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	torch::set_num_threads(4);
	const char* g = std::getenv("GGL_BP_GAMES");
	const int games = g && g[0] ? std::stoi(g) : 128;
	const char* sc = std::getenv("GGL_BP_SECONDS");
	const float seconds = sc && sc[0] ? std::stof(sc) : 8.f;
	const torch::Device cpu(torch::kCPU);
	GGLBotOpponent a(GGLBotKind::PULSAR2, ckpt, cpu), b(GGLBotKind::PULSAR2, ckpt, cpu);

	EnvSetConfig cfg = {};
	cfg.numArenas = games; cfg.tickSkip = 4; cfg.actionDelay = 0; cfg.saveRewards = false;
	cfg.envCreateFn = [](int) {
		EnvCreateResult r = {};
		r.arena = Arena::Create(GameMode::SOCCAR);
		r.arena->AddCar(Team::BLUE); r.arena->AddCar(Team::ORANGE);
		r.actionParser = new DefaultAction();
		r.obsBuilder = new AdvancedObsPadded(3, true, 8);
		r.stateSetter = new KickoffState();
		r.terminalConditions = { new NoTouchCondition(20), new GoalScoreCondition() };
		r.rewards = { { new TimeCostReward(), 1.f } };
		return r;
	};
	EnvSet env(cfg);
	const char* startE = std::getenv("GGL_BP_START");
	const bool probeStart = startE && std::string(startE) == "probe";
	const char* netE = std::getenv("GGL_BP_NET");
	const std::string net = netE && netE[0] ? netE : "loaded";
	if (net != "loaded") {
		torch::NoGradGuard ng;
		torch::manual_seed(77);
		for (GGLBotOpponent* bot : { &a, &b }) {
			torch::manual_seed(77);
			for (auto& kv : bot->models.map) {
				auto params = kv.second->parameters();
				for (size_t i = 0; i < params.size(); i++) {
					torch::Tensor p = params[i];
					if (net == "uniform") { if (kv.first == "policy" && i + 2 >= params.size()) p.zero_(); }
					else if (p.numel() > 1 && p.dim() > 1) {
						const float sd = p.std().item<float>();
						if (net == "fresh") p.normal_(0, sd);
						else p.add_(torch::randn_like(p) * sd);
					} else if (net == "fresh") p.zero_().add_(kv.second->parameters()[i].dim() == 1 && i % 2 == 0 ? 1.f : 0.f);
				}
			}
		}
	}
	std::printf("BP start %s, net %s, models:", probeStart ? "probe" : "kickoff", net.c_str());
	for (auto& kv : a.models.map) std::printf(" %s(%d)", kv.first.c_str(), (int)kv.second->parameters().size());
	std::printf("\n");

	for (float temp : { 1.f, 0.f }) {
		a.temperature = b.temperature = temp;
		if (probeStart)
			for (int i = 0; i < games; i++)
				env.stateSetters[i] = { (StateSetter*)new ProbeBallState(i) };
		RocketSim::Math::GetRandEngine().seed(901);
		torch::manual_seed(901);
		std::vector<int> steps(games, 0), first(games, -1);
		std::vector<char> done(games, 0);
		MatchConfig m; m.playersPerTeam = 1; m.maxSeconds = seconds; m.alternateSides = true;
		m.onStep = [&](EnvSet& e) {
			for (int i = 0; i < games; i++) {
				if (done[i]) continue;
				const int st = ++steps[i];
				for (const Player& pl : e.state.gameStates[i].players)
					if (pl.ballTouchedStep && first[i] < 0) first[i] = st;
				if (e.state.terminals[i] || st >= (int)(seconds * 30)) done[i] = 1;
			}
		};
		PlayMatch(env, a, b, games, m);
		std::vector<float> t;
		for (int s : first) if (s > 0) t.push_back(s / 30.f);
		std::sort(t.begin(), t.end());
		const double p = (double)t.size() / games;
		std::printf("BP temp %.0f: touch within %.1f s %d/%d (%.0f%%), median first touch %.2f s, chance a 3-kickoff probe passes %.0f%%\n",
			temp, seconds, (int)t.size(), games, 100 * p, t.empty() ? 0.f : t[t.size() / 2], 100 * (p * p * (3 - 2 * p)));
	}
}
