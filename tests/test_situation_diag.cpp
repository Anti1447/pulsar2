#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/NextoOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/RippleOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/FuryOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/DecimatedOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/MatchLoop.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/PPO/PPOLearner.h"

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

// Situation diagnostic (2026-12-03, docs/SITUATION_DIAG.md): which situations do we lose or misjudge? Read only, CPU.
//   GGL_DIAG_CKPT = Pulsar3 checkpoint copy; GGL_DIAG_OUT = CSV (appended); GGL_DIAG_MODES (default "123");
//   GGL_DIAG_OPPS = comma list (default all); GGL_DIAG_GAMES = games per batch (default 128).
namespace {
	// Bit per situation, in the team's own frame (it attacks +y)
	uint32_t SituationTags(const GameState& gs, Team team) {
		const float s = team == Team::BLUE ? 1.f : -1.f;
		const Vec b(gs.ball.pos.x * s, gs.ball.pos.y * s, gs.ball.pos.z);
		const float vy = gs.ball.vel.y * s;
		uint32_t t = 0;
		auto set = [&](int bit, bool v) { if (v) t |= 1u << bit; };
		set(0, b.y < -1700); set(1, fabsf(b.y) <= 1700); set(2, b.y > 1700);
		set(3, b.y < 0 && vy < -700); set(4, b.y > 0 && vy > 700);
		set(5, b.z > 600);
		set(6, (fabsf(b.x) > 3400 || fabsf(b.y) > 4400) && b.z > 200);
		float ours = 1e9f, theirs = 1e9f, boost = 0; int n = 0, goalSide = 0; bool nearAir = false, demo = false;
		std::vector<Vec> mates;
		for (const Player& p : gs.players) {
			const float d = p.pos.Dist(gs.ball.pos);
			if (p.team != team) { if (!p.isDemoed) theirs = std::min(theirs, d); continue; }
			n++; boost += p.boost;
			if (p.isDemoed) { demo = true; continue; }
			if (p.pos.y * s < b.y) goalSide++;
			if (d < ours) { ours = d; nearAir = !p.isOnGround && p.pos.z > 150; }
			mates.push_back(p.pos);
		}
		boost /= std::max(n, 1);
		set(7, goalSide == 0);
		set(8, theirs < ours - 500); set(9, ours < theirs - 500);
		set(10, boost < 20); set(11, boost > 60);
		set(12, nearAir); set(13, demo);
		set(14, fabsf(b.x) < 10 && fabsf(b.y) < 10 && gs.ball.vel.Length() < 10);
		bool bunched = false;
		for (size_t i = 0; i < mates.size(); i++)
			for (size_t j = i + 1; j < mates.size(); j++)
				bunched |= mates[i].Dist(mates[j]) < 600;
		set(15, bunched);
		set(16, b.y < -1700 && goalSide == 0);
		set(17, b.z > 600 && theirs < ours - 500);
		return t;
	}

	struct ValueNets {
		ModelSet models;
		ValueNets(const std::filesystem::path& folder) {
			PartialModelConfig sh, pol, crit, trunk;
			sh.layerSizes = { 1152, 1152 }; pol.layerSizes = { 1024, 1024, 1024, 1024 };
			crit.layerSizes = trunk.layerSizes = { 1280, 1280, 1280, 1280 };
			for (PartialModelConfig* c : { &sh, &pol, &crit, &trunk }) {
				c->activationType = ModelActivationType::GELU; c->addLayerNorm = true; c->addResiduals = true;
			}
			sh.addOutputLayer = trunk.addOutputLayer = false;
			const torch::Device cpu(torch::kCPU);
			PPOLearner::MakeModels(true, 278, 90, sh, pol, crit, trunk, cpu, models);
			ModelConfig gc = models["critic"]->config;
			models.Add(new Model("goal_critic", gc, cpu));
			ModelConfig gs = gc; gs.layerSizes = { 1280, 1280 };
			models.Add(new Model("goal_critic_short", gs, cpu));
			models.Load(folder, false, false);
		}
		~ValueNets() { for (Model* m : models) delete m; }
		// [N,3] main, short goal, long goal
		torch::Tensor Eval(torch::Tensor obs) {
			torch::NoGradGuard ng;
			auto h = models["critic_trunk"]->Forward(models["shared_head"]->Forward(obs, false), false);
			return torch::stack({ models["critic"]->Forward(h, false).flatten(), models["goal_critic_short"]->Forward(h, false).flatten(),
				models["goal_critic"]->Forward(h, false).flatten() }, 1).to(torch::kFloat32).contiguous();
		}
	};

	struct Snap { int step; uint32_t tags[2]; float v[3]; };
}

