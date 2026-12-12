// Offline drill-bank checker. Restores banked states (written by concede.cpp's bank file: the full state 2/3/4 s before a conceded
// goal) in a fresh arena, optionally FUZZED, and plays our checkpoint (argmax) against the bot that scored, for up to 12 s.
// Prints one result row per replay so a script can: filter unwinnable states, size the fuzz, and split build / held-out states.
// usage: bank_replay <our ckpt dir> <bank.txt> <galactus|chronos> <team size> <out.csv> [scales=0,1,2,3] [reps=2] [sec=0 (0 = all)] [maxFrames=0 (0 = all)] [role=defend|attack]
// role=attack: the banked state is mirrored so WE hold the ATTACKERS (the side that scored in the recorded game); result S = we score.
// Fuzz at scale s (per state, per replay; every value uniform +-): car/ball xy +-40 s uu, z +-20 s uu (airborne cars and the ball only),
// velocity +-50 s uu/s, angular velocity +-0.2 s rad/s, orientation noise 0.03 s on the basis vectors (about 1.7 deg per s; grounded cars
// only yaw), boost +-4 s. The frame is mirrored so WE defend -y; we play BLUE here (alternateSides off).
#include "GGLBotOpponent.h"
#include "DecimatedOpponent.h"
#include "MatchLoop.h"

#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/StateSetters/BankState.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>

#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

using namespace RLGC;
using namespace GGL;

struct Job { int frame; float scale; int rep; };

static std::vector<BankFrame> g_frames;   // loaded with the TRAINER's own BankIO::Load, replayed with its own BankIO::Apply (same code path)
static std::vector<Job> g_jobs;     // per arena of the current batch
static int s_team = 1;
static bool s_attack = false;

static std::vector<std::string> Split(const std::string& s) { return BankIO::Split(s); }

class BankReplayState : public StateSetter {
public:
	int arenaIdx;
	explicit BankReplayState(int i) : arenaIdx(i) {}
	void ResetArena(Arena* arena) override {
		const Job& job = g_jobs[arenaIdx];
		std::mt19937 rng((uint32_t)(job.frame * 7919 + job.rep * 104729 + (int)(job.scale * 100) * 31 + 17));
		BankIO::Apply(arena, g_frames[job.frame], job.scale, s_attack, rng);   // mirror when attacking: the defenders become ORANGE, we (BLUE) hold the attackers
	}
};

int main(int argc, char** argv) {
	if (argc < 6) return 2;
	const std::string ckpt = argv[1], bank = argv[2], botName = argv[3], out = argv[5];
	s_team = std::atoi(argv[4]);
	std::vector<float> scales;
	{ auto t = Split(argc > 6 ? argv[6] : "0,1,2,3"); for (auto& x : t) scales.push_back((float)std::atof(x.c_str())); }
	const int reps = argc > 7 ? std::atoi(argv[7]) : 2, secFilter = argc > 8 ? std::atoi(argv[8]) : 0, maxFrames = argc > 9 ? std::atoi(argv[9]) : 0;
	s_attack = argc > 10 && std::string(argv[10]) == "attack";
	torch::set_num_threads(2);
	RocketSim::Init("build/collision_meshes");
	g_frames = BankIO::Load(bank);
	std::vector<int> use;
	for (int i = 0; i < (int)g_frames.size(); i++) if (!secFilter || g_frames[i].sec == secFilter) use.push_back(i);
	if (maxFrames > 0 && (int)use.size() > maxFrames) { std::vector<int> sub; for (int k = 0; k < maxFrames; k++) sub.push_back(use[(size_t)k * use.size() / maxFrames]); use = sub; }
	std::printf("bank frames loaded %zu, replaying %zu x %zu scales x %d reps\n", g_frames.size(), use.size(), scales.size(), reps);

	const torch::Device cpu(torch::kCPU);
	FILE* f = std::fopen(out.c_str(), "w");
	std::vector<Job> all;
	for (int fi : use) for (float s : scales) for (int r = 0; r < reps; r++) all.push_back({ fi, s, r });
	const int BATCH = 192;
	for (size_t b0 = 0; b0 < all.size(); b0 += BATCH) {
		const int N = (int)std::min<size_t>(BATCH, all.size() - b0);
		g_jobs.assign(all.begin() + b0, all.begin() + b0 + N);
		EnvSetConfig cfg = {};
		cfg.numArenas = N; cfg.tickSkip = 4; cfg.actionDelay = 0; cfg.saveRewards = false;
		cfg.envCreateFn = [](int idx) {
			EnvCreateResult r = {};
			r.arena = Arena::Create(GameMode::SOCCAR);
			for (int i = 0; i < s_team; i++) { r.arena->AddCar(Team::BLUE); r.arena->AddCar(Team::ORANGE); }
			r.actionParser = new DefaultAction();
			r.obsBuilder = new AdvancedObsPadded(3, false, 8);
			r.stateSetter = new BankReplayState(idx);
			r.terminalConditions = { new GoalScoreCondition() };
			r.rewards = { { new TimeCostReward(), 1.f } };
			return r;
		};
		EnvSet env(cfg);
		GGLBotOpponent ours(GGLBotKind::PULSAR2, ckpt, cpu);
		ours.temperature = 0.f;
		for (int i = 0; i < N; i++) ours.pulsarObs.push_back(std::make_unique<AdvancedObsPadded>(3, true, 8));
		auto inner = std::make_shared<GGLBotOpponent>(botName == "galactus" ? GGLBotKind::GALACTUS_V2 : GGLBotKind::CHRONOS_V2, "rlbot-run/" + botName + "_v2", cpu);
		inner->temperature = 0.f;
		DecimatedOpponent bot(inner, 4, 0, 8, 4);
		bot.temperature = 0.f;
		MatchConfig mc;
		mc.playersPerTeam = s_team; mc.maxSeconds = 12.f; mc.alternateSides = false;
		std::vector<int> steps(N, 0); std::vector<char> done(N, 0);
		const int maxSteps = (int)(mc.maxSeconds * 120.f / 4);
		auto emit = [&](int a, char res) {
			done[a] = 1; const Job& j = g_jobs[a];
			std::fprintf(f, "R,%d,%d,%d,%.2f,%d,%c,%d\n", j.frame, g_frames[j.frame].game, g_frames[j.frame].sec, j.scale, j.rep, res, steps[a]);
		};
		mc.onStep = [&](EnvSet& e) {
			for (int a = 0; a < N; a++) {
				if (done[a]) continue;
				const GameState& gs = e.state.gameStates[a];
				steps[a]++;
				if (e.state.terminals[a]) emit(a, gs.goalScored ? (RS_TEAM_FROM_Y(gs.ball.pos.y) == Team::BLUE ? 'C' : 'S') : 'D');
				else if (steps[a] >= maxSteps) emit(a, 'D');
			}
		};
		PlayMatch(env, ours, bot, N, mc);
		for (int a = 0; a < N; a++) if (!done[a]) emit(a, 'D');
		std::fflush(f);
	}
	std::fclose(f);
	return 0;
}
