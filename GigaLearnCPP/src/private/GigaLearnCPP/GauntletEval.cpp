#include "GauntletEval.h"

#include "Util/Models.h"
#include <private/GigaLearnCPP/PPO/PPOLearner.h>

#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/StateSetters/SeededPairState.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>

namespace {
	// Our policy as a match-loop controller: the current weights, argmax actions, the obs and masks the arenas built
	class PolicyController {
	public:
		RLGC::EnvSet* env = nullptr;
		GGL::PPOLearner* ppo = nullptr;
		GGL::ModelSet* models = nullptr; // another checkpoint's policy; null = the live one
		bool deterministic = true;
		// PAD-TIMER BUG REPLAY (2026-12-08, GGL_PADBUG_TEST): when true, this side's observations carry the RLBot client's pre-fix pad
		// timers. The client fed RLBot's "seconds SINCE pickup" where training used RocketSim's "seconds UNTIL respawn", so every
		// inactive pad's obs value 1/(1+t) became 1/(1+(respawn - t)). Patched in place on this side's rows only, before inference.
		bool padTimerBug = false;
		static constexpr int PAD_OBS_OFFSET = 9 + RLGC::Action::ELEM_AMOUNT; // AdvancedObsPadded: ball pos/vel/angVel, prevAction, then the pads
		long long padsPatched = 0;

		void BeginServe(int numPlayers) {}

		static void ApplyPadTimerBug(torch::Tensor& obs, long long& patched) {
			using RLGC::CommonValues::BOOST_LOCATIONS;
			constexpr int N = RLGC::CommonValues::BOOST_LOCATIONS_AMOUNT;
			auto o = obs.accessor<float, 2>();
			for (int r = 0; r < o.size(0); r++) {
				for (int k = 0; k < N; k++) {
					float& v = o[r][PAD_OBS_OFFSET + k];
					if (!(v > 0.f && v <= 1.f + 1e-6f))
						RG_ERR_CLOSE("PADBUG: obs[" << PAD_OBS_OFFSET + k << "] = " << v << " is not a pad value in (0, 1]; the pad offset is wrong");
					if (v >= 1.f) continue; // active pad: RLBot sends timer 0, the obs is 1 either way
					float left = 1.f / v - 1.f; // what training saw: seconds until respawn
					float respawn = BOOST_LOCATIONS[k].z > 72.f ? 10.f : 4.f;
					float since = std::max(0.f, respawn - left); // what RLBot sent: seconds since pickup
					v = 1.f / (1.f + since);
					patched++;
				}
			}
		}

		void Act(const std::vector<RLGC::GameState>&, const std::vector<bool>& isOurs,
			const std::vector<uint8_t>&, std::vector<int>& outActionIdx) {
			RG_NO_GRAD;
			std::vector<int64_t> rows = {};
			for (int p = 0; p < (int)isOurs.size(); p++)
				if (isOurs[p])
					rows.push_back(p);
			if (rows.empty())
				return;

			torch::Tensor tRows = torch::tensor(rows);
			torch::Tensor tObs = GGL::DIMLIST2_TO_TENSOR<float>(env->state.obs).index_select(0, tRows);
			if (padTimerBug) {
				tObs = tObs.contiguous().clone();
				ApplyPadTimerBug(tObs, padsPatched);
			}
			tObs = tObs.to(ppo->device, true);
			torch::Tensor tMasks = GGL::DIMLIST2_TO_TENSOR<uint8_t>(env->state.actionMasks).index_select(0, tRows).to(ppo->device, true);
			torch::Tensor tActions, tLogProbs;
			GGL::PPOLearner::InferActionsFromModels(
				models ? *models : ppo->models, tObs, tMasks,
				deterministic, ppo->config.policyTemperature, ppo->config.useHalfPrecision,
				&tActions, &tLogProbs);
			auto actions = GGL::TENSOR_TO_VEC<int>(tActions);
			for (size_t i = 0; i < rows.size(); i++)
				outActionIdx[rows[i]] = actions[i];
		}
	};
}

