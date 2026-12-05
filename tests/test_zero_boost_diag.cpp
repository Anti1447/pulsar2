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

// Zero-boost diagnostic (2026-12-03, docs/ZERO_BOOST_DIAG.md): user saw Pulsar3 in 3v3 "freak out and stop playing" when all cars have 0 boost.
// Same seeded random starts under different boost rules; behaviour of each side measured. Read only, CPU.
//   GGL_ZB_CKPT = Pulsar3 checkpoint copy; GGL_ZB_MODES (default "3"); GGL_ZB_OPPS (default "Self,Nexto"); GGL_ZB_GAMES (default 64);
//   GGL_ZB_SECONDS (default 30).
namespace {
	struct Side {
		double carSteps = 0, speed = 0, slow = 0, toBall = 0, air = 0, onBadSide = 0, jump = 0, change = 0, boostBtn = 0, reverse = 0, idle = 0, boost = 0, touch = 0;
		double teamSteps = 0, nearToBall = 0, nobody = 0, nearDist = 0;
		double windows = 0, deadWindows = 0; // 2 s windows in which no car of the team ever closed on the ball faster than 300 uu/s
	};
}

TEST(ZeroBoostDiag) {
	const char* ckpt = std::getenv("GGL_ZB_CKPT");
	if (!ckpt || !ckpt[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	torch::set_num_threads(8);
	auto envs = [](const char* n, const char* d) { const char* v = std::getenv(n); return std::string(v && v[0] ? v : d); };
	const std::string modes = envs("GGL_ZB_MODES", "3"), opps = envs("GGL_ZB_OPPS", "Self,Nexto");
	const int games = std::stoi(envs("GGL_ZB_GAMES", "64"));
	const float seconds = std::stof(envs("GGL_ZB_SECONDS", "30"));
	const torch::Device cpu(torch::kCPU);
	GGLBotOpponent ours(GGLBotKind::PULSAR2, ckpt, cpu);

	// rule: the level Pulsar3's team and the other team are held at (-1 = left alone), and whether it is only set at the start
	struct Cond { const char* name; float us, them; bool startOnly; };
	const Cond conds[] = { { "normal boost", -1, -1, false }, { "all held at 0", 0, 0, false }, { "all start at 0", 0, 0, true },
		{ "only Pulsar3 team held at 0", 0, -1, false }, { "all held at 12", 12, 12, false }, { "all held at 50", 50, 50, false },
		// 2026-12-04 (user): "panics when the opponents have boost while pulsar3's team is very low"; last one is the mirror control
		{ "Pulsar3 held at 0, other held at 100", 0, 100, false }, { "Pulsar3 held at 12, other held at 100", 12, 100, false },
		{ "Pulsar3 starts at 0, other starts at 100", 0, 100, true }, { "Pulsar3 held at 100, other held at 0", 100, 0, false } };
	// GGL_ZB_CONDS: comma list of condition indices (default all)
	const std::string pick = "," + envs("GGL_ZB_CONDS", "0,1,2,3,4,5,6,7,8,9") + ",";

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

			for (const Cond& c : conds) {
				if (pick.find("," + std::to_string(&c - conds) + ",") == std::string::npos) continue;
				ours.temperature = bot->temperature = 0.f;
				for (int i = 0; i < games; i++)
					env.stateSetters[i] = { (StateSetter*)new SeededPairState(7100, i) };
				RocketSim::Math::GetRandEngine().seed(901);
				torch::manual_seed(901);

				const int maxSteps = (int)(seconds * 30);
				std::vector<int> steps(games, 0);
				std::vector<char> done(games, 0);
				Side side[2];
				std::vector<Action> last(games * s_team * 2);
				std::vector<std::array<int, 2>> win(games, { 0, 0 });
				std::vector<std::array<char, 2>> closed(games, { 0, 0 });

				auto hold = [&](EnvSet& e, int a) {
					const int usTeam = a % 2;
					for (Car* car : e.arenas[a]->_cars) {
						const float level = (int)car->team == usTeam ? c.us : c.them;
						if (level < 0) continue;
						CarState cs = car->GetState();
						if (fabsf(cs.boost - level) > 0.01f) { cs.boost = level; car->SetState(cs); }
					}
					for (Player& pl : e.state.gameStates[a].players) {
						const float level = (int)pl.team == usTeam ? c.us : c.them;
						if (level >= 0) pl.boost = level;
					}
				};

				MatchConfig m; m.playersPerTeam = s_team; m.maxSeconds = seconds; m.alternateSides = true;
				m.onStep = [&](EnvSet& e) {
					int base = 0;
					for (int a = 0; a < games; a++) {
						GameState& gs = e.state.gameStates[a];
						const int first = base; base += (int)gs.players.size();
						if (done[a]) continue;
						const int st = ++steps[a];
						if (e.state.terminals[a] || st >= maxSteps) { done[a] = 1; continue; }
						// the first step has already run from the setter's boost, so the hold applies from here on (start-only: once)
						if ((c.us >= 0 || c.them >= 0) && (!c.startOnly || st == 1)) hold(e, a);
						if (st <= 15) continue; // first half second: starts are still the setter's
						const int usTeam = a % 2;
						double best[2] = { -1e9, -1e9 }, nd[2] = { 1e9, 1e9 };
						for (int p = 0; p < (int)gs.players.size(); p++) {
							const Player& pl = gs.players[p];
							const int s = (int)pl.team == usTeam ? 0 : 1;
							Side& d = side[s];
							const Action act = pl.prevAction;
							Action& prev = last[first + p];
							if (!pl.isDemoed) {
								const Vec to = gs.ball.pos - pl.pos;
								const float dist = to.Length();
								const float tb = dist > 1 ? pl.vel.Dot(to) / dist : 0.f;
								d.carSteps++;
								d.speed += pl.vel.Length(); d.slow += pl.vel.Length() < 300; d.toBall += tb;
								d.air += !pl.isOnGround; d.onBadSide += pl.rotMat.up.z < 0.3f && pl.pos.z < 60;
								d.jump += act.jump > 0.5f && prev.jump <= 0.5f;
								d.boostBtn += act.boost > 0.5f; d.reverse += act.throttle < -0.5f;
								d.idle += fabsf(act.throttle) < 0.5f && act.boost < 0.5f;
								d.change += fabsf(act.throttle - prev.throttle) > 0.1f || fabsf(act.steer - prev.steer) > 0.1f || fabsf(act.pitch - prev.pitch) > 0.1f
									|| fabsf(act.yaw - prev.yaw) > 0.1f || fabsf(act.roll - prev.roll) > 0.1f || act.jump != prev.jump || act.handbrake != prev.handbrake;
								d.boost += pl.boost; d.touch += pl.ballTouchedStep;
								best[s] = std::max(best[s], (double)tb); nd[s] = std::min(nd[s], (double)dist);
							}
							prev = act;
						}
						for (int s = 0; s < 2; s++) {
							if (nd[s] > 1e8) continue;
							side[s].teamSteps++; side[s].nearToBall += best[s]; side[s].nobody += best[s] < 300; side[s].nearDist += nd[s];
							closed[a][s] |= best[s] >= 300;
							if (++win[a][s] == 60) { side[s].windows++; side[s].deadWindows += !closed[a][s]; win[a][s] = 0; closed[a][s] = 0; }
						}
					}
				};
				MatchResult res = PlayMatch(env, ours, *bot, games, m);
				std::printf("ZB %dv%d vs %s | %s | Pulsar3 %dW %dL %dD, mean game %.1f s\n", s_team, s_team, name.c_str(), c.name, res.winsA, res.winsB, res.draws, res.seconds / games);
				for (int s = 0; s < 2; s++) {
					const Side& d = side[s];
					const double n = std::max(d.carSteps, 1.0), t = std::max(d.teamSteps, 1.0), sec = n / 30.0;
					std::printf("ZBROW,%d,%s,%s,%s,boost=%.1f,speed=%.0f,slow%%=%.1f,toBall=%.0f,nearToBall=%.0f,nobody%%=%.1f,dead2s%%=%.1f,nearDist=%.0f,touch/car/min=%.2f,air%%=%.1f,tipped%%=%.1f,jumps/s=%.2f,actchange%%=%.1f,boostbtn%%=%.1f,reverse%%=%.1f,idle%%=%.1f\n",
						s_team, name.c_str(), c.name, s == 0 ? "Pulsar3" : (name == "Self" ? "Pulsar3(other)" : "Nexto"),
						d.boost / n, d.speed / n, 100 * d.slow / n, d.toBall / n, d.nearToBall / t, 100 * d.nobody / t, 100 * d.deadWindows / std::max(d.windows, 1.0),
						d.nearDist / t, d.touch / sec * 60, 100 * d.air / n, 100 * d.onBadSide / n, d.jump / sec, 100 * d.change / n, 100 * d.boostBtn / n, 100 * d.reverse / n, 100 * d.idle / n);
				}
				std::fflush(stdout);
			}
		}
	}
}
