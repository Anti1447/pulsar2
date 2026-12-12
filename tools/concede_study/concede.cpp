// Offline study: how are goals conceded vs GalactusV2 / ChronosV2. Same game rules as the in-trainer kickoff gauntlet
// (PlayMatch), our policy and the bot both argmax, CPU only. Dumps the last 6 s before every goal.
// usage: concede <our ckpt dir> <galactus|chronos> <team size> <games> <out.csv> [bank.txt]
// With bank.txt: for every conceded goal also writes the FULL car/ball state (pos, vel, angvel, rotation, boost, jump flags) 2, 3 and 4 s
// before the goal ("B,<game>,<s before>,<ours team>" then a ball line and one line per car), for a static drill bank.
#include "GGLBotOpponent.h"
#include "DecimatedOpponent.h"
#include "MatchLoop.h"

#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>

#include <cstdio>
#include <deque>
#include <string>

using namespace RLGC;
using namespace GGL;

static int s_team = 1;

int main(int argc, char** argv) {
	if (argc != 6 && argc != 7) return 2;
	const std::string ckpt = argv[1], botName = argv[2], out = argv[5];
	s_team = std::atoi(argv[3]);
	const int games = std::atoi(argv[4]);
	torch::set_num_threads(2);
	RocketSim::Init("build/collision_meshes");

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
		r.obsBuilder = new AdvancedObsPadded(3, false, 8);
		r.stateSetter = new KickoffState();
		r.terminalConditions = { new NoTouchCondition(10), new GoalScoreCondition() };
		r.rewards = { { new TimeCostReward(), 1.f } };
		return r;
	};
	EnvSet env(cfg);

	const torch::Device cpu(torch::kCPU);
	GGLBotOpponent ours(GGLBotKind::PULSAR2, ckpt, cpu);
	ours.temperature = 0.f;
	// slot shuffling ON, as in the gauntlet arenas (it is also what makes argmax games differ from each other)
	for (int i = 0; i < games; i++) ours.pulsarObs.push_back(std::make_unique<AdvancedObsPadded>(3, true, 8));
	auto inner = std::make_shared<GGLBotOpponent>(botName == "galactus" ? GGLBotKind::GALACTUS_V2 : GGLBotKind::CHRONOS_V2,
		"rlbot-run/" + botName + "_v2", cpu);
	inner->temperature = 0.f;
	DecimatedOpponent bot(inner, 4, 0, 8, 4);
	bot.temperature = 0.f;

	FILE* f = std::fopen(out.c_str(), "w");
	FILE* fb = argc == 7 ? std::fopen(argv[6], "w") : nullptr;
	std::vector<std::deque<std::string>> full(games);   // full-state frames, last 125 steps (4 s + margin)
	std::vector<std::deque<std::string>> hist(games);
	std::vector<int> steps(games, 0);
	std::vector<char> done(games, 0);

	MatchConfig mc;
	mc.playersPerTeam = s_team;
	mc.maxSeconds = s_team >= 2 ? 90.f : 60.f;
	mc.alternateSides = true;
	mc.onStep = [&](EnvSet& e) {
		for (int a = 0; a < games; a++) {
			if (done[a]) continue;
			const GameState& gs = e.state.gameStates[a];
			const int ourTeam = a % 2;                   // as PlayMatch with alternateSides
			const float s = ourTeam == 0 ? 1.f : -1.f;   // normalised frame: we always defend -y
			steps[a]++;
			char buf[256];
			std::string row;
			std::snprintf(buf, sizeof buf, "%d,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f", steps[a], s * gs.ball.pos.x, s * gs.ball.pos.y, gs.ball.pos.z,
				s * gs.ball.vel.x, s * gs.ball.vel.y, gs.ball.vel.z);
			row = buf;
			for (const Player& p : gs.players) {
				std::snprintf(buf, sizeof buf, ";%d,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%d,%d", (int)p.team == ourTeam ? 1 : 0,
					s * p.pos.x, s * p.pos.y, p.pos.z, s * p.vel.x, s * p.vel.y, p.vel.z, (float)p.boost,
					(int)p.isOnGround, (int)p.isDemoed, (int)p.ballTouchedStep);
				row += buf;
			}
			if (fb) {
				std::string fr;
				const BallState& b = gs.ball;
				std::snprintf(buf, sizeof buf, "L,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f,%.3f,%.3f\n", s * b.pos.x, s * b.pos.y, b.pos.z, s * b.vel.x, s * b.vel.y, b.vel.z,
					s * b.angVel.x, s * b.angVel.y, b.angVel.z);
				fr = buf;
				for (const Player& p : gs.players) {
					// frame mirrored so we always defend -y: x,y of every vector negated for team 1 (rotation columns are vectors too)
					std::snprintf(buf, sizeof buf, "C,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f,%.3f,%.3f,", (int)p.team == ourTeam ? 1 : 0, s * p.pos.x, s * p.pos.y, p.pos.z,
						s * p.vel.x, s * p.vel.y, p.vel.z, s * p.angVel.x, s * p.angVel.y, p.angVel.z);
					fr += buf;
					fr += "ROT,";
					const Vec cols[3] = { p.rotMat.forward, p.rotMat.right, p.rotMat.up };
					for (int c = 0; c < 3; c++) {
						std::snprintf(buf, sizeof buf, "%.4f,%.4f,%.4f,", s * cols[c].x, s * cols[c].y, cols[c].z);
						fr += buf;
					}
					std::snprintf(buf, sizeof buf, "%.1f,%d,%d,%d,%d,%d\n", (float)p.boost, (int)p.isOnGround, (int)p.hasJumped, (int)p.hasDoubleJumped, (int)p.hasFlipped, (int)p.isDemoed);
					fr += buf;
				}
				full[a].push_back(std::move(fr));
				if (full[a].size() > 125) full[a].pop_front();
			}
			hist[a].push_back(std::move(row));
			// 6 s of history, but keep every row with a touch so the whole touch order survives
			if (hist[a].size() > 5400) hist[a].pop_front();
			if (e.state.terminals[a] || steps[a] >= (int)(mc.maxSeconds * 30)) {
				done[a] = 1;
				const char* res = "draw";
				if (gs.goalScored) res = (int)RS_TEAM_FROM_Y(gs.ball.pos.y) != ourTeam ? "scored" : "conceded";
				std::fprintf(f, "G,%d,%s,%d\n", a, res, steps[a]);
				if (fb && std::string(res) == "conceded") {
					const int n = (int)full[a].size();
					for (int sec = 2; sec <= 4; sec++) {
						const int back = sec * 30;
						if (back >= n) continue;
						std::fprintf(fb, "B,%d,%d,%d\n%s", a, sec, ourTeam, full[a][n - 1 - back].c_str());
					}
				}
				full[a].clear();
				for (auto& r : hist[a]) std::fprintf(f, "%s\n", r.c_str());
				hist[a].clear();
			}
		}
	};

	ScopedRandSeed seed(424242u + s_team);
	MatchResult r = PlayMatch(env, ours, bot, games, mc);
	std::fclose(f);
	if (fb) std::fclose(fb);
	std::printf("%s %dv%d games=%d wins=%d losses=%d draws=%d share=%.1f firstTouchUs=%d firstTouchBot=%d\n  per car-minute: boost collected us %.0f bot %.0f | used us %.0f bot %.0f | touch-steps us %.1f bot %.1f | mean speed us %.0f bot %.0f\n", botName.c_str(), s_team, s_team,
		r.games, r.winsA, r.winsB, r.draws, 100.0 * (r.winsA + 0.5 * r.draws) / r.games, r.firstTouchA, r.firstTouchB,
		r.collectedA / (r.seconds * s_team) * 60, r.collectedB / (r.seconds * s_team) * 60, r.usedA / (r.seconds * s_team) * 60, r.usedB / (r.seconds * s_team) * 60,
		r.touchStepsA / (r.seconds * s_team) * 60, r.touchStepsB / (r.seconds * s_team) * 60, r.speedA / r.stepsTotal, r.speedB / r.stepsTotal);
	return 0;
}
