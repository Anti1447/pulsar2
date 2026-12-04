#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"

#include <RLGymCPP/EnvSet/EnvSet.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/StateSetters/RandomState.h>
#include <RLGymCPP/StateSetters/BallNearCarState.h>
#include <RLGymCPP/StateSetters/AirDrillState.h>
#include <RLGymCPP/StateSetters/AirPlayState.h>
#include <RLGymCPP/StateSetters/CombinedState.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>

#include <cstdio>
#include <filesystem>

using namespace RLGC;
using namespace GGL;

// Where CarEnergyPotentialReward's payments come from (2026-11-28): replays a 278-obs Pulsar3 policy on the training reset
// mix (1v1, tick 4, sampled actions) and splits gamma*Phi(s') - Phi(s) into speed, height and boost, own against opponent,
// and the same sizes under candidate formula changes. Read only. Off unless GGL_ENERGY_SPLIT names a checkpoint folder.
TEST(CarEnergySplit_policy_rollout) {
	const char* folder = std::getenv("GGL_ENERGY_SPLIT");
	if (!folder || !folder[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	const int arenas = 128, steps = 3600;
	static bool s_linear; s_linear = std::getenv("GGL_ENERGY_LINEAR") != nullptr; // 2026-12-03: the live formula (linear boost at scale 1.5), weight 35
	const float gamma = 0.99846f, weight = s_linear ? 35.f : 75.f, KE_NORM = 0.5f * 2300.f * 2300.f;

	EnvSetConfig cfg = {};
	cfg.numArenas = arenas;
	cfg.tickSkip = 4;
	cfg.actionDelay = 0;
	cfg.saveRewards = false;
	cfg.envCreateFn = [](int) {
		EnvCreateResult r = {};
		r.arena = Arena::Create(GameMode::SOCCAR);
		r.arena->AddCar(Team::BLUE);
		r.arena->AddCar(Team::ORANGE);
		r.actionParser = new DefaultAction();
		r.obsBuilder = new AdvancedObsPadded(3, true, 8);
		r.stateSetter = new CombinedState({
			{ new BallNearCarState(600, 900), 0.1875f }, { new AirDrillState(), 0.1875f }, { new AirPlayState(), 0.1875f },
			{ new KickoffState(), 0.25f }, { new RandomState(true, true, false), 0.1875f } });
		r.terminalConditions = { new NoTouchCondition(20), new GoalScoreCondition() };
		r.rewards = { { s_linear ? new CarEnergyPotentialReward(0.99846f, 1.5f, true) : new CarEnergyPotentialReward(0.99846f), 1.f } };
		return r;
	};
	EnvSet env(cfg);
	GGLBotOpponent bot(GGLBotKind::PULSAR2, folder, torch::Device(torch::kCPU));
	bot.temperature = 1.f;
	torch::manual_seed(7);

	auto speed = [](const Player& p) { return 0.5f * p.vel.LengthSq() / (0.5f * 2300.f * 2300.f); };
	auto linearSpeed = [](const Player& p) { return p.vel.Length() / 2300.f; };
	auto height = [=](const Player& p) { return 650.f * RS_MAX(0.f, p.pos.z - 17.f) / KE_NORM; };
	auto boost = [](const Player& p) { return s_linear ? 1.5f * p.boost * 0.01f : (sqrtf(0.01f * p.boost + 0.01f) - 0.1f) / 0.905f; };

	const int n = env.state.numPlayers;
	// formula variants: weights of (speed^2, linear speed, height, boost)
	struct Variant { const char* name; float sq, lin, h, b; };
	const Variant variants[] = { { "current", 1, 0, 1, 1 }, { "A_boost0.4", 1, 0, 1, 0.4f }, { "B_linear_speed", 0, 1, 1, 1 },
		{ "A+B", 0, 1, 1, 0.4f }, { "D_height0.5", 1, 0, 0.5f, 1 }, { "E_keepboost1.4", 1, 0, 1, 1.4f } };
	const int V = 6;
	double absPart[3] = {}, netPart[3] = {}, absOwn[V] = {}, absZeroSum[V] = {}, sqOwn = 0, sqOpp = 0, sqMirror = 0;
	double boostGain = 0, boostSpend = 0, keSlow = 0, keFast = 0, maxCheck = 0, sumPhi = 0, sumSpeed = 0, sumBoost = 0, sumZ = 0;
	int64_t decisions = 0, pairs = 0, pickups = 0;
	std::vector<bool> all(n, true);
	std::vector<uint8_t> fresh(arenas, 1);
	std::vector<int> actions(n, 0);
	for (int step = 0; step < steps; step++) {
		bot.Act(env.state.gameStates, all, fresh, actions);
		env.StepFirstHalf(false);
		env.StepSecondHalf(IList(actions.begin(), actions.end()), false);
		env.Sync();
		for (int a = 0; a < arenas; a++) {
			auto& gs = env.state.gameStates[a];
			float own[2][V] = {};
			bool valid[2] = {};
			for (int j = 0; j < 2; j++) {
				const Player& p = gs.players[j];
				if (!p.prev || p.isDemoed || p.isDemoed != p.prev->isDemoed) continue;
				const Player& q = *p.prev;
				const float g = gs.goalScored ? 0.f : gamma;
				const float part[3] = { weight * (g * speed(p) - speed(q)), weight * (g * height(p) - height(q)), weight * (g * boost(p) - boost(q)) };
				const float lin = weight * (g * linearSpeed(p) - linearSpeed(q));
				for (int k = 0; k < 3; k++) { absPart[k] += std::abs(part[k]); netPart[k] += part[k]; }
				for (int v = 0; v < V; v++) {
					own[j][v] = variants[v].sq * part[0] + variants[v].lin * lin + variants[v].h * part[1] + variants[v].b * part[2];
					absOwn[v] += std::abs(own[j][v]);
				}
				maxCheck = std::max(maxCheck, (double)std::abs(own[j][0] - weight * env.state.rewards[env.state.arenaPlayerStartIdx[a] + j]));
				if (p.boost > q.boost + 0.5f) { boostGain += part[2]; pickups++; } else boostSpend += part[2];
				(q.vel.Length() < 1410.f ? keSlow : keFast) += std::abs(part[0]);
				sumPhi += speed(p) + height(p) + boost(p); sumSpeed += p.vel.Length(); sumBoost += p.boost; sumZ += p.pos.z;
				valid[j] = true;
				decisions++;
			}
			if (valid[0] && valid[1])
				for (int j = 0; j < 2; j++) {
					for (int v = 0; v < V; v++) absZeroSum[v] += std::abs(own[j][v] - own[1 - j][v]);
					sqOwn += (double)own[j][0] * own[j][0]; sqOpp += (double)own[1 - j][0] * own[1 - j][0];
					const double m = own[j][0] - own[1 - j][0]; sqMirror += m * m;
					pairs++;
				}
			fresh[a] = env.state.terminals[a] != 0;
		}
		env.Reset();
	}
	const double d = (double)decisions, abs3 = absPart[0] + absPart[1] + absPart[2];
	std::printf("ENERGY folder=%s decisions=%lld check_max_diff=%.5f mean_speed=%.0f mean_boost=%.1f mean_z=%.0f mean_phi=%.3f\n",
		folder, (long long)decisions, maxCheck, sumSpeed / d, sumBoost / d, sumZ / d, sumPhi / d);
	const char* names[3] = { "speed", "height", "boost" };
	for (int k = 0; k < 3; k++)
		std::printf("ENERGY_PART %s share_of_size=%.1f%% size_per_decision=%.4f net_per_decision=%+.4f\n", names[k], 100 * absPart[k] / abs3, absPart[k] / d, netPart[k] / d);
	std::printf("ENERGY_BOOST pickups_per_decision=%.5f paid_on_pickups=%+.4f paid_otherwise=%+.4f (per decision)\n", pickups / d, boostGain / d, boostSpend / d);
	std::printf("ENERGY_SPEED size_below_1410=%.1f%% size_above=%.1f%%\n", 100 * keSlow / (keSlow + keFast), 100 * keFast / (keSlow + keFast));
	std::printf("ENERGY_MIRROR rms_own=%.4f rms_opponent=%.4f rms_after_zero_sum=%.4f\n", sqrt(sqOwn / pairs), sqrt(sqOpp / pairs), sqrt(sqMirror / pairs));
	for (int v = 0; v < V; v++)
		std::printf("ENERGY_VARIANT %s own_size=%.4f zero_sum_size=%.4f (relative to current %.0f%% / %.0f%%)\n", variants[v].name, absOwn[v] / d,
			absZeroSum[v] / pairs, 100 * absOwn[v] / absOwn[0], 100 * absZeroSum[v] / absZeroSum[0]);
}
