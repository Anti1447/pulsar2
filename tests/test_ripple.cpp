#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/RippleOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/DecimatedOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/MatchLoop.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/NextoOpponent.h"

#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace GGL;
using namespace RLGC;

// Parity of the Ripple port with the original Python code. GGL_RIPPLE_PARITY = a file from tools/ripple_parity.py
// (skipped without it). Every observation tensor and applied action is compared; "others" rows are compared as a set,
// ball predictions (a different RocketSim version simulates them) are reported separately.
TEST(Ripple_port_matches_the_original_observations) {
	const char* file = std::getenv("GGL_RIPPLE_PARITY");
	if (!file || !file[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	nlohmann::json j;
	{ std::ifstream in(file); CHECK(in.good()); in >> j; }

	RippleOpponent bot("", torch::Device(torch::kCPU));
	CHECK_EQ(bot.Table().size(), j["table"].size());
	float tableDiff = 0;
	for (size_t i = 0; i < bot.Table().size(); i++)
		for (int d = 0; d < 8; d++)
			tableDiff = std::max(tableDiff, std::abs(bot.Table()[i][d] - j["table"][i][d].get<float>()));
	CHECK(tableDiff < 1e-4f);

	float dMain = 0, dOthers = 0, dActions = 0, dBoosts = 0, dApplied = 0, dBallNow = 0;
	std::vector<float> dBallLater;
	int steps = 0, arena = 0;
	int mainBad[32] = {};
	for (auto& ep : j["episodes"]) {
		const int team = ep["controlled"];
		uint64_t tick = 1000;
		bool first = true;
		for (auto& s : ep["steps"]) {
			GameState gs;
			gs.lastTickCount = tick += 4;
			for (auto& p : s["players"]) {
				Player pl;
				auto vec = [&](const char* k) { return Vec(p[k][0].get<float>(), p[k][1].get<float>(), p[k][2].get<float>()); };
				pl.pos = vec("pos"); pl.vel = vec("vel"); pl.angVel = vec("ang");
				pl.rotMat = Angle(p["pyr"][1].get<float>(), p["pyr"][0].get<float>(), p["pyr"][2].get<float>()).ToRotMat();
				pl.team = p["team"].get<int>() == 1 ? Team::ORANGE : Team::BLUE;
				pl.isOnGround = p["ground"]; pl.hasJumped = p["has_jumped"]; pl.hasDoubleJumped = p["has_dj"]; pl.hasFlipped = p["has_flipped"];
				pl.airTimeSinceJump = p["air_since"]; pl.isDemoed = p["demoed"]; pl.boost = p["boost"];
				gs.players.push_back(pl);
			}
			auto bv = [&](int k) { return Vec(s["ball"][k][0].get<float>(), s["ball"][k][1].get<float>(), s["ball"][k][2].get<float>()); };
			gs.ball.pos = bv(0); gs.ball.vel = bv(1); gs.ball.angVel = bv(2);
			for (int b = 0; b < 34; b++) gs.boostPads[b] = s["pads"][b];

			std::vector<int> controlled;
			for (int i = 0; i < team; i++) controlled.push_back(i);
			std::vector<RippleOpponent::Obs> obs(team);
			bot.Observe(arena, gs, controlled, first, obs.data());
			first = false;
			steps++;
			for (int v = 0; v < team; v++) {
				for (int d = 0; d < 32; d++) {
					const float diff = std::abs(obs[v].main[d] - s["main"][v][d].get<float>());
					if (diff > 1e-3f) mainBad[d]++;
					dMain = std::max(dMain, diff);
				}
				for (int r = 0; r < 5; r++) { // each of our rows must exist in the original, and the other way round
					float best = 1e9f, back = 1e9f;
					for (int q = 0; q < 5; q++) {
						float a = 0, c = 0;
						for (int d = 0; d < 21; d++) {
							a = std::max(a, std::abs(obs[v].others[r][d] - s["others"][v][q][d].get<float>()));
							c = std::max(c, std::abs(obs[v].others[q][d] - s["others"][v][r][d].get<float>()));
						}
						best = std::min(best, a); back = std::min(back, c);
					}
					dOthers = std::max({ dOthers, best, back });
				}
				for (int k = 0; k < 6; k++)
					for (int d = 0; d < 9; d++) {
						const float diff = std::abs(obs[v].ball[k][d] - s["balls"][v][k][d].get<float>());
						if (k == 0) dBallNow = std::max(dBallNow, diff);
						else if (d < 3) dBallLater.push_back(diff * 2300);
					}
				for (int q = 0; q < 6; q++)
					for (int d = 0; d < 8; d++) dActions = std::max(dActions, std::abs(obs[v].actions[q][d] - s["actions"][v][q][d].get<float>()));
				for (int p = 0; p < 34; p++)
					for (int d = 0; d < 5; d++) dBoosts = std::max(dBoosts, std::abs(obs[v].boosts[p][d] - s["boosts"][v][p][d].get<float>()));
			}
			for (int v = 0; v < team; v++) {
				const auto row = bot.Choose(arena, v, s["choice"][v]);
				for (int d = 0; d < 8; d++) dApplied = std::max(dApplied, std::abs(row[d] - s["applied"][v][d].get<float>()));
			}
		}
		arena++;
	}
	for (int d = 0; d < 32; d++)
		if (mainBad[d]) std::printf("RIPPLE main feature %d differs in %d cases\n", d, mainBad[d]);
	std::sort(dBallLater.begin(), dBallLater.end());
	auto q = [&](double f) { return dBallLater.empty() ? 0.f : dBallLater[(size_t)(f * (dBallLater.size() - 1))]; };
	std::printf("RIPPLE parity over %d steps: max |diff| table %.2g, main %.2g, others %.2g, actions %.2g, boosts %.2g, applied %.2g, ball now %.2g\n",
		steps, tableDiff, dMain, dOthers, dActions, dBoosts, dApplied, dBallNow);
	std::printf("RIPPLE predicted ball position error (uu, other RocketSim version): median %.2f, p90 %.2f, p99 %.2f, max %.1f\n", q(.5), q(.9), q(.99), q(1));
	CHECK(dMain < 1e-3f);
	CHECK(dOthers < 1e-3f);
	CHECK(dActions < 1e-4f);
	CHECK(dBoosts < 1e-3f);
	CHECK(dApplied < 1e-4f);
	CHECK(dBallNow < 1e-4f);
	CHECK(q(.5) < 5.f);
}

// Plays the port against other bots (CPU, read only). GGL_RIPPLE_MODEL = ripple-v1.1.pt; GGL_RIPPLE_PULSAR3 = a Pulsar3
// checkpoint folder; GGL_RIPPLE_NEXTO = nexto-model.pt (both optional); GGL_RIPPLE_GAMES (default 96); GGL_RIPPLE_MODES ("1").
TEST(Ripple_plays_matches) {
	const char* model = std::getenv("GGL_RIPPLE_MODEL");
	if (!model || !model[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	const int games = std::getenv("GGL_RIPPLE_GAMES") ? std::atoi(std::getenv("GGL_RIPPLE_GAMES")) : 96;
	const std::string modes = std::getenv("GGL_RIPPLE_MODES") ? std::getenv("GGL_RIPPLE_MODES") : "1";
	const torch::Device cpu(torch::kCPU);
	RippleOpponent ripple(model, cpu);

	std::vector<std::shared_ptr<ExternalOpponent>> others;
	others.push_back(std::make_shared<RippleOpponent>(model, cpu));
	others.back()->name = "Ripple(copy)";
	if (const char* p = std::getenv("GGL_RIPPLE_PULSAR3"); p && p[0]) {
		others.push_back(std::make_shared<GGLBotOpponent>(GGLBotKind::PULSAR2, p, cpu));
		others.back()->name = "Pulsar3";
	}
	if (const char* p = std::getenv("GGL_RIPPLE_NEXTO"); p && p[0])
		others.push_back(std::make_shared<DecimatedOpponent>(std::make_shared<NextoOpponent>(p, cpu), 4, 0, 8, 4));

	for (char mc : modes) {
		static int s_team;
		s_team = mc - '0';
		EnvSetConfig cfg = {};
		cfg.numArenas = games;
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
			r.terminalConditions = { new NoTouchCondition(30), new GoalScoreCondition() };
			r.rewards = { { new TimeCostReward(), 1.f } };
			return r;
		};
		EnvSet env(cfg);
		for (auto& other : others) {
			ripple.temperature = other->temperature = 0.f;
			torch::manual_seed(5);
			ScopedRandSeed seed(123);
			MatchConfig match;
			match.playersPerTeam = s_team;
			match.maxSeconds = 120;
			match.alternateSides = true;
			const MatchResult r = PlayMatch(env, ripple, *other, games, match);
			const double steps = std::max(1.0, r.stepsTotal);
			std::printf("MATCH %dv%d Ripple vs %-12s games %d: Ripple wins %d, draws %d, losses %d | mean game %.1fs | speed %.0f vs %.0f | boost %.1f vs %.1f | touches %.0f vs %.0f | first touch %d vs %d (both %d)\n",
				s_team, s_team, other->name.c_str(), r.games, r.winsA, r.draws, r.winsB, r.seconds / r.games, r.speedA / steps, r.speedB / steps,
				r.boostA / steps, r.boostB / steps, r.touchStepsA, r.touchStepsB, r.firstTouchA, r.firstTouchB, r.firstTouchBoth);
			std::fflush(stdout);
			CHECK(r.touchStepsA > 0);
		}
	}
}