TEST(SituationDiag) {
	const char* ckpt = std::getenv("GGL_DIAG_CKPT");
	const char* out = std::getenv("GGL_DIAG_OUT");
	if (!ckpt || !ckpt[0] || !out || !out[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	torch::set_num_threads(4);
	const char* me = std::getenv("GGL_DIAG_MODES");
	const std::string modes = me ? me : "123";
	const char* oe = std::getenv("GGL_DIAG_OPPS");
	const std::string opps = oe ? oe : "Nexto,GalactusV2,ChronosV2,Pulsar2,Ripple,Fury,Self";
	const char* ge = std::getenv("GGL_DIAG_GAMES");
	const int games = ge ? std::stoi(ge) : 128;
	const torch::Device cpu(torch::kCPU);
	ValueNets values(ckpt);
	GGLBotOpponent ours(GGLBotKind::PULSAR2, ckpt, cpu);
	ours.name = "Pulsar3";

	FILE* f = std::fopen(out, "a");
	CHECK(f != nullptr);
	const double gamma = 0.99846;
	const int window = 450, every = 30, maxSteps = 1800; // 30 Hz: 15 s, 1 s, 60 s

	for (char mc : modes) {
		static int s_team; s_team = mc - '0';
		EnvSetConfig cfg = {};
		cfg.numArenas = games; cfg.tickSkip = 4; cfg.actionDelay = 0; cfg.saveRewards = false;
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

		size_t at = 0;
		while (at < opps.size()) {
			size_t comma = opps.find(',', at); if (comma == std::string::npos) comma = opps.size();
			const std::string name = opps.substr(at, comma - at); at = comma + 1;
			std::shared_ptr<ExternalOpponent> bot;
			auto dec = [](std::shared_ptr<ExternalOpponent> b) { return std::shared_ptr<ExternalOpponent>(std::make_shared<DecimatedOpponent>(b, 4, 0, 8, 4)); };
			if (name == "Nexto") bot = dec(std::make_shared<NextoOpponent>("rlbot-run/nexto/nexto-model.pt", cpu));
			else if (name == "GalactusV2") bot = dec(std::make_shared<GGLBotOpponent>(GGLBotKind::GALACTUS_V2, "rlbot-run/galactus_v2", cpu));
			else if (name == "ChronosV2") bot = dec(std::make_shared<GGLBotOpponent>(GGLBotKind::CHRONOS_V2, "rlbot-run/chronos_v2", cpu));
			else if (name == "Pulsar2") bot = dec(std::make_shared<GGLBotOpponent>(GGLBotKind::PULSAR2, "rlbot-run/releases/v1.0.28/checkpoint", cpu));
			else if (name == "Fury") bot = dec(std::make_shared<FuryOpponent>("rlbot-run/fury", cpu));
			else if (name == "Ripple") bot = std::make_shared<RippleOpponent>("rlbot-run/ripple/ripple-v1.1.pt", cpu);
			else if (name == "Self") bot = std::make_shared<GGLBotOpponent>(GGLBotKind::PULSAR2, ckpt, cpu);
			else continue;

			for (int batch = 0; batch < 3; batch++) { // 0, 1 = seeded random starts; 2 = kickoffs. Argmax on both sides, like the gauntlet
				const bool kickoff = batch == 2;
				ours.temperature = bot->temperature = 0.f;
				for (int i = 0; i < games; i++)
					env.stateSetters[i] = { kickoff ? (StateSetter*)new KickoffState() : (StateSetter*)new SeededPairState(7000 + batch, i) };
				RocketSim::Math::GetRandEngine().seed(900 + batch);
				torch::manual_seed(900 + batch);

				std::vector<int> steps(games, 0), end(games, -1), result(games, 0);
				std::vector<std::vector<Snap>> snaps(games);
				MatchConfig m; m.playersPerTeam = s_team; m.maxSeconds = maxSteps / 30.f; m.alternateSides = true;
				m.onStep = [&](EnvSet& e) {
					std::vector<int64_t> rows; std::vector<int> arenaOf;
					int g = 0;
					for (int a = 0; a < games; a++) {
						const GameState& gs = e.state.gameStates[a];
						const int first = g; g += (int)gs.players.size();
						if (end[a] >= 0) continue;
						const int st = ++steps[a];
						const Team usTeam = (a % 2) ? Team::ORANGE : Team::BLUE;
						if (e.state.terminals[a] || st >= maxSteps) {
							end[a] = st;
							if (gs.goalScored) result[a] = (RS_TEAM_FROM_Y(gs.ball.pos.y) != usTeam) ? 1 : -1;
							continue;
						}
						if (st % every != 1) continue;
						Snap sn = {}; sn.step = st;
						sn.tags[0] = SituationTags(gs, usTeam);
						sn.tags[1] = SituationTags(gs, usTeam == Team::BLUE ? Team::ORANGE : Team::BLUE);
						snaps[a].push_back(sn);
						for (int p = 0; p < (int)gs.players.size(); p++)
							if (gs.players[p].team == usTeam) { rows.push_back(first + p); arenaOf.push_back(a); }
					}
					if (rows.empty()) return;
					auto obs = DIMLIST2_TO_TENSOR<float>(e.state.obs).index_select(0, torch::tensor(rows));
					auto v = values.Eval(obs);
					auto acc = v.accessor<float, 2>();
					for (size_t r = 0; r < rows.size(); r++)
						for (int k = 0; k < 3; k++)
							snaps[arenaOf[r]].back().v[k] += acc[r][k] / s_team;
				};
				MatchResult res = PlayMatch(env, ours, *bot, games, m);
				for (int a = 0; a < games; a++) {
					const int len = end[a] >= 0 ? end[a] : steps[a];
					const bool capped = result[a] == 0 && len >= maxSteps;
					for (const Snap& sn : snaps[a]) {
						const int left = len - sn.step;
						if (capped && left < window) continue;
						const int y = (result[a] != 0 && left <= window) ? result[a] : 0;
						const double yd = result[a] * std::pow(gamma, left);
						std::fprintf(f, "%s,%d,%d,%d,%u,%u,%d,%.5f,%.5f,%.5f,%.5f\n", name.c_str(), s_team, batch, a, sn.tags[0], sn.tags[1], y, yd,
							sn.v[0], sn.v[1], sn.v[2]);
					}
				}
				std::fflush(f);
				std::printf("DIAG %s %dv%d batch %d: %dW %dL %dD\n", name.c_str(), s_team, s_team, batch, res.winsA, res.winsB, res.draws);
				std::fflush(stdout);
			}
		}
	}
	std::fclose(f);
}