GGL::GauntletEval::GauntletEval(const RLGC::EnvSetConfig& baseConfig, const GauntletConfig& cfg, int obsSize) : config(cfg) {
	if (!config.envCreateFn)
		RG_ERR_CLOSE("GauntletEval: config.gauntlet.envCreateFn is not set (it lays out the 1v1 arenas with the trainer's obs builder)");
	if (config.gamesPerBot < 2)
		RG_ERR_CLOSE("GauntletEval: config.gauntlet.gamesPerBot must be at least 2 (one game per side)");

	// Real kickoffs, a goal or 10 s without a touch ends the game, no rewards (same treatment as the skill tracker's
	// and the exploiter eval's arenas)
	auto build = [&](RLGC::EnvCreateFn fn, int teamSize) {
		RLGC::EnvSetConfig ec = baseConfig;
		ec.numArenas = config.gamesPerBot;
		ec.envCreateFn = fn;
		RLGC::EnvSet* es = new RLGC::EnvSet(ec);
		for (int i = 0; i < es->arenas.size(); i++) {
			es->rewards[i].clear();
			es->stateSetters[i] = { config.randomStarts ? (RLGC::StateSetter*)new RLGC::SeededPairState(config.seed, i) : (RLGC::StateSetter*)new RLGC::KickoffState() };
			es->terminalConditions[i] = { new RLGC::NoTouchCondition(config.randomStarts ? 20 : 10), new RLGC::GoalScoreCondition() };
			if (es->state.gameStates[i].players.size() != (size_t)teamSize * 2)
				RG_ERR_CLOSE("GauntletEval: arena " << i << " is not " << teamSize << "v" << teamSize
					<< " (the env create function must lay out " << teamSize << "v" << teamSize << " arenas)");
		}
		if (es->state.obs.size[1] != obsSize)
			RG_ERR_CLOSE("GauntletEval: the arenas' obs size is " << es->state.obs.size[1] << " but the trainer's is " << obsSize
				<< " (the env create function must use the trainer's obs builder)");
		return es;
	};
	envSet = build(config.envCreateFn, 1);
	for (int ts : config.extraTeamSizes) {
		if (ts < 2 || ts > 3 || extraEnvSets.count(ts))
			RG_ERR_CLOSE("GauntletEval: extraTeamSizes entries must be distinct and 2 or 3 (got " << ts << ")");
		if (!config.teamEnvCreateFn)
			RG_ERR_CLOSE("GauntletEval: extraTeamSizes needs config.gauntlet.teamEnvCreateFn");
		extraEnvSets[ts] = build(config.teamEnvCreateFn(ts), ts);
	}
}

GGL::GauntletEval::~GauntletEval() {
	delete envSet;
	for (auto& kv : extraEnvSets)
		delete kv.second;
}

GGL::MatchResult GGL::GauntletEval::Run(PPOLearner* ppo, ExternalOpponent& bot, int teamSize) {
	RLGC::EnvSet* env = (teamSize == 1) ? envSet : (extraEnvSets.count(teamSize) ? extraEnvSets[teamSize] : nullptr);
	if (!env)
		RG_ERR_CLOSE("GauntletEval: no arenas for team size " << teamSize);
	if (teamSize > bot.MaxTeamSize())
		RG_ERR_CLOSE("GauntletEval: " << bot.name << " cannot field " << teamSize << " per team");
	// The gauntlet is the fixed yardstick: the bots play as shipped (argmax) whatever the training serves use
	struct RestoreTemperature {
		ExternalOpponent& b;
		float saved;
		~RestoreTemperature() { b.temperature = saved; }
	} restoreTemperature{ bot, bot.temperature };
	bot.temperature = 0.f;
	PolicyController ours;
	ours.env = env;
	ours.ppo = ppo;

	MatchConfig mc;
	mc.playersPerTeam = teamSize;
	mc.maxSeconds = teamSize >= 2 ? config.maxGameTimeTeam : config.maxGameTime;
	mc.alternateSides = true;

	// Same seed for every bot and every run: the same kickoff layouts, so the series only moves when the policy does.
	// The training's own random stream is put back afterwards.
	ScopedRandSeed seed(config.seed);
	MatchResult res = PlayMatch(*env, ours, bot, config.gamesPerBot, mc);

	// Leave the arenas on fresh kickoffs
	std::fill(env->state.terminals.begin(), env->state.terminals.end(), 1);
	return res;
}

