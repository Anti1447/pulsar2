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
#include <deque>

using namespace RLGC;
using namespace GGL;

// Boost census (2026-12-04, docs/BOOST_CENSUS.md): where Pulsar3 and Nexto get and spend boost in the same head-to-head games. Read only, CPU.
// Seeded mirrored random starts + kickoffs, argmax by default. GGL_CENSUS_CKPT = checkpoint; GGL_CENSUS_MODES (default "123"); GGL_CENSUS_GAMES (128);
// GGL_CENSUS_SECONDS (30); GGL_CENSUS_TEMP (0). Spend = boost drop over a 30 Hz step (a pickup in the same step hides it).
// "to touch" = spent in the 2 s before that car's next touch. A pad pass-by is defined as in PadPickupDiag.
namespace {
	struct Side {
		double carSteps = 0, boost = 0, empty = 0, under12 = 0, over80 = 0;
		double spent = 0, sTop = 0, sFlip = 0, sAir = 0, sAirTouch = 0, sGround = 0, sGroundTouch = 0, sFar = 0, sFast = 0;
		double small = 0, big = 0, gain = 0, overfill = 0, bigOver70 = 0;
		double stLow = 0, stMid = 0, stHigh = 0, flLow = 0, flMid = 0, flHigh = 0;
		double emptyRuns = 0, emptySteps = 0, speedLow = 0, nLow = 0, speedHigh = 0, nHigh = 0;
		double passes = 0, taken = 0, near = 0, wide = 0, lost = 0, touches = 0;
	};
	struct Pass { int pad = -1; float closest = 1e9f; };
	struct Spend { int step; float amt; bool air; };
	struct CarMem { float boost = -1; bool demo = false, flip = false, top = false; int emptySince = -1; Pass pass; std::deque<Spend> pend; };
}

