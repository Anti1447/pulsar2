#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/NextoOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/DecimatedOpponent.h"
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

// Boost pad pickup diagnostic (2026-12-03, docs/PAD_PICKUP_DIAG.md): user says Pulsar3 is weak at picking up small (12) pads. Read only, CPU.
// Seeded mirrored random starts and kickoffs, argmax, against itself and Nexto. GGL_PAD_CKPT = checkpoint; GGL_PAD_MODES (default "123");
// GGL_PAD_OPPS (default "Self,Nexto"); GGL_PAD_GAMES (default 128); GGL_PAD_SECONDS (default 30).
// A "pass-by": a grounded car under 50 boost, faster than 500 uu/s, has an active small pad ahead (within 45 degrees of its velocity) inside 500 uu.
// It ends when that pad is taken, goes out of range or leaves the cone beyond 300 uu; we record whether this car took it and how close it came.
namespace {
	struct Side {
		double carSteps = 0, boost = 0, empty = 0, under30 = 0;
		double small = 0, big = 0, smallLow = 0, gainSmall = 0, gainBig = 0;
		double passes = 0, taken = 0, near = 0, wide = 0, lost = 0;
	};
	struct Pass { int pad = -1; float closest = 1e9f; };
}

TEST(PadPickupDiag) {
	const char* ckpt = std::getenv("GGL_PAD_CKPT");
	if (!ckpt || !ckpt[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	torch::set_num_threads(8);
	auto envs = [](const char* n, const char* d) { const char* v = std::getenv(n); return std::string(v && v[0] ? v : d); };
	const std::string modes = envs("GGL_PAD_MODES", "123"), opps = envs("GGL_PAD_OPPS", "Self,Nexto");
	const int games = std::stoi(envs("GGL_PAD_GAMES", "128"));
	const float seconds = std::stof(envs("GGL_PAD_SECONDS", "30"));
	const torch::Device cpu(torch::kCPU);
	GGLBotOpponent ours(GGLBotKind::PULSAR2, ckpt, cpu);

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
			if (name == "Nexto") bot = std::make_shared<DecimatedOpponent>(std::make_shared<NextoOpponent>("rlbot-run/nexto/nexto-model.pt", cpu), 4, 0, 8, 4);
			else if (name == "Self") bot = std::make_shared<GGLBotOpponent>(GGLBotKind::PULSAR2, ckpt, cpu);
			else continue;

			Side side[2];
			int wins = 0, losses = 0, draws = 0;
			for (int batch = 0; batch < 2; batch++) { // 0 = seeded random starts, 1 = kickoffs
				ours.temperature = bot->temperature = 0.f;
				for (int i = 0; i < games; i++)
					env.stateSetters[i] = { batch ? (StateSetter*)new KickoffState() : (StateSetter*)new SeededPairState(7100, i) };
				RocketSim::Math::GetRandEngine().seed(901 + batch);
				torch::manual_seed(901 + batch);

				const int maxSteps = (int)(seconds * 30);
				std::vector<int> steps(games, 0);
				std::vector<char> done(games, 0);
				std::vector<std::vector<bool>> pads(games);
				std::vector<float> lastBoost(games * s_team * 2, -1);
				std::vector<char> lastDemo(games * s_team * 2, 0);
				std::vector<Pass> pass(games * s_team * 2);

				MatchConfig m; m.playersPerTeam = s_team; m.maxSeconds = seconds; m.alternateSides = true;
				m.onStep = [&](EnvSet& e) {
					int base = 0;
					for (int a = 0; a < games; a++) {
						const GameState& gs = e.state.gameStates[a];
						const int first = base; base += (int)gs.players.size();
						if (done[a]) continue;
						const int st = ++steps[a];
						if (e.state.terminals[a] || st >= maxSteps) { done[a] = 1; continue; }
						const int usTeam = a % 2;
						// which car took each pad that went inactive this step
						std::vector<int> takenBy(CommonValues::BOOST_LOCATIONS_AMOUNT, -1);
						if (!pads[a].empty())
							for (int k = 0; k < CommonValues::BOOST_LOCATIONS_AMOUNT; k++) {
								if (!(pads[a][k] && !gs.boostPads[k])) continue;
								const Vec pp = CommonValues::BOOST_LOCATIONS[k];
								float bd = 350.f; int who = -1;
								for (int p = 0; p < (int)gs.players.size(); p++) {
									const Player& pl = gs.players[p];
									const float d = pl.pos.Dist2D(pp);
									if (!pl.isDemoed && pl.pos.z < 300 && d < bd) { bd = d; who = p; }
								}
								takenBy[k] = who;
							}
						for (int p = 0; p < (int)gs.players.size(); p++) {
							const Player& pl = gs.players[p];
							Side& d = side[(int)pl.team == usTeam ? 0 : 1];
							const int g = first + p;
							Pass& ps = pass[g];
							if (pl.isDemoed || lastDemo[g]) { ps = Pass(); lastBoost[g] = pl.boost; lastDemo[g] = pl.isDemoed; continue; }
							d.carSteps++; d.boost += pl.boost; d.empty += pl.boost < 1; d.under30 += pl.boost < 30;
							const float before = lastBoost[g];
							float gain = before >= 0 ? std::max(pl.boost - before, 0.f) : 0.f;
							for (int k = 0; k < CommonValues::BOOST_LOCATIONS_AMOUNT; k++) {
								if (takenBy[k] != p) continue;
								const bool big = CommonValues::BOOST_LOCATIONS[k].z > 72.f;
								if (big) { d.big++; d.gainBig += gain; }
								else { d.small++; d.gainSmall += gain; d.smallLow += before >= 0 && before < 30; }
								gain = 0;
							}
							if (ps.pad >= 0) {
								const Vec pp = CommonValues::BOOST_LOCATIONS[ps.pad];
								const float dist = pl.pos.Dist2D(pp);
								ps.closest = std::min(ps.closest, dist);
								if (takenBy[ps.pad] == p) { d.passes++; d.taken++; ps = Pass(); }
								else if (!gs.boostPads[ps.pad]) { d.passes++; d.lost++; ps = Pass(); }
								else {
									Vec to = pp - pl.pos; to.z = 0;
									Vec v = pl.vel; v.z = 0;
									const bool ahead = v.Length() > 1 && to.Length() > 1 && v.Dot(to) / (v.Length() * to.Length()) > 0.707f;
									if (dist > 600 || (!ahead && dist > 300)) {
										d.passes++; (ps.closest < 300 ? d.near : d.wide)++; ps = Pass();
									}
								}
							}
							if (ps.pad < 0 && pl.isOnGround && pl.pos.z < 60 && pl.boost < 50) {
								Vec v = pl.vel; v.z = 0;
								if (v.Length() > 500) {
									float bd = 500.f; int pick = -1;
									for (int k = 0; k < CommonValues::BOOST_LOCATIONS_AMOUNT; k++) {
										const Vec pp = CommonValues::BOOST_LOCATIONS[k];
										if (pp.z > 72.f || !gs.boostPads[k]) continue;
										Vec to = pp - pl.pos; to.z = 0;
										const float dist = to.Length();
										if (dist > 200 && dist < bd && v.Dot(to) / (v.Length() * dist) > 0.707f) { bd = dist; pick = k; }
									}
									if (pick >= 0) ps = { pick, bd };
								}
							}
							lastBoost[g] = pl.boost; lastDemo[g] = 0;
						}
						pads[a].assign(gs.boostPads.begin(), gs.boostPads.end());
					}
				};
				MatchResult res = PlayMatch(env, ours, *bot, games, m);
				wins += res.winsA; losses += res.winsB; draws += res.draws;
			}
			std::printf("PAD %dv%d vs %s: Pulsar3 %dW %dL %dD\n", s_team, s_team, name.c_str(), wins, losses, draws);
			for (int s = 0; s < 2; s++) {
				const Side& d = side[s];
				const double n = std::max(d.carSteps, 1.0), min = n / 30.0 / 60.0, p = std::max(d.passes, 1.0);
				std::printf("PADROW,%d,%s,%s,boost=%.1f,empty%%=%.1f,under30%%=%.1f,small/min=%.2f,smallLow/lowMin=%.2f,big/min=%.2f,gainSmall/min=%.0f,gainBig/min=%.0f,passes/lowMin=%.1f,taken%%=%.1f,near%%=%.1f,wide%%=%.1f,lostToOther%%=%.1f\n",
					s_team, name.c_str(), s == 0 ? "Pulsar3" : (name == "Self" ? "Pulsar3(other)" : "Nexto"),
					d.boost / n, 100 * d.empty / n, 100 * d.under30 / n, d.small / min, d.smallLow / std::max(d.under30 / n * min, 1e-6), d.big / min,
					d.gainSmall / min, d.gainBig / min, d.passes / std::max(d.under30 / n * min, 1e-6), 100 * d.taken / p, 100 * d.near / p, 100 * d.wide / p, 100 * d.lost / p);
			}
			std::fflush(stdout);
		}
	}
}
