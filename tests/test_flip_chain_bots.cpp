#include "TestFramework.h"

#include "../GigaLearnCPP/src/private/GigaLearnCPP/GGLBotOpponent.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/DecimatedOpponent.h"

#include <RLGymCPP/EnvSet/EnvSet.h>
#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetSetupReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetApproachReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetQualityReward.h>
#include <RLGymCPP/Rewards/PlayerBall/GoalwardAirTouchReward.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/ActionParsers/DefaultAction.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/StateSetters/RandomState.h>
#include <RLGymCPP/StateSetters/AirPlayState.h>
#include <RLGymCPP/StateSetters/WallSetupState.h>
#include <RLGymCPP/StateSetters/CombinedState.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>

using namespace RLGC;
using namespace GGL;

// The flip reset chain against bots that do flip reset (2026-11-28): external bot self-play, 1v1, CPU, argmax.
// A LOOSE reset is counted independently of the detector: the car was airborne without its flip, touched the ball, and then was airborne with
// the flip back, without standing on the arena in between - any height, any wall. Every loose reset the strict detector does not pay is put in
// the first gate it fails. Read only. Off unless GGL_FLIPCHAIN_BOTS is set.
//   GGL_FLIPCHAIN_BOTS = galactus | chronos | dice
//   GGL_FLIPCHAIN_RATE = native (tick 8, delay 7) | train (tick 4, bots decimated with latency 4, as Pulsar3 serves them)
//   GGL_FLIPCHAIN_MINUTES = game minutes per arena (default 10)
//   GGL_FLIPCHAIN_KICKOFF = kickoff starts only (default: kickoff 40%, random 30%, air play 15%, wall setup 15%)
TEST(FlipChainBots_selfplay) {
	const char* which = std::getenv("GGL_FLIPCHAIN_BOTS");
	if (!which || !which[0]) return;
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	const std::string name = which;
	const char* rateEnv = std::getenv("GGL_FLIPCHAIN_RATE");
	const bool train = rateEnv && std::string(rateEnv) == "train";
	const char* minEnv = std::getenv("GGL_FLIPCHAIN_MINUTES");
	const float minutes = minEnv ? std::stof(minEnv) : 10.f;
	const int tick = train ? 4 : 8, delay = train ? 0 : 7, arenas = 48;
	const int steps = (int)(minutes * 60.f * 120.f / tick);

	EnvSetConfig cfg = {};
	cfg.numArenas = arenas;
	cfg.tickSkip = tick;
	cfg.actionDelay = delay;
	cfg.saveRewards = false;
	cfg.envCreateFn = [](int) {
		EnvCreateResult r = {};
		r.arena = Arena::Create(GameMode::SOCCAR);
		r.arena->AddCar(Team::BLUE);
		r.arena->AddCar(Team::ORANGE);
		r.actionParser = new DefaultAction();
		r.obsBuilder = new AdvancedObsPadded(3, true, 8);
		r.stateSetter = new CombinedState({ { new KickoffState(), 0.4f }, { new RandomState(true, true, false), 0.3f },
			{ new AirPlayState(), 0.15f }, { new WallSetupState(), 0.15f } });
		// GGL_FLIPCHAIN_KICKOFF: every episode starts at a kickoff, so no reset is handed out by a start state
		if (std::getenv("GGL_FLIPCHAIN_KICKOFF")) r.stateSetter = new KickoffState();
		r.terminalConditions = { new NoTouchCondition(20), new GoalScoreCondition() };
		r.rewards = { { new TimeCostReward(), 1.f } };
		return r;
	};
	EnvSet env(cfg);
	const GGLBotKind kind = name == "galactus" ? GGLBotKind::GALACTUS_V2 : name == "chronos" ? GGLBotKind::CHRONOS_V2 : GGLBotKind::DICE;
	const std::string folder = std::string("rlbot-run/") + (name == "galactus" ? "galactus_v2" : name == "chronos" ? "chronos_v2" : "dice");
	std::shared_ptr<ExternalOpponent> bot = std::make_shared<GGLBotOpponent>(kind, folder, torch::Device(torch::kCPU));
	if (train) bot = std::make_shared<DecimatedOpponent>(bot, 4, 0, 8, 4);
	bot->temperature = 0.f;
	torch::manual_seed(21);
	const int n = env.state.numPlayers;
	bot->BeginServe(n);

	struct Set { FlipResetSetupReward a{ true }; FlipResetApproachReward b{ true }; FlipResetQualityReward c; GoalwardAirTouchReward d; };
	std::vector<Set> sets(arenas);
	struct Track { bool spent = false, touched = false; float sinceSpent = 0, spentAtTouch = 0, sinceTouch = 0, ballZ = 0, carZ = 0, align = 0;
		bool clear = false; float prevAlign = 0, carWall = 0; bool groundedOnTouch = false; float afterReset = 100.f; bool flipTouched = false; };
	std::vector<Track> tr(n);
	std::vector<uint8_t> prevTerm(arenas, 0), fresh(arenas, 1);
	std::vector<bool> all(n, true);
	std::vector<int> actions(n, 0);
	double pay[4] = {}; int64_t events[4] = {}, goals = 0, decisions = 0;
	int loose = 0, paidOfLoose = 0, rejTiming = 0, rejBall = 0, rejCar = 0, rejWall = 0, rejAlign = 0, rejArm = 0, rejOther = 0;
	int flipTouchAfter = 0, goalAfter = 0, strictGoalAfter = 0;
	std::vector<float> zs, as, gaps, delays, qa, qb;
	int64_t chained = 0; int longest = 0;
	int quick = 0, quickHigh = 0, quickHighPaid = 0, quickHighAlign = 0, quickHighAlignGrounded = 0, quickHighAlignPrevOk = 0, quickHighGrounded = 0;
	for (int step = 0; step < steps; step++) {
		bot->Act(env.state.gameStates, all, prevTerm, actions);
		env.StepFirstHalf(false);
		env.StepSecondHalf(IList(actions.begin(), actions.end()), false);
		env.Sync();
		for (int a = 0; a < arenas; a++) {
			auto& gs = env.state.gameStates[a];
			const float dt = tick / 120.f;
			if (fresh[a]) { sets[a].a.Reset(gs); sets[a].b.Reset(gs); sets[a].c.Reset(gs); sets[a].d.Reset(gs); tr[2 * a] = Track(); tr[2 * a + 1] = Track(); }
			Reward* rw[4] = { &sets[a].a, &sets[a].b, &sets[a].c, &sets[a].d };
			for (int j = 0; j < 2; j++) {
				const Player& p = gs.players[j];
				float v[4];
				for (int k = 0; k < 4; k++) { v[k] = rw[k]->GetReward(p, gs, env.state.terminals[a] != 0); pay[k] += v[k]; if (v[k] != 0) events[k]++; }
				decisions++;
				if (v[2] > 0) { const int c = sets[a].c.det.Count(p); if (c > 1) chained++; longest = std::max(longest, c); }
				Track& t = tr[2 * a + j];
				t.sinceSpent += dt; t.sinceTouch += dt; t.afterReset += dt;
				if (p.isDemoed || (p.isOnGround && (gs.ball.pos - p.pos).Length() > 300.f)) { t.spent = t.touched = false; }
				if (p.ballTouchedStep && t.spent) {
					if (!t.touched) t.spentAtTouch = t.sinceSpent;
					t.touched = true; t.sinceTouch = 0; t.ballZ = gs.ball.pos.z; t.carZ = p.pos.z;
					t.align = (-p.rotMat.up).Dot((gs.ball.pos - p.pos).Normalized());
					t.clear = FlipResetStrictDetector::ClearOfArena(p.pos);
					t.prevAlign = p.prev ? (-p.prev->rotMat.up).Dot((gs.ball.pos - gs.ball.vel * dt - p.prev->pos).Normalized()) : t.align;
					t.groundedOnTouch = p.isOnGround;
				}
				if (!p.isOnGround && !p.HasFlipReset()) {
					t.spent = true; t.sinceSpent = 0;
				} else if (!p.isOnGround && p.HasFlipReset() && t.spent && t.touched) {
					// ball-caused candidates: the flip was missing right before the touch and came back right after it
					if (t.spentAtTouch <= 0.25f + 1e-3f && t.sinceTouch <= 0.2f + 1e-3f) {
						quick++;
						const bool high = t.ballZ > FlipResetStrictDetector::MIN_BALL_Z && t.carZ >= FlipResetStrictDetector::MIN_CAR_Z && t.clear;
						if (high) {
							quickHigh++; qa.push_back(t.align); qb.push_back(RS_MAX(t.align, t.prevAlign));
							if (v[2] > 0) quickHighPaid++;
							if (t.align < FlipResetStrictDetector::MIN_ALIGN) { quickHighAlign++; if (t.groundedOnTouch) quickHighAlignGrounded++; if (t.prevAlign >= FlipResetStrictDetector::MIN_ALIGN) quickHighAlignPrevOk++; }
							if (t.groundedOnTouch) quickHighGrounded++;
						}
					}
					loose++; zs.push_back(t.ballZ); as.push_back(t.align); gaps.push_back(t.spentAtTouch); delays.push_back(t.sinceTouch);
					t.spent = t.touched = false; t.afterReset = 0; t.flipTouched = false;
					if (v[2] > 0) paidOfLoose++;
					else if (t.spentAtTouch > FlipResetStrictDetector::SPENT_SEC + 1e-3f) rejTiming++;
					else if (t.ballZ <= FlipResetStrictDetector::MIN_BALL_Z) rejBall++;
					else if (t.carZ < FlipResetStrictDetector::MIN_CAR_Z) rejCar++;
					else if (!t.clear) rejWall++;
					else if (t.align < FlipResetStrictDetector::MIN_ALIGN) rejAlign++;
					else if (t.sinceTouch > FlipResetStrictDetector::ARM_SEC) rejArm++;
					else rejOther++;
				}
				if (t.afterReset < 3.f && !t.flipTouched && p.ballTouchedStep && (p.isFlipping || p.hasFlipped)) { t.flipTouched = true; flipTouchAfter++; }
				if (gs.goalScored && t.afterReset < 3.f && (gs.ball.pos.y > 0) == (p.team == Team::BLUE)) { goalAfter++; if (sets[a].c.det.Holds(p)) strictGoalAfter++; }
			}
			if (gs.goalScored) goals++;
			prevTerm[a] = env.state.terminals[a];
			fresh[a] = env.state.terminals[a] != 0;
		}
		env.Reset();
	}
	auto q = [](std::vector<float> v, float f) { if (v.empty()) return 0.f; std::sort(v.begin(), v.end()); return v[(size_t)(f * (v.size() - 1))]; };
	const double gameMin = arenas * steps * tick / 120.0 / 60.0;
	std::printf("BOT %s rate=%s game_minutes=%.0f goals=%lld decisions=%lld\n", name.c_str(), train ? "train" : "native", gameMin, (long long)goals, (long long)decisions);
	std::printf("BOT   loose_resets=%d (%.2f per game minute) strict_paid=%lld paid_among_loose=%d\n", loose, loose / gameMin, (long long)events[2], paidOfLoose);
	std::printf("BOT   not_paid: spent_to_touch_too_long=%d ball_low=%d car_low=%d near_wall_or_ceiling=%d underside=%d flip_back_late=%d other=%d\n",
		rejTiming, rejBall, rejCar, rejWall, rejAlign, rejArm, rejOther);
	std::printf("BOT   ball_z p10/50/90 = %.0f/%.0f/%.0f  align = %.2f/%.2f/%.2f  spent_to_touch_s = %.2f/%.2f/%.2f  touch_to_flip_back_s = %.2f/%.2f/%.2f\n",
		q(zs, .1f), q(zs, .5f), q(zs, .9f), q(as, .1f), q(as, .5f), q(as, .9f), q(gaps, .1f), q(gaps, .5f), q(gaps, .9f), q(delays, .1f), q(delays, .5f), q(delays, .9f));
	std::printf("BOT   quick=%d quick_high_clear=%d paid=%d underside_rejected=%d (of those grounded_on_touch=%d, previous_step_aligned=%d) grounded_on_touch_all=%d\n",
		quick, quickHigh, quickHighPaid, quickHighAlign, quickHighAlignGrounded, quickHighAlignPrevOk, quickHighGrounded);
	std::printf("BOT   quick_high align p5/10/25/50/90 = %.2f/%.2f/%.2f/%.2f/%.2f  best_of_two_steps = %.2f/%.2f/%.2f/%.2f/%.2f\n",
		q(qa, .05f), q(qa, .1f), q(qa, .25f), q(qa, .5f), q(qa, .9f), q(qb, .05f), q(qb, .1f), q(qb, .25f), q(qb, .5f), q(qb, .9f));
	std::printf("BOT   chains: second_or_later_resets=%lld longest=%d\n", (long long)chained, longest);
	std::printf("BOT   flip_into_ball_within_3s=%d goal_within_3s=%d (strict %d)  mean_strict_quality=%.2f\n", flipTouchAfter, goalAfter, strictGoalAfter,
		events[2] ? pay[2] / events[2] : 0.0);
	const char* terms[4] = { "setup", "approach", "reset", "goalward_touch" };
	for (int k = 0; k < 4; k++)
		std::printf("BOT   %-15s events_per_million=%.1f raw_per_decision=%.6f\n", terms[k], 1e6 * events[k] / decisions, pay[k] / decisions);
	std::fflush(stdout);
}