GGL::MatchResult GGL::GauntletEval::RunBots(ExternalOpponent& a, ExternalOpponent& b, int teamSize) {
	RLGC::EnvSet* env = (teamSize == 1) ? envSet : (extraEnvSets.count(teamSize) ? extraEnvSets[teamSize] : nullptr);
	if (!env)
		RG_ERR_CLOSE("GauntletEval: no arenas for team size " << teamSize);
	if (teamSize > a.MaxTeamSize() || teamSize > b.MaxTeamSize())
		RG_ERR_CLOSE("GauntletEval: " << a.name << " or " << b.name << " cannot field " << teamSize << " per team");
	struct RestoreTemperature {
		ExternalOpponent &x, &y;
		float sx, sy;
		~RestoreTemperature() { x.temperature = sx; y.temperature = sy; }
	} restoreTemperature{ a, b, a.temperature, b.temperature };
	a.temperature = 0.f;
	b.temperature = 0.f;

	MatchConfig mc;
	mc.playersPerTeam = teamSize;
	mc.maxSeconds = teamSize >= 2 ? config.maxGameTimeTeam : config.maxGameTime;
	mc.alternateSides = true;

	ScopedRandSeed seed(config.seed);
	MatchResult res = PlayMatch(*env, a, b, config.gamesPerBot, mc);
	std::fill(env->state.terminals.begin(), env->state.terminals.end(), 1);
	return res;
}

GGL::MatchResult GGL::PlayPolicyMatch(PPOLearner* ppo, RLGC::EnvSet& env, ModelSet& opp, int games, float maxSeconds, bool deterministic, unsigned seed) {
	PolicyController ours, theirs;
	ours.env = theirs.env = &env;
	ours.ppo = theirs.ppo = ppo;
	theirs.models = &opp;
	ours.deterministic = theirs.deterministic = deterministic;
	MatchConfig mc;
	mc.playersPerTeam = 1;
	mc.maxSeconds = maxSeconds;
	mc.alternateSides = true;
	ScopedRandSeed rand(seed);
	torch::manual_seed(seed);
	return PlayMatch(env, ours, theirs, games, mc);
}

GGL::MatchResult GGL::PlayPadBugMatch(PPOLearner* ppo, RLGC::EnvSet& env, ModelSet& opp, int games, int teamSize, float maxSeconds,
	bool bugOnA, bool bugOnB, unsigned seed, long long* padsPatched) {
	using RLGC::CommonValues::BOOST_LOCATIONS;
	constexpr int N = RLGC::CommonValues::BOOST_LOCATIONS_AMOUNT;
	for (int k = 0; k < N; k++) // the orange side reads the pads in reverse order; the big-pad test must not care
		if ((BOOST_LOCATIONS[k].z > 72.f) != (BOOST_LOCATIONS[N - 1 - k].z > 72.f))
			RG_ERR_CLOSE("PADBUG: big pads are not symmetric under the orange inversion");
	PolicyController ours, theirs;
	ours.env = theirs.env = &env;
	ours.ppo = theirs.ppo = ppo;
	theirs.models = &opp;
	ours.deterministic = theirs.deterministic = true;
	ours.padTimerBug = bugOnA;
	theirs.padTimerBug = bugOnB;
	MatchConfig mc;
	mc.playersPerTeam = teamSize;
	mc.maxSeconds = maxSeconds;
	mc.alternateSides = true;
	ScopedRandSeed rand(seed);
	torch::manual_seed(seed);
	MatchResult r = PlayMatch(env, ours, theirs, games, mc);
	if (padsPatched) *padsPatched = ours.padsPatched + theirs.padsPatched;
	return r;
}