TEST(BoostCensus) {
	const char* ckpt = std::getenv("GGL_CENSUS_CKPT");
	if (!ckpt || !ckpt[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	torch::set_num_threads(8);
	auto envs = [](const char* n, const char* d) { const char* v = std::getenv(n); return std::string(v && v[0] ? v : d); };
	const std::string modes = envs("GGL_CENSUS_MODES", "123");
	const int games = std::stoi(envs("GGL_CENSUS_GAMES", "128"));
	const float seconds = std::stof(envs("GGL_CENSUS_SECONDS", "30"));
	const float temp = std::stof(envs("GGL_CENSUS_TEMP", "0"));
	const torch::Device cpu(torch::kCPU);
	GGLBotOpponent ours(GGLBotKind::PULSAR2, ckpt, cpu);
	auto bot = std::make_shared<DecimatedOpponent>(std::make_shared<NextoOpponent>("rlbot-run/nexto/nexto-model.pt", cpu), 4, 0, 8, 4);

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
		Side side[2];
		int wins = 0, losses = 0, draws = 0;
		for (int batch = 0; batch < 2; batch++) {
			ours.temperature = bot->temperature = temp;
			for (int i = 0; i < games; i++)
				env.stateSetters[i] = { batch ? (StateSetter*)new KickoffState() : (StateSetter*)new SeededPairState(7100, i) };
			RocketSim::Math::GetRandEngine().seed(901 + batch);
			torch::manual_seed(901 + batch);
			const int maxSteps = (int)(seconds * 30);
			std::vector<int> steps(games, 0);
			std::vector<char> done(games, 0);
			std::vector<std::vector<bool>> pads(games);
			std::vector<CarMem> mem(games * s_team * 2);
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
					std::vector<int> takenBy(CommonValues::BOOST_LOCATIONS_AMOUNT, -1);
					if (!pads[a].empty())
						for (int k = 0; k < CommonValues::BOOST_LOCATIONS_AMOUNT; k++) {
							if (!(pads[a][k] && !gs.boostPads[k])) continue;
							float bd = 350.f; int who = -1;
							for (int p = 0; p < (int)gs.players.size(); p++) {
								const Player& pl = gs.players[p];
								const float d = pl.pos.Dist2D(CommonValues::BOOST_LOCATIONS[k]);
								if (!pl.isDemoed && pl.pos.z < 300 && d < bd) { bd = d; who = p; }
							}
							takenBy[k] = who;
						}
					for (int p = 0; p < (int)gs.players.size(); p++) {
						const Player& pl = gs.players[p];
						Side& d = side[(int)pl.team == usTeam ? 0 : 1];
						CarMem& c = mem[first + p];
						const bool top = pl.isOnGround && pl.vel.Length() >= 2290.f;
						if (pl.isDemoed || c.demo || c.boost < 0) { c = CarMem(); c.boost = pl.boost; c.demo = pl.isDemoed; c.flip = pl.isFlipping; c.top = top; continue; }
						const float before = c.boost;
						d.carSteps++; d.boost += pl.boost; d.empty += pl.boost < 1; d.under12 += pl.boost < 12; d.over80 += pl.boost > 80;
						if (before < 10) d.stLow++; else if (before <= 50) d.stMid++; else d.stHigh++;
						if (pl.isFlipping && !c.flip) { if (before < 10) d.flLow++; else if (before <= 50) d.flMid++; else d.flHigh++; }
						if (pl.boost < 10) { d.speedLow += pl.vel.Length(); d.nLow++; } else if (pl.boost > 50) { d.speedHigh += pl.vel.Length(); d.nHigh++; }
						const float drop = before - pl.boost;
						if (drop > 0.01f) {
							d.spent += drop;
							if (c.top && top) d.sTop += drop;
							if (pl.isFlipping) d.sFlip += drop;
							if (pl.isOnGround) d.sGround += drop; else d.sAir += drop;
							if (pl.pos.Dist(gs.ball.pos) > 3000) d.sFar += drop;
							if (pl.vel.Length() >= 2200) d.sFast += drop;
							c.pend.push_back({ st, drop, !pl.isOnGround });
						}
						while (!c.pend.empty() && st - c.pend.front().step > 60) c.pend.pop_front();
						if (pl.ballTouchedStep) {
							d.touches++;
							for (const Spend& s : c.pend) (s.air ? d.sAirTouch : d.sGroundTouch) += s.amt;
							c.pend.clear();
						}
						if (c.emptySince < 0 && pl.boost < 1 && before >= 1) c.emptySince = st;
						else if (c.emptySince >= 0 && pl.boost >= 12) { d.emptyRuns++; d.emptySteps += st - c.emptySince; c.emptySince = -1; }
						float gain = std::max(-drop, 0.f);
						d.gain += gain;
						for (int k = 0; k < CommonValues::BOOST_LOCATIONS_AMOUNT; k++) {
							if (takenBy[k] != p) continue;
							const bool big = CommonValues::BOOST_LOCATIONS[k].z > 72.f;
							if (big) { d.big++; d.overfill += before; d.bigOver70 += before > 70; }
							else { d.small++; d.overfill += std::max(before + 12.f - 100.f, 0.f); }
						}
						Pass& ps = c.pass;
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
								if (dist > 600 || (!ahead && dist > 300)) { d.passes++; (ps.closest < 300 ? d.near : d.wide)++; ps = Pass(); }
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
						c.boost = pl.boost; c.demo = false; c.flip = pl.isFlipping; c.top = top;
					}
					pads[a].assign(gs.boostPads.begin(), gs.boostPads.end());
				}
			};
			MatchResult res = PlayMatch(env, ours, *bot, games, m);
			wins += res.winsA; losses += res.winsB; draws += res.draws;
		}
		std::printf("CENSUS %dv%d: Pulsar3 %dW %dL %dD vs Nexto\n", s_team, s_team, wins, losses, draws);
		for (int s = 0; s < 2; s++) {
			const Side& d = side[s];
			const double n = std::max(d.carSteps, 1.0), min = n / 1800.0, sp = std::max(d.spent, 1.0), p = std::max(d.passes, 1.0);
			auto pc = [](double a, double b) { return 100 * a / std::max(b, 1e-9); };
			std::printf("CROW,%d,%s,boost=%.1f,empty%%=%.1f,under12%%=%.1f,over80%%=%.1f,spent/min=%.0f,gain/min=%.0f,topSpeed%%=%.1f,supersonic%%=%.1f,flip%%=%.1f,air%%=%.1f,airToTouch%%=%.1f,groundToTouch%%=%.1f,far%%=%.1f,spentPerTouch=%.1f,touch/min=%.2f,"
				"small/min=%.2f,big/min=%.2f,overfill/min=%.0f,bigOver70%%=%.1f,dodge/min_low=%.1f,dodge/min_mid=%.1f,dodge/min_high=%.1f,emptyToRefill_s=%.2f,speedLow=%.0f,speedHigh=%.0f,passes/min=%.1f,taken%%=%.1f,near%%=%.1f,wide%%=%.1f,lost%%=%.1f\n",
				s_team, s == 0 ? "Pulsar3" : "Nexto", d.boost / n, pc(d.empty, n), pc(d.under12, n), pc(d.over80, n), d.spent / min, d.gain / min,
				pc(d.sTop, sp), pc(d.sFast, sp), pc(d.sFlip, sp), pc(d.sAir, sp), pc(d.sAirTouch, d.sAir), pc(d.sGroundTouch, d.sGround), pc(d.sFar, sp), d.spent / std::max(d.touches, 1.0), d.touches / min,
				d.small / min, d.big / min, d.overfill / min, pc(d.bigOver70, d.big), d.flLow / std::max(d.stLow / 1800.0, 1e-9), d.flMid / std::max(d.stMid / 1800.0, 1e-9), d.flHigh / std::max(d.stHigh / 1800.0, 1e-9),
				d.emptySteps / 30.0 / std::max(d.emptyRuns, 1.0), d.speedLow / std::max(d.nLow, 1.0), d.speedHigh / std::max(d.nHigh, 1.0), d.passes / min, pc(d.taken, p), pc(d.near, p), pc(d.wide, p), pc(d.lost, p));
		}
		std::fflush(stdout);
	}
}
