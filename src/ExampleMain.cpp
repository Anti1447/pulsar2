#include <filesystem>
#include <GigaLearnCPP/Learner.h>
#include <GigaLearnCPP/Util/PolicyLRRamp.h>

#ifdef GGL_VIZ_RLBOT
// Viewer-only: hosts an RLBot bot as the opponent (see CMake's GGL_VIZ_RLBOT).
#include "VizRLBotServer.h"
#endif

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "ExploiterLauncher.h"
#include <GigaLearnCPP/ExploiterFiles.h>

#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/ZeroSumReward.h>
// RLGymBot_v3 ports (see the block of commented-out entries in BuildRewards). Headers only compile in; nothing
// below is registered until its entry is uncommented.
#include <RLGymCPP/Rewards/KickoffOutcomeReward.h>
#include <RLGymCPP/Rewards/KickoffStandoffPenalty.h>
#include <RLGymCPP/Rewards/OffsidePenalty.h>
#include <RLGymCPP/Rewards/PinchReward.h>
#include <RLGymCPP/Rewards/TooFarFromTheBallPenalty.h>
#include <RLGymCPP/Rewards/TeammateSpacingPenalty.h>
#include <RLGymCPP/Rewards/SupportingPlayerBoostMaintenanceReward.h>
#include <RLGymCPP/Rewards/BoostStealReward.h>
#include <RLGymCPP/Rewards/Events/TeammateBumpPenalty.h>
#include <RLGymCPP/Rewards/Events/BumpImpulseReward.h>
#include <RLGymCPP/Rewards/GoalSpeedReward.h>
#include <RLGymCPP/Rewards/TouchBallToGoalAccelReward.h>
#include <RLGymCPP/Rewards/RotationRewards.h>
#include <RLGymCPP/Rewards/InstantSpacingTransitionReward.h>
#include <RLGymCPP/Rewards/RoleCycleTransitionReward.h>
#include <RLGymCPP/Rewards/ActiveSupportingPositionReward.h>
#include <RLGymCPP/Rewards/PassingSetupRewards.h>
#include <RLGymCPP/Rewards/CompletedPassReward.h>
#include <RLGymCPP/Rewards/DribbleRewards.h>
#include <RLGymCPP/Rewards/CatchBallOnCarReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetSetupReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetApproachReward.h>
#include <RLGymCPP/Telemetry/CarryCatchTelemetry.h>
#include <RLGymCPP/Telemetry/DemoTelemetry.h>
#include <RLGymCPP/Telemetry/DemoFunnelTelemetry.h>
#include <RLGymCPP/Telemetry/BoostFlowTelemetry.h>
#include <RLGymCPP/Telemetry/WavedashChainTelemetry.h>
#include <RLGymCPP/Telemetry/WavedashTickProbe.h>
#include <RLGymCPP/TeamLayout.h>
#include <RLGymCPP/Rewards/WavedashGainReward.h>
#include <RLGymCPP/Rewards/WavedashChainReward.h>
#include <RLGymCPP/StateSetters/DemoLaneState.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetTouchReward.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetAirTouchReward.h>
#include <RLGymCPP/Telemetry/FlipResetTelemetry.h>
#include <RLGymCPP/Rewards/PlayerBall/FlipResetQualityReward.h>
#include <RLGymCPP/Rewards/PlayerBall/GoalwardAirTouchReward.h>
#include <RLGymCPP/Rewards/FlickRewards.h>
#include <RLGymCPP/Rewards/SupersonicReward.h>
#include <array>
#include <RLGymCPP/Rewards/RolvWavedashReward.h>
#include <RLGymCPP/Rewards/PitchControlAerialReward.h>
#include <RLGymCPP/Rewards/MultiAirTouchReward.h>
#include <RLGymCPP/Rewards/UnifiedAirDribbleReward.h>
#include <RLGymCPP/TerminalConditions/NoTouchCondition.h>
#include <RLGymCPP/TerminalConditions/GoalScoreCondition.h>
#include <RLGymCPP/ObsBuilders/AdvancedObs.h>
#include <RLGymCPP/ObsBuilders/AdvancedObsPadded.h>
#include <RLGymCPP/StateSetters/KickoffState.h>
#include <RLGymCPP/StateSetters/RandomState.h>
#include <RLGymCPP/StateSetters/BallNearCarState.h>
#include <RLGymCPP/StateSetters/AirDrillState.h>
#include <RLGymCPP/StateSetters/AirPlayState.h>
#include <RLGymCPP/StateSetters/BankState.h>
#include <RLGymCPP/StateSetters/WallSetupState.h>
#include <RLGymCPP/StateSetters/NearGoalState.h>
#include <RLGymCPP/StateSetters/CombinedState.h>
#include <RLGymCPP/StateSetters/ZeroBoostState.h>
#include <RLGymCPP/StateSetters/MatchLikeState.h>
#include <RLGymCPP/ActionParsers/DefaultAction.h>

using namespace GGL; // GigaLearn
using namespace RLGC; // RLGymCPP

// Discount factor, shared by the learner's GAE and every PBRS reward (they MUST match or the
// potential terms stop telescoping against GAE). 5.0: tickSkip 8 => 15 actions/sec, so 0.9969
// keeps the ~15s half-life (225 steps). If you change tickSkip, re-derive:
// half-life_s = ln2 / (-ln gamma) / (120/tickSkip).
static constexpr float TRAIN_GAMMA = 0.9969f;
// Pulsar3 (--pulsar3, 2026-11-23): tickSkip 4 / actionDelay 0 (30 Hz) fresh lineage. The potentials' gamma is a runtime value so it can follow the learner's gaeGamma.
static bool g_Pulsar3 = false;
static float g_TrainGamma = TRAIN_GAMMA;      // what MakeEnv threads into BuildRewards; == cfg.ppo.gaeGamma by construction
// 2026-11-26 evening (user-directed): Pulsar3 pays WavedashGainReward (speed gained by the dodge, +25% toward the ball) at 20 instead of
// the per-landing WavedashReward at 12. The CPU comparison run keeps the old one at 1 (and Rolv 0), as the RocketGPU trial does.
static bool g_Pulsar3OldWavedash = false;
static float g_Pulsar3WavedashWeight = 4.f; // 2026-12-06 evening: 3 -> 4 (user-directed; revert 3.f; binary build-uneven/switch/old75); earlier that day 2 -> 3 (revert 2.f; binary build-uneven/switch/old62); 20 -> 15 on 2026-11-27, 15 -> 10 -> 7.5 -> 5 on 2026-11-28, removed 2026-11-29, back at 2 on 2026-12-05, 3 on 2026-12-06, 2 again with the tick-level detector the same day (all user-directed)
static float g_Pulsar3RolvWeight = 0.f;       // 5 -> removed 2026-11-29 (user-directed)
// WavedashChain window, landing to landing (2026-12-08, user-directed: 0.75 -> 0.6 s; revert 0.75f, or 0 = the reward's default 0.75 s).
// Chain-share telemetry: "Wavedash Chain Share 120Hz" stays at 0.75 s (comparable with earlier reads); "... 120Hz Reward Window" uses this value.
static float g_WavedashChainWindowSecs = 0.75f; // 2026-12-10 user-directed: 0.45 -> 0.75 with speed scaling (revert: 0.45f).  2026-12-09 user-directed: 0.5 -> 0.45 (revert: 0.5f); a staged 0.6 was cancelled the same night. 2026-12-09 user-directed: 0.5 -> 0.45 (revert: 0.5f; binary before build-uneven/switch/old92). 2026-12-09 user-directed: 0.6 -> 0.5 (revert: 0.6f; binary before build-uneven/switch/old90). 2026-12-08 22:00 APPLIED (user-directed, after the 3v3-arena/BoostSteal/Offside combined read passed 5/5). Revert: 0.75f (binary backup build-uneven/switch/old83)
static WavedashChainReward::AntiFarm WavedashChainAntiFarm() { WavedashChainReward::AntiFarm a; a.aimFloor = 0.25f; a.cooldownSecs = 4.f; return a; }
static float g_RewardStepScale = 1.f;         // per-step reward terms (BuildRewards stepScale)
static constexpr float PULSAR3_GAMMA = 0.99846f;       // 15 s half-life at 30 Hz: 0.5^(1/450)
static constexpr float PULSAR3_GOAL_GAMMA = 0.9997f;   // ~77 s half-life at 30 Hz: 0.5^(1/2310)

// ---- 4.0: one net for 1v1/2v2/3v3 (team-play program) ------------------------------------
// The 4.0 lineage trains a SINGLE policy across team sizes via a padded obs
// (AdvancedObsPadded: fixed width at MAX_PLAYERS_PER_TEAM, zero-padded slots + presence
// flags, slots shuffled per build so every slot's weights train even while the mix is
// mostly 1v1). PHASE A (this config): every arena is 1v1 — the proven bootstrap; June's
// multi-mode-from-scratch runs diluted touch data 4x and froze, pure-1v1 phase-1 fixed it.
// PHASE B (once 1v1 performs decently): raise FRAC_2V2/FRAC_3V3 — a config-only change,
// checkpoint-compatible because the obs width never changes.
static constexpr int MAX_PLAYERS_PER_TEAM = 3;

// PHASE B arena fractions, applied by arena index with the team arenas at the END of the
// index range (deterministic across restarts). Keeping them at the end means: (a) the
// eval EnvSets that clone this create-func with a small numArenas (so only low indices)
// stay 1v1. The skill tracker gets its OWN create-func (SkillEnvCreateFunc)
// with the same trailing-team layout scaled to its small eval fleet, so PHASE B also
// plays 2v2/3v3 eval matches and wandb gains Rating/2v2 + Rating/3v3; its arena 0 is
// always 1v1, keeping Rating/1v1 continuous across the phase switch (it is also the
// guard key: the Learner tracks arena 0's mode). Keep the fractions + practiceArenaFrac
// well under 1 so a healthy 1v1 match population remains for steering derivation.
// 2026-07-14: the derivation EXCLUDES team-arena rows (steerPractice group 3) - the
// self-only possession labels scored a teammate's race win as "nobody got it", and the
// polluted pool coincided with the gate duty-cycling around zero all PHASE B (wandb).
// Team arenas get their own correctly-team-labeled Steer/PossWin TeamMatch panel
// instead: measurement first, team-mode steering only as its own later experiment.
// EVEN MODE SPLIT (2026-07-19, user-directed): 0.20/0.15 -> 1/3 each. The old
// split left 3v3 at 15% of arenas (~30% of rows; rows scale with players), and
// Rating/3v3 sat flat in the 250-400 band since 15.3B while 1v1 climbed - the
// exposure-starvation read. Equal ARENAS deliberately over-weights team play in
// DATA terms: row share becomes ~17% 1v1 / 33% 2v2 / 50% 3v3 (1v1 keeps ~680
// rows/step - maintenance-level, and its rating is pool-inflated ~6x anyway per
// H2_TRUNCATION.md). Watch: Rating/2v2 + /3v3 slopes (the point), Rating/1v1
// for maintenance (guard bands 200/150 absorb a plateau; a hard 1v1 slide =
// revert the fractions), SPS + GPU memory (numPlayers 3068 -> ~4094, bigger
// inference batches).
// 2026-11-09 (user-directed): 2v2 cut 0.3333 -> 0.1667, so the arena mix goes from 1/3 each to ~1v1 0.5 / 2v2 0.1667 / 3v3 0.3333. Revert: 0.3333f.
// 2026-11-10 (user directed): 2v2 raised back from 0.1667 -> 0.3333. PHASE_B_FRAC_3V3 below is still 0.3333, so the arena mix is 1/3 each (342 1v1 / 341 2v2 / 341 3v3 at 1024 games),
// as confirmed by the trainer log on 2026-11-11 and kept deliberately (user: "Leave 1/3 each"). To get ~1v1 0.5 / 2v2 0.3333 / 3v3 0.1667, lower PHASE_B_FRAC_3V3 to 0.1667f.
static constexpr float PHASE_B_FRAC_2V2 = 0.3333f;
// 2026-12-01 (user-directed): 3v3 0.3333 -> 0.3833, taken from 1v1 (the remainder: 0.3333 -> 0.2834). About 291 1v1 / 341 2v2 / 392 3v3 at 1024 games. Revert: 0.3333f.
// 2026-12-02 (user-directed): 3v3 0.3833 -> 0.4333, taken from 1v1 (remainder 0.2834 -> 0.2334). About 239 1v1 / 341 2v2 / 444 3v3 at 1024 games. Revert: 0.3833f.
// 2026-12-05 (user-approved arena step): 3v3 0.4333 -> 0.3833, back to 1v1 (remainder 0.2334 -> 0.2834). About 291 1v1 / 341 2v2 / 392 3v3 at 1024 games. Revert: 0.4333f.
// 2026-12-08 (user-directed, "Increase 3v3 arenas by 5%"): 3v3 0.3833 -> 0.4333, taken from 1v1 (remainder 0.2834 -> 0.2334). About 239 1v1 / 341 2v2 / 444 3v3. Revert: 0.3833f.
// 2026-12-08 17:15 (user-directed, "Yes revert now"): 3v3 0.4333 -> 0.3833, back to 1v1 (remainder 0.2334 -> 0.2834). About 291 1v1 / 341 2v2 / 392 3v3. Why: since 45.651B 1v1 fell (random start 44.2 -> 43.2, kickoff 53.8 -> 51.0) while 3v3 did not rise (random start 39.3 -> 38.5); 1v1 had dropped from ~13.5% to ~10.7% of training samples. Revert: 0.4333f.
static constexpr float PHASE_B_FRAC_3V3 = 0.3833f;

// AUTOMATIC PHASE-B TRIGGER ("once 1v1 performs decently", made mechanical): when
// Rating/1v1 posts PHASE_B_TRIGGER_STREAK consecutive skill-tracker evals at or above
// PHASE_B_RATING_TRIGGER, the iteration callback below writes the PHASE_B_MARKER file
// into the checkpoint folder, checkpoints, and exits with PHASE_B_RESTART_EXIT_CODE.
// run_trainer.sh treats any nonzero exit as restart -> the relaunch finds the marker and
// builds the PHASE B fleet, resuming the same checkpoint (obs width never changes).
// 1200 sits ~1 noise-band below the measured 1v1 plateau (~1250-1300 on the 3.1 lineage);
// the 3-eval streak filters single-eval noise (band is +-30-50). The marker is
// lineage-scoped: wiping/branching checkpoints_4.0 resets the curriculum with it.
static constexpr float PHASE_B_RATING_TRIGGER = 1200.0f;
static constexpr int PHASE_B_TRIGGER_STREAK = 3;
static constexpr int PHASE_B_RESTART_EXIT_CODE = 99; // nonzero and outside the wrapper's stop set {0,130,143}
static constexpr const char* PHASE_B_MARKER = "PHASE_B_ENGAGED";
// PHASE B policy-LR ramp (2026-11-05, user-directed): on entering PHASE B the policy LR drops to 1/10 of its PHASE A value and rises
// by 1/10 of that value every 50M steps (0.1x, 0.2x ... 1.0x; back to the PHASE A value 450M steps after the marker). The critic LR is
// untouched; the shared trunk follows min(policy, critic) as always (PPOLearner::SetLearningRates). Schedule: Util/PolicyLRRamp.h.
static constexpr int64_t PHASE_B_LR_STEP_TIMESTEPS = 50'000'000;

// Team spirit for the zero-sum reward terms: own*(1-ts) + teamMean*ts - oppTeamMean.
// An algebraic no-op in 1v1 (teamMean == own), so this only changes the 2v2/3v3 arenas.
// 0.0 -> 0.3 (2026-07-14, PHASE B team-play fix, its own lever now that the mode-mix flip
// has landed): at ts=0 teammates were pure competitors for every per-player term
// (TouchAccel/Demo/Boost/AerialTouch/OpposedSave) — the only shared signal was GoalReward.
// 0.3 is the low end of the Necto/Nexto-lineage range (0.3-0.6): teammates now bank 30%
// of each other's touches/demos/saves, weak enough that personal credit still dominates
// data efficiency early. Shipped together with the team-closest BallProximityPotential
// (see BuildRewards below) — both are inert on 1v1 rows by construction.
//   Watch: Rating/2v2 + Rating/3v3 slope vs the pre-change trend; teammate-proximity /
//   double-commit behavior in the 2v2 viz. Revert = set back to 0.0 (resume-compatible,
//   nothing checkpointed depends on it). Escalate toward 0.5 only as its own change.
// 5.0: PHASE-SCHEDULED (PULSAR5.md) - 0.3 while 1v1 dominates (individual credit
// for skill formation, free-rider bounded), 0.6 from PHASE B (shared fate makes
// deferring to the better-placed teammate payoff-neutral - the trust forcing;
// steering the belief failed, research/reports/archive/TRUST_PAIR.md). Set in main() after the phase
// marker is read, before the envs (and their reward stacks) are built.
static float TEAM_SPIRIT = 0.3f;

// 2.6: a faithful revert to the last GOOD state of run 9uz761ua's lineage, on the current
// (fast) codebase.
//
// The forensics (wandb 9uz761ua + git times): the run climbed hard, 0 -> ~1004 Rating/1v1 in
// its first ~10B steps, then at wandb step ~54.4k / ~10.9B timesteps (2026-07-04 18:08 UTC) it
// was resumed from an older checkpoint onto a rebuild that had just ENABLED the proposer + drill
// machinery (commits db1dd87 "Add drill bank and proposer module" -> bc27a81 "Enable Stage 2 and
// Stage 3 proposer settings"). From that point Rating improvement decelerated ~10x - it only
// crept 1004 -> ~1190 over the *next 19B* steps. The last clean commit before that regression is
// cf993b7 "Enable reachability gating for farmable rewards": pure PBRS + reachability GATING,
// no proposer, no drill bank, no HRL. This file reproduces cf993b7's exact reward + training
// config, but on the current codebase so we keep the post-regression SPEED commits (3d344fe/
// 2211cce ~2x throughput, plus the reachability chunk-size tuning) - "current code, config
// reverted", as requested.
//
// What is deliberately NOT here vs. the current (HEAD) config: the goal proposer, the drill bank
// / DrillSetter, the car-proposer head, and the halving of tsPerItr to 100k. None of those were in
// the proven-good era.
//
// AMENDED 2026-07-25: `trainAgainstOldVersions` used to be on this list. It is now ON (see the
// assignment further down). Stating the override explicitly because this paragraph is the run's
// own record of what the 9uz761ua regression cost. The honest position: that flag was never
// individually convicted - it arrived bundled in the same uncommitted edit as the proposer and
// the drill bank, and the proposer is what the measurement blamed for the ~10x deceleration.
// It is on now because the QD league was removed and past selves are the only remaining
// self-play opponent source; if throughput or Elo slope regresses, this flag is the first
// thing to put back to false.

// FRONTIER-9 reward stack (workflow-designed: understand -> research -> 5 competing designs ->
// adversarial red-team+math+integration verification -> synthesis). Replaces SURGICAL-7.
//
// Backbone kept BIT-IDENTICAL to the proven 1132-Elo lineage (B2G 75, TouchAccel 10, Demo 37.5,
// Goal 150 = 272.5 of 299 incumbent weight): the regression lesson was "the proposer broke it, not
// the reward", so this changes only the terms the measurements convicted (TouchHeight's avg-shape
// gradient produced Aerial Touch Ratio 0.00125 after 17B+ steps; per-player proximity/boost were
// the biggest PSD-fitness polluters).
//
// Whole-stack invariant: every component is exactly zero-sum or antisymmetric (nothing gated) ->
// the stack sums to 0 across both players every step, so PSD probe fitness is a pure competitive
// margin instead of being dominated by farmable per-player income. No PBRS is ever gated (breaks
// telescoping). The plain ShotReward is deliberately NOT used: GameEventTracker's shot detector attributes
// the shooter as the team OPPOSITE the threatened net, so a solo player blasting the ball at their
// OWN net (after any opponent touch) arms a phantom shot credited to the opponent. VerifiedShotReward
// (2026-11-05) replaces it: same detector, but only paid when the credited shooter was also the LAST car
// to touch the ball (GameEventTracker verified-shot event). OpposedSaveReward additionally closes the
// matching self-save farm with a last-touch guard.
// === PULSAR3 REWARD STACK (user-directed 2026-11-23, supersedes the first Pulsar3 paste; docs/ledger/H-020.md) ===
// A leaner stack than main 6.1's BuildRewards: flat DemoReward 37.5 only (no OffensiveDemo), no VerifiedShot, ConsecutiveAirTouch, WallJumpToBall, Dribble, CatchBall,
// UnifiedAirDribble, FlipReset family or flat WavedashReward; KickoffRace removed 2026-11-25; AerialTouch 120 / AirIntercept 75 at the scaffold weights; RolvWavedash 5; GoalSpeed 75; Goal
// +-150 until 2026-11-28, then +150 / -127.5 (GoalReward(-0.85f)). Classes are the repo's current ones (e.g. BallProximityPotential is the spacing-aware version).
// stepScale (0.5 at tickSkip 4) multiplies the per-step terms so their cost per second matches tickSkip 8.
// 2026-11-28 FLIP RESET CHAIN (user-directed; docs/reward_scenarios/FlipResetChain_2026-11-28.md). OFF until the bot is better in the air (user): it adds
// the four chain rewards below to the Pulsar3 stack and two reset slices. 2026-12-10 (user-directed, to be switched on at about 51.82B): WallSetupState
// 0.075 and a flip-reset-ready slice 0.05 of resets, BOTH taken from AirDrill only (0.1875 -> 0.0625); the other slices do not move.
// Goal stays 150. Revert after enabling: set to false.
constexpr bool g_Pulsar3FlipChain = true;

std::vector<WeightedReward> BuildRewardsPulsar3(float gamma, float stepScale) {
	// 2026-12-04 (user-approved, docs/reward_scenarios/KickoffRewards_2026-12-04.md): KickoffOutcome's contested gate OFF in Pulsar3. With it, a side that hung
	// back while the other went paid nothing and was spared the standoff charge, and going alone earned 0 (self-play 1v1 kickoffs touched within 3.5 s: 9% at
	// 34.37B). Now any first touch is scored by its result 2 s later. Revert: delete these two lines and pass no config (contestDistUU 1500).
	KickoffOutcomeReward::Config kickoffOutcomeCfg;
	kickoffOutcomeCfg.contestDistUU = 1e9f;
	std::vector<WeightedReward> rewards = {
		{ new BallToGoalPotentialReward(gamma), 75.f },
		{ new ZeroSumReward(new TouchAccelReward(), TEAM_SPIRIT), 10.f },
		{ new ZeroSumReward(new DemoReward(), TEAM_SPIRIT), 168.75f }, /* 2026-12-09 user-directed: 112.5 -> 168.75 (+50%; revert: 112.5f; flat DemoReward only, OffensiveDemo untouched); 2026-12-05 user-directed: 75 -> 112.5 (+50%; revert: 75.f); 2026-12-01 user-directed: 50 -> 75 (+50%); 2026-11-27 user-directed: 37.5 -> 50 */
		// 2026-11-24 (user-directed, from memory of the weights): OffensiveDemo 75, VerifiedShot 25, ConsecutiveAirTouch 60, WallJumpToBall 15 added to the Pulsar3 stack.
		{ new ZeroSumReward(new OffensiveDemoReward(), TEAM_SPIRIT), 100.f }, /* 2026-11-27 user-directed: 75 -> 100 */
		{ new ZeroSumReward(new BallProximityPotentialReward(gamma), TEAM_SPIRIT), 8.f }, /* 2026-12-11 user-directed 6 -> 8 (revert: 6.f, binary before old102); first 4 -> 6 (possession lever, docs/POSSESSION_PROPOSAL_2026-12-11.md; 8 anti-farm tests tests/test_possession_antifarm.cpp): 4 -> 6 (revert: 4.f; binary before: build-uneven/switch/old101) */
		{ new ZeroSumReward(new GuardedPickupBoostReward(), TEAM_SPIRIT), 15.f }, // 2026-12-03 user-directed: 10 -> 15 (revert: 10.f); 6 -> 8 on 2026-11-27, 8 -> 10 on 2026-11-29 (user-directed)
		{ new ZeroSumReward(new AerialTouchReward(), TEAM_SPIRIT), 30.f }, /* 2026-11-28 user-directed: 120 -> 90; 2026-11-29: 90 -> 60; 2026-12-01: 60 -> 30 */
		{ new ZeroSumReward(new AirInterceptPotentialReward(gamma), TEAM_SPIRIT), 50.f }, /* 2026-11-29 user-directed: 75 -> 50 */
		{ new ZeroSumReward(new ConsecutiveAirTouchReward(gamma), TEAM_SPIRIT), 60.f }, /* 2026-11-27 user-directed: 60 -> 120; 2026-11-28: 120 -> 90; 2026-11-29: 90 -> 60 */
		{ new ZeroSumReward(new WallJumpToBallReward(gamma), TEAM_SPIRIT), 15.f },
		{ new ZeroSumReward(new OpposedSaveReward(), TEAM_SPIRIT), 25.f },
		{ new ZeroSumReward(new VerifiedShotReward(), TEAM_SPIRIT), 25.f },
		// 2026-12-04 user-directed: car energy SPLIT into motion (speed + height, weight 20) and stored boost (BoostPotentialReward, weight 30 = the old 20 x 1.5).
		// Together they equal the former single term exactly (same wrapper, same spirit); the point is separate weights and share panels.
		// Revert: replace both lines with { new ZeroSumReward(new CarEnergyPotentialReward(gamma, 1.5f, true), 0.2f), 20.f }.
		// 2026-12-04 user-approved: MOTION weight 20 -> 15 (stored boost stays 30). Revert: 20.f. Score: docs/CAR_ENERGY_TRIM.md. 2026-12-05 user decided to keep 15.
		{ new ZeroSumReward(new CarEnergyPotentialReward(gamma, 0.f, /*linearBoost=*/true), 0.2f /* own team spirit: 80% own car, not TEAM_SPIRIT */), 15.f }, /* 2026-12-04 user-directed: weight 25 -> 20 (docs/CAR_ENERGY_TRIM.md; revert: 25.f); 2026-12-03 user-directed: weight 35 -> 25 (docs/CAR_ENERGY_TRIM.md; revert: 35.f); 2026-12-02 user-directed after the flip audit: stored boost is LINEAR (boost/100) at scale 1.5 instead of sqrt at 2.0 (revert: gamma, 2.0f); 2026-12-01 user-directed: team spirit 0.6 -> 0.2 for this term only; 2026-12-01 user-directed: boost inside the potential 1.5 -> 2.0;2026-11-29 user-directed: weight 25 -> 35 (about 11:4x); boost inside the potential x1.5; 2026-11-28: 32 -> 75, then 75 -> 25 */ // 75 -> 25 on 2026-11-26, 25 -> 50 later that night, 50 -> 32 on 2026-11-27 for about a 40% reward share (all user-directed)
		{ new ZeroSumReward(new BoostPotentialReward(gamma, /*linearBoost=*/true), 0.2f), 22.5f }, /* 2026-12-07 user-directed: 30 -> 22.5 (-25%; boost habits flat since 38B, boost terms ~31% of credit vs Goal 12%; revert: 30.f) */
		{ new TimeCostReward(), 0.01f * stepScale },
		{ new ZeroSumReward(new TeamPressureReward(), TEAM_SPIRIT), 0.2f * stepScale }, /* 2026-11-27 user-directed: 0.15 -> 0.2 (0.1 per step at 30 Hz) */
		// 2026-11-25 (user-directed) KickoffRaceReward (ZeroSum, 60) removed: its 45-step window is 1.5 s at 30 Hz and the earliest kickoff touch comes later, so it paid nothing.
		{ new KickoffOutcomeReward(kickoffOutcomeCfg), 30.f },
		// OffsidePenalty REMOVED 2026-12-06 (user-directed): the bot plays at SSL level now and positions itself well enough that a hand-written
		// 'stay goalside of the ball' penalty only constrains good rotations (it taxed ~1.2% of reward, always against moving upfield). The class stays in
		// Rewards/OffsidePenalty.h (Lab packs and tests use it). Revert: restore the next line, rebuild, restart.
		// { new OffsidePenalty(), 0.15f * stepScale }, /* 2026-11-27 user-directed: 0.1 -> 0.15 (0.075 per step at 30 Hz) */
		{ new OffsidePenalty(), 0.06f * stepScale }, /* 2026-12-12 user-directed: 0.04 -> 0.06 (+50%; revert: 0.04f; trainer paused at 56.940B, not restarted). 2026-12-09 user-directed: 0.02 -> 0.03 -> 0.04 (2x the 0.02 level; revert: 0.02f); 2026-12-08 RE-ADDED (user-directed, "add in offside penalty at 0.02 weight"): 0.02 x stepScale (0.01 per step at 30 Hz), about 1/7 of the old 0.15. Revert: comment this line out again. */
		{ new TooFarFromTheBallPenalty(3000.f, 4000.f, 5000.f, 500.f), 0.2f * stepScale },
		// TeammateSpacingPenalty removed 2026-11-29 (user-directed: suspected of keeping defenders from joining a save), RE-ADDED 2026-12-01 (user-directed) with the same
		// values: (1000, 1500) at 3 x stepScale, a bare per-player penalty in 2v2 / 3v3. Revert: delete the line.
		{ new TeammateSpacingPenalty(1000.f, 1500.f), 3.6f * stepScale }, // 2026-12-09 user-directed: 3 -> 3.6 (+20%; revert: 3.f)
		// TeammateBumpPenalty (new 2026-12-01, user-directed): -1 x 10 for the car that bumps a teammate (0 in 1v1; the victim pays nothing). Revert: delete the line.
		// STAGED, apply at about 49.77B (user 2026-12-09, option A; docs/reward_scenarios/PassingRewards_2026-12-09.md): uncomment, rebuild, restart. Team modes only.
		{ new ZeroSumReward(new CompletedPassReward(), TEAM_SPIRIT), 10.f },
		{ new TeammateBumpPenalty(), 15.f }, // 2026-12-09 user-directed: 10 -> 15 (+50%; revert: 10.f)
		// LIVE from 2026-12-12 (user: enable at 25; was staged 2026-12-11): enemy non-demo bump paid by the speed change it gives the opponent, x2 when the victim is airborne and
		// below 900 uu (recovering, not on the ground). Per-pair cooldown 3 s, ZeroSum. Docs: docs/reward_scenarios/BumpImpulseReward_2026-12-11.md, tests/test_bump_impulse.cpp 16/16.
		// Applied after the opponent-mix read passed (tools/mix_read.py). Revert: comment out the line below, rebuild, stop/start.
		// 2026-12-12 (user): staged weight 5 -> 25. Floor 1150, checked at 30 Hz on the real engine (Lab 14/14). Offline estimate: weight about 50 makes its Reward Share half of
		// DemoReward's (good to a factor of two), so 25 is the first step; read Reward Share % for it after about 100M steps, then step toward 50. See docs/reward_scenarios/BumpImpulseReward_2026-12-12_30Hz.md.
		{ new ZeroSumReward(new BumpImpulseReward(), TEAM_SPIRIT), 25.f },
		// Pinch rewards (new 2026-12-06, user-directed): ground x10, wall x15, ZeroSum. Net 1.0 / opponent side 0.25 x speed (2500 uu/s = 1.0) + goal bonus 4 x speed. Docs: docs/reward_scenarios/PinchReward_2026-12-06.md. Revert: delete the two lines.
		{ new ZeroSumReward(new GroundPinchReward(), TEAM_SPIRIT), 10.f },
		// 2026-12-09 14:3x (user-directed): WallPinch 22.5 REVERTED to 15 after 3 of 5 read checks (pinch rate -10% 1v1 / -6% 2v2 under the higher weight, 1v1 kickoff slipping). 22.5 binary: build-uneven/switch/old85.
		{ new ZeroSumReward(new WallPinchReward(), TEAM_SPIRIT), 15.f },
		{ new ZeroSumReward(new GoalSpeedReward(), TEAM_SPIRIT), 75.f },
		// 2026-11-28 (user-directed): scorer +150 / conceder -127.5 (concedeScale -0.85) again; weight stays 150. Not zero-sum: each goal nets +22.5 per pair.
		// Revert: GoalReward() restores the exact +-150.
		// 2026-12-03 user-directed, with the audit fixes (user: "fix both first"): docs/reward_scenarios/BoostRewards_2026-12-03.md. Revert: delete both lines.
		{ new ZeroSumReward(new SupportingPlayerBoostMaintenanceReward(), TEAM_SPIRIT), 0.75f }, /* 2026-12-04 user-directed: 0.5 -> 0.75 (+50%; revert: 0.5f); 2026-12-03: 1 -> 0.5 before first run */
		{ new BoostStealReward(), 30.f }, /* 2026-12-09 user-directed ("decrease boost steal reward 25%"): 40 -> 30 (revert: 40.f; binary before build-uneven/switch/old86); 2026-12-08 user-directed ("decrease boost steal down to like 40"): 67.5 -> 40 (revert: 67.5f); 2026-12-05 user-directed: 45 -> 67.5 (+50%; revert: 45.f); 2026-12-04 user-directed: 30 -> 45 (+50%) */
		// 2026-12-05 (user-directed, "aim plus 4 s cooldown at weight 5"): pays link 2+ of a chain of productive wavedashes within 0.75 s
		// (docs/reward_scenarios/WavedashChainReward_2026-12-05.md). Anti-farm: pay x (0.25 + 0.75 x cos to ball), and a new chain pays nothing
		// within 4 s of the last paid link. Revert: delete this line (and the include), rebuild, restart; old binary build-uneven/switch/old56.
		{ new ZeroSumReward(new WavedashChainReward(WavedashChainAntiFarm(), WavedashTickProbe::enabled, g_WavedashChainWindowSecs, WavedashChainReward::SpeedScale{ 5.f, 0.15f }), TEAM_SPIRIT), 10.f }, /* window: g_WavedashChainWindowSecs; 2026-12-10 21:45: 15 -> 10 (user-directed, productive wavedashes fell 13-25% at 15; revert 15.f); 2026-12-09 user-directed: 10 -> 20 (revert: 10.f; with the CompletedPass step ~49.76B); 2026-12-08 12:30: 15 -> 10 REVERTED (user-directed, combined read FAILED on 2v2/3v3 random-start); 2026-12-08 08:00: 10 -> 15 (user-directed, queued step 1 after the MatchLike step-2 read; revert 10.f); 2026-12-06 evening: 7.5 -> 10 (user-directed; revert 7.5f); earlier 5 -> 7.5 (revert 5.f) */
		// UnifiedAirDribble (new 2026-12-09, user-directed; audit docs/reward_scenarios/UnifiedAirDribble_2026-12-08.md, tests 12/12 + 5/5): pays a roof-touch air dribble toward goal; wheel-side touches pay x2 opening a run, x3 inside one (cfg). ZeroSum, weight 4, no stepScale (pays per touch). Revert: delete these lines; binary backup build-uneven/switch/old85.
		{ new ZeroSumReward(new UnifiedAirDribbleReward([]{ UnifiedAirDribbleReward::Config c; c.wheelOpenMul = 2.f; c.wheelTouchMul = 3.f; c.resetMul = 2.f; return c; }()), TEAM_SPIRIT), 5.f }, // 2026-12-09 user-directed: UnifiedAirDribble 4 -> 5 (revert: 4.f). 2026-12-10 user-directed: only REAL flip resets pay double (resetMul 2; revert: remove it)
		{ new GoalReward(-0.85f), 150 }
	};
	// WAVEDASH REWARDS REMOVED from Pulsar3 (user-directed 2026-11-29): both weights are 0, and a zero weight is not added (so no reward-share
	// panel either). The P2GPU comparison mode still sets its own weights. Restore: WavedashGain 5 / Rolv 5 above.
	if (g_Pulsar3RolvWeight > 0)
		rewards.push_back({ new RolvWavedashReward(), g_Pulsar3RolvWeight });
	if (g_Pulsar3WavedashWeight > 0)
		rewards.push_back({ g_Pulsar3OldWavedash ? static_cast<Reward*>(new WavedashReward()) : static_cast<Reward*>(new WavedashGainReward(WavedashTickProbe::enabled)), g_Pulsar3WavedashWeight });
	if (g_Pulsar3FlipChain) {
		// The two shaping terms convert their per-step amounts with the step time themselves: no stepScale.
		rewards.push_back({ new ZeroSumReward(new FlipResetSetupReward(true), TEAM_SPIRIT), 45.f });
		rewards.push_back({ new ZeroSumReward(new FlipResetApproachReward(true), TEAM_SPIRIT), 90.f });
		rewards.push_back({ new ZeroSumReward(new FlipResetQualityReward(), TEAM_SPIRIT), 60.f });
		rewards.push_back({ new ZeroSumReward(new GoalwardAirTouchReward(), TEAM_SPIRIT), 30.f });
	}
	return rewards;
}

// stepScale (Pulsar3, 2026-11-23): multiplies the PER-STEP terms (TimeCost, TeamPressure, Offside, TooFar, TeammateSpacing) so their per-SECOND cost stays that of the
// tickSkip-8 run when the step rate changes (tickSkip 4 => 2x the steps per second => stepScale 0.5). PBRS potentials and one-shot event rewards are unaffected.
std::vector<WeightedReward> BuildRewards(float gamma, float stepScale = 1.f) {
	return {
		// ---- Proven core: bit-identical economics to the 1132-Elo run -------------
		// Ball->goal potential (Nexto state_quality). Antisymmetric between teams, so ALREADY
		// zero-sum - no ZeroSum wrapper (that would silently 2x it). exp() concentrates credit at
		// the goal mouth and refunds rolled-back balls in full. gamma MUST equal the learner's
		// gaeGamma (threaded from TRAIN_GAMMA) or the potential stops telescoping against GAE.
		{ new BallToGoalPotentialReward(gamma), 75.f },

		// Touch quality (Nexto touch_accel): pays the impulse a touch gives the ball (a return of a fast ball pays too), limited by a per-player high-water
		// mark of ball speed that an opponent touch resets (no re-pay for speed regained), ~10 total up to 110kph (2026-11-03),
		// zero-sum so touches can't be co-farmed. Produced the 1933uu/s goal speed.
		// 2026-11-09: Weight decreased 10 -> 7.5 at ~19B steps (user-directed) to reduce the incentive to hit the ball hard for its own sake and give room to the possession/aerial mechanics.
		// 2026-11-13: Weight restored 7.5 -> 10 (user-directed; it was 10 before the 2026-11-10 decrease).
		{ new ZeroSumReward(new TouchAccelReward(), TEAM_SPIRIT), 10.f },

		// Demo: unchanged pair swing (75 = goal/2). TEAM_SPIRIT is 0 in PHASE A (was 0.5 once,
		// an algebraic no-op in 1v1 that misleadingly implied a halving living in the weight).
		// 2026-11-08: Increased weight from 37.5 -> 50 (user-directed) to increase the bot's demo rate.
		// 2026-11-09: OffensiveDemoReward pays the same 50 at most, scaled by where the victim was (DemoGeometry.h): x(0.4..1.0) in 2v2/3v3,
		// 1.0 in 1v1. Full value only for a victim inside (or within 400 uu of) the lane between the ball and the two opposing posts, near the ball. Revert: replace with `new DemoReward()`.
		// 2026-11-10: Weight increased 50 -> 75 (user-directed). Best demo now pays 75 (the old flat 50 x 1.5), the worst 0.4 x 75 = 30. This is +50%, the step-rule limit.
		// 2026-11-12: Weight increased 75 -> 125 (user-directed). Best demo now pays 125, the worst 0.4 x 125 = 50. NOTE this is +67%, beyond the usual +50% step rule: user's explicit call.
		// 2026-11-12 (user-directed): OffensiveDemoReward 125 -> 75 and the flat DemoReward re-added at 37.5 (below). Doctrine: get the COARSE, low-conditional reward
		// to a high enough frequency first, then rely on the conditional one to refine placement. Stacked, a demo pays 37.5 + 75 x (0.4..1.0) = 67.5..112.5
		// (both ZeroSum x TEAM_SPIRIT). Revert: delete the DemoReward line, OffensiveDemoReward back to 125.
		// 2026-11-12: OffensiveDemoReward weight increased 75 -> 93.75 (+25%, user-directed). Stacked with the flat DemoReward (46.875) a demo pays 84.4..140.6.
		// 2026-11-12 (later): 93.75 -> 117.19 (+25%, user-directed).
		// 2026-11-13: OffensiveDemoReward 117.19 -> 58.59 (-50%, user-directed).
		// 2026-11-13: OffensiveDemoReward 58.59 -> 117.18 (+100%, user-directed). Revert: 58.59.
		{ new ZeroSumReward(new OffensiveDemoReward(), TEAM_SPIRIT), 117.18f },
		// 2026-11-12: Flat DemoReward weight increased 37.5 -> 46.875 (+25%, user-directed; coarse-rewards-first).
		// 2026-11-12 (later): 46.875 -> 58.59 (+25%, user-directed). Stacked demo payout 105.5..175.8.
		// 2026-11-13: flat DemoReward 58.59 -> 29.30 (-50%, user-directed). Stacked demo payout now 52.7..87.9.
		// 2026-11-13: flat DemoReward 29.30 -> 58.60 (+100%, user-directed). Stacked payout now 105.4..175.8. Revert: 29.30.
		{ new ZeroSumReward(new DemoReward(), TEAM_SPIRIT), 58.60f },

		// ---- Hygiene conversions (PSD fitness cleanup) ----------------------------
		// Proximity race: ZeroSum of an exact PBRS is still exact PBRS (Psi = Phi_own - Phi_opp),
		// so policy-invariance holds while the stack's biggest per-player PSD polluter becomes "be
		// closer to the ball than the opponent". Weight halved (7.5 -> 4) since the ZS swing
		// doubles. Never gate a potential.
		// SPACING-AWARE TEAM POTENTIAL since 2026-11-03 (was team-closest since 2026-07-14): Phi = the alive team cars sorted by ball distance,
		// weighted 1, 1/2, 1/4 and cut by a crowding discount between neighbours (full below a 500uu distance gap, none past 1600uu), scaled so the
		// largest potential is 1.08 in 1v1, 2v2 and 3v3 (one weight for all modes). The closest man counts fully, the second and third still pay at a lower rate, and stacking on the
		// ball is worth less than spreading. Identical in 1v1. TODO: tune the 500/1600uu bounds and the 1/2 decay on real 2v2/3v3 results.
		{ new ZeroSumReward(new BallProximityPotentialReward(gamma), TEAM_SPIRIT), 4.f },

		// Boost economy: demo-respawn guarded (mandatory under ZeroSum - without it the demoer is
		// charged for the victim's respawn tank), raised 4 -> 6, UNGATED. Zero-sum replaces the
		// gate as anti-farm: mutual pad cycling cancels, denial is a real 1v1 skill, and gating a
		// ZS term breaks its symmetry (positive side muted, mirror charged in full).
		// 2026-11-07: Weight increased 6 -> 7 to increase the bot's boost pad pickup rate. 
		{ new ZeroSumReward(new GuardedPickupBoostReward(), TEAM_SPIRIT), 7.f },

		// ---- The frontier terms ----------------------------------------------------
		// Aerial STRIKE (replaces gated ZeroSum(TouchHeight) 15): AND of sustained flight and a
		// genuinely-high ball, impulse-scaled, ~0.8s refire cooldown. Pays exactly 0 for everything
		// the bot currently does (ground strikes, wall pins, 193uu hop-pokes). UNGATED: the gate
		// structurally discounts never-achieved states and made the old ZS pair net-negative.
		// 5.0 SCAFFOLD WEIGHT (2026-07-16, user-directed "massively incentivize"):
		// 50 -> 120, near goal-scale (deliberately < Goal 150). On a fresh run the
		// drills produce accidental aerial touches from birth; this weight decides
		// how hard each accident is reinforced during the formative window. Zero-sum,
		// impulse-scaled, 0.8s cooldown - bounded and unfarmable in sum. ANNEAL LATER:
		// once aerial-touch share establishes (see docs/SCAFFOLD_ANNEAL_PLAN.md: a manual, pre-registered rule; no automatic trigger exists), step back toward 50 so the
		// mature style isn't permanently air-warped.
		// 2026-11-07: Weight decreased 120 -> 50 at 5.8B steps. Bot is hitting high balls in different gamemodes more consistently now, so the formative window is over and the anneal plan calls for a step back toward 50.
		// 2026-11-08: Weight decreased 50 -> 30 at 12B steps. Bot is still hitting aerials more than other mechanics so decreasing weight to 30 to reduce the incentive for aerials and increase the incentive for other mechanics.
		// 2026-11-09: Weight decreased 30 -> 20 at ~19B steps (user-directed). Continuing the scaffold anneal (120 -> 50 -> 30 -> 20) now that aerial touches are established.
		{ new ZeroSumReward(new AerialTouchReward(), TEAM_SPIRIT), 20.f },

		// Pre-touch aerial approach potential: pays the jump-and-climb toward a high ball
		// immediately, refunds the whiff - the gradient that exists BEFORE the first air touch
		// ever lands. Exact PBRS: telescopes to ~0 net, cannot be farmed. NEVER gate.
		// 5.0 SCAFFOLD: 20 -> 40 (denser pre-touch climb credit for the formative
		// window; exact PBRS, same guarantees at any weight; anneal with AerialTouch)
		// 2026-11-09: Weight decreased 75 -> 50 at ~19B steps (user-directed). Scaffold anneal, same direction as AerialTouch; exact PBRS, so no income to farm at either weight.
		{ new ZeroSumReward(new AirInterceptPotentialReward(gamma), TEAM_SPIRIT), 50.f },


		// THE defensive signal (the stack's first): engine-refereed save, guarded so only
		// genuinely opponent-created shots pay. Its offensive counterpart is VerifiedShotReward below (plain
		// ShotReward is phantom-farmable, see file header). UNGATED - the gate's attack-oriented level is lowest exactly in the
		// own-half states where saves fire.
		{ new ZeroSumReward(new OpposedSaveReward(), TEAM_SPIRIT), 25.f },

		// VERIFIED SHOT (2026-11-05, user-directed weight 10): +1 to the engine-credited shooter, only when that player was also the last
		// car to touch the ball (no own-net phantom shots). ZeroSum charges the other team. Not yet audited in the Lab.
		// 2026-11-05 Updated weight to match OpposedSaveReward at 25.f
		{ new ZeroSumReward(new VerifiedShotReward(), TEAM_SPIRIT), 25.f },

		// TEMPO CREDIT (2026-07-16, user-directed; see CarEnergyPotentialReward for the
		// full farm-proof): total mechanical energy as exact PBRS - instant local
		// credit for momentum decisions, loop-farming impossible by telescoping,
		// climbs untaxed (PE in the sum), ball half already covered by TouchAccel.
		// ACTIVE since 2026-07-16 (user-directed, deployed in the overnight EMERGENCE
		// sequence a few hours behind RC1). REBALANCE-1: 6 -> 15 (pace unmoved at
		// weight 6 over 4B steps - emergence_check.json; farm-proof by telescoping,
		// so the weight is a pure credit-density knob).
		// 15 -> 75 (user-directed): a further 5x on the same knob. UNMEASURED ON THIS
		// LINEAGE - it rode uncommitted through the 6M and residual cold starts and was
		// only recorded 2026-07-25 during the dead-code audit. Static extrapolation from
		// REWARD_SHAPING.md's measured table puts 75 near 60% of per-step credit density,
		// which would make tempo the dominant shaping term - that is an extrapolation, not
		// a measurement. OPEN: re-measure per-term credit share on the resid lineage and
		// either justify 75 or walk it back. See research/reports/DEAD_CODE_AUDIT.md Q11.
		// 75 -> 25 (2026-11-04, user-directed, after the reward audit: one big-pad pickup from empty was worth +73 weighted, half a Goal;
		// at 25 it is +24). Lower again if its measured credit share is too high; the formula is unchanged.
		{ new ZeroSumReward(new CarEnergyPotentialReward(gamma), TEAM_SPIRIT), 75.f },

		// ESCALATE-1 (2026-07-16, user-directed): small time cost - urgency vs the
		// measured stall/hover pathology. 0.01 -> ~4.5 per 30s episode (15Hz steps
		// at tickSkip 8), 3% of a goal.
		{ new TimeCostReward(), 0.01f * stepScale },

		// TEAM PRESSURE (2026-07-19, user-directed; RLGym-PPO-guide item): someone
		// must be on the ball. -0.15/step (~ -2.25/s; a 5s collective lapse costs
		// ~7% of a goal) while no alive teammate is near the ball or closing on it.
		// SMOOTHED 2026-11-03: the charge is the smoothstep of a projected distance
		// (d - 2s x min(closing speed, 1000)) over a 2000-3000uu window instead of two
		// hard cliffs, and a demolished player's own row is 0. Team-level, <= -1 per
		// step in every mode (see TeamPressureReward - shadow defense counts as
		// pressure by construction, so this bites only on genuine collective
		// disengagement). TODO: tune tau / cap / window on real results.
		// Zero-sum: charged relative to the opponent's own pressure state; mutual
		// passivity cancels (accepted - TimeCost still taxes it). Watch
		// Rewards/TeamPressureReward and the next aerial-census conversion read.
		{ new ZeroSumReward(new TeamPressureReward(), TEAM_SPIRIT), 0.15f * stepScale },

		// KICKOFF RACE (2026-07-20, user-directed: net losses come from conceded
		// kickoff goals). Zero-sum, time-decayed first-touch reward, GATED on the
		// kickoff being contested (see KickoffRaceReward) so an opponent's delay
		// kickoff can't farm us into committing. Fires once per kickoff episode
		// (~the KickoffState reset slice), inert otherwise. Weight 60: after the
		// 2026-11-02 fixes (3 s window, same-step touches all paid) a straight-rush
		// first touch (step 31-40) pays 1 - k/45 = 0.31-0.11, i.e. +19..+7 weighted, and
		// an exact tie cancels in the zero-sum; small in the stack average since it
		// only fires on kickoff resets.
		// DELIBERATELY OFF (2026-11-03, user-directed): add it, with KickoffOutcome, only after the bot hits the ball and scores, so the
		// kickoff terms do not give an early strong signal (ZeroSum charges the loser of every contested race). Audited and fixed
		// 2026-11-02 (docs/REWARD_CHANGE_LOG.md); re-enable by restoring the line below at weight 60 and re-reading the log.
		// 2026-11-05 Uncommented after 1.5B steps of Phase A, bot can hit the ball consistently now.
		// 2026-11-05 decreased weight from 40 down to 20. adding KickoffOutcomeReward at 20.f
		// 2026-11-05 decreased weight from 20 down to 10. updated KickoffOutcomeReward weight to 30.f
		// 2026-11-07 commented out KickoffRaceReward after 5.8B steps, currently phase B to diversify kickoff strategy a bit in favor of KickoffOutcomeReward.
		// { new ZeroSumReward(new KickoffRaceReward(), TEAM_SPIRIT), 10.f },

		// CONSECUTIVE AIR TOUCHES (2026-10-27): chain of airborne touches without landing
		// (aerial dribble / juggle). Exact PBRS: Phi = 1 - exp(-(streak-1)/2); landing refunds
		// the whole chain, so tap-land-tap nets ~0 and it cannot be farmed. Pays nothing for a
		// lone air touch (AerialTouch's job), so it only matters once first aerial touches
		// exist. 40 = chain total stays well under AerialTouch 120 per strike. Each touch is weighted by
		// AerialTouch's ball-height scale, (z-150)/1300 clamped to [0,1], by softness, car height and ball horizontal speed
		// (MultiAirTouch's), an opponent touch ends the chain, and the potential has a control-distance gate 150..1100 uu (2026-11-03). Measured
		// 12% of credit density at 30 in REWARD_SHAPING.md §3.4. Watch Rewards/ConsecutiveAirTouchReward.
		// 2026-11-07: Weight increased 40 -> 80 (user-directed) because the bot can now hit aerials consistently.
		// 2026-11-08: Weight increased 80 -> 120 (user-directed) because the bot can now hit aerials consistently, and this is the next step in the aerial chain.
		{ new ZeroSumReward(new ConsecutiveAirTouchReward(gamma), TEAM_SPIRIT), 120.f },
			
		// WALL-JUMP-TO-BALL (2026-10-27): exact PBRS, active only after leaving a wall into
		// the air, Phi = exp(-dist/1410). Rewards wall exits toward the ball; exits away from
		// it pay ~0. Measured only 0.064% of credit density (fires ~5e-4 per player-step), so it is a
		// cheap option on a skill the bot rarely shows, not a driver. Gate to watch:
		// Player/Wall Drive Frac - if it's ~0 the bot never reaches the walls and this term
		// cannot fire. NEVER gate (breaks telescoping).
		// 2026-11-02: the 0.064% figure predates a detector fix. OnWall() used the body-contact flag, which a car
		// riding a wall on its wheels never sets, so the term could (almost) never fire; it now reads the car's roof
		// direction (REWARD_CHANGE_LOG). Weight lowered 60 -> 30 (2026-11-02, user-directed) because one wall exit near the ball is worth ~+19 at 30 (+38 at 60); re-measure the share (log: act if it exceeds 2%).
		// 2026-11-07: Weight increased 30 -> 40 (user-directed) because the bot can now hit aerials consistently.
		{ new ZeroSumReward(new WallJumpToBallReward(gamma), TEAM_SPIRIT), 40.f },

		// ======================================================================================
		// PORTED FROM RLGymBot_v3 (branch v3-reward-port) - ALL DISABLED. Do not enable any of these without
		// the pre-registered test pass this repo requires (none has been run against a game state in this
		// repo except PassingSetupReward's 7-scenario harness). Weights/spirits are v3's PHASE_3_GOLD live
		// block (v3 CURRENT_PHASE) unless noted. v3 ran ~40 rewards at once; pulsar's stack is ~12 with a
		// zero-sum invariant, so these weights are a starting reference, not a recommendation.
		// Notes: "team" = returns 0 / meaningless in 1v1 (needs 2v2+). "static metrics" = the class keeps
		// static atomic counters that nothing in pulsar reads yet.
		// ======================================================================================
		// -- Kickoff
		// Uncommented KickoffOutcomeReward on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 20.f weight. 
		// Increased weight from 20.f to 30.f on 2026-11-05 after 1.75B steps of Phase A, KickoffRaceReward seems less good.
		{ new KickoffOutcomeReward(), 30.f },                    // v3 Gold 12 (Silver 20). static metrics. Overlaps KickoffRaceReward.
		// ^ audited and fixed 2026-11-03 (possession by latest touch step, contested gate, standoff 3.5 s). DELIBERATELY OFF: add it only
		//   after the bot hits the ball and scores, because a random policy sits in standoff and would eat a flat -0.6 x weight per kickoff.
		// { new KickoffStandoffPenalty(), 70.f },                  // v3 Gold 70 (Diamond 300). terminal-step only; static metrics.
		// -- Positioning penalties. Offside and TooFar apply in 1v1 too (no teammate => offside is never "covered", so the full penalty applies; TooFar has a 1v1 threshold). Only TeammateSpacing is team-only.
		// Uncommented OffsidePenalty on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 0.2f weight.
		// 2026-11-09: Weight decreased 0.2 -> 0.1 (user-directed).
		{ new OffsidePenalty(), 0.1f * stepScale },                        // v3 Gold 0.3. raw range [-6,0] so worst case -1.8/step.
		// Uncommented TooFarFromTheBallPenalty on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 0.2f weight.
		{ new TooFarFromTheBallPenalty(3000.f, 4000.f, 5000.f, 500.f), 0.2f * stepScale },  // v3 Gold 0.3 (thresholds 1v1/2v2/3v3, ramp half-width).
		// Uncommented TeammateSpacingPenalty on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 1.f weight in preparation for Phase B. 
		// The 1v1 case is inert by construction (returns 0).
		// 2026-11-07: Weight increased 1 -> 2 (user-directed) to increase the bot's spacing from teammates.
		{ new TeammateSpacingPenalty(1000.f, 1500.f), 2.f * stepScale },     // v3 Gold 3.0 (thresholds 2v2/3v3). Team only: returns 0 in 1v1.
		// -- Scoring / touch
		// Uncommented GoalSpeedReward on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 50.f weight. (1/3 of a goal)
		// 2026-11-13: Weight increased 50 -> 75 (+50%, user-directed).
		{ new ZeroSumReward(new GoalSpeedReward(), TEAM_SPIRIT), 75.f },  // v3 Gold 300 (Plat 120, Diamond 70, spirit 1.0). Needs eventState.goal from the GameEventTracker facade - unverified. static metrics.
		// { new ZeroSumReward(new TouchBallToGoalAccelReward(), 0.3f), 30.f },  // v3 Gold 30; v3 used it INSTEAD OF TouchAccelReward - pulsar has TouchAccel (10) live, so they overlap.
		// -- Rotation (team). ProgressiveRotation wraps Retreat + InstantSpacing + RoleAwareness, so it overlaps the three below it; v3 Gold ran all at 3.
		// { new ActiveSupportingPositionReward(), 3.f },           // v3 Gold 3 (Plat 7). 2v2+ only (game size >= 4). static metrics shared across instances.
		// { new RetreatAfterTouchReward(RotationPhase::CHAMPION_PLUS), 3.f },
		// { new InstantSpacingTransitionReward(RotationPhase::CHAMPION_PLUS), 3.f },
		// { new RoleCycleTransitionReward(RotationPhase::CHAMPION_PLUS), 3.f },
		// { new ProgressiveRotationReward(RotationPhase::CHAMPION_PLUS), 3.f },
		// -- Passing (team). Need ObsBuilder ballPredSlices > 0 (state.ballPred); PassingSetup pays 0 without it. v3 had both DISABLED in Gold (live in Plat: 45 / 22).
		// { new ZeroSumReward(new PassingSetupReward(), 0.5f), 15.f },
		// { new ZeroSumReward(new ReceivingPassReward(), 0.5f), 15.f },
		// -- Dribble / flick. v3 Gold: Dribble and CatchBallOnCar DISABLED (live in Plat: 2.0 / 0.8); DribbleMastery, Flick, AdvancedFlick live.
		// { new ZeroSumReward(new DribbleReward(), TEAM_SPIRIT), 0.5f },
		// Uncommented DribbleMasteryReward on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 0.5f weight.
		// Commented out DribbleMasteryReward on 2026-11-05 - too easy to farm at this weight.
		// Uncommented DribbleMasteryReward on 2026-11-08 after 9.2B steps of Phase B. Added at 0.25f weight. Audited the reward 2026-11-08.
		// 2026-11-08: Weight increased 0.25 -> 0.5 (user-directed) to increase the bot's dribble mastery rate.
		// 2026-11-09: Weight doubled 0.5 -> 1.0 (user-directed).
		{ new ZeroSumReward(new DribbleMasteryReward(), TEAM_SPIRIT), 1.0f },
		// Uncommented CatchBallOnCarReward on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 0.5f weight.
		// Commented out CatchBallOnCarReward on 2026-11-05 - too easy to farm at this weight.
		// Uncommented CatchBallOnCarReward on 2026-11-08 after 9.2B steps of Phase B. Added at 0.25f weight. Audited the reward 2026-11-08.
		// 2026-11-09: Weight doubled 0.25 -> 0.5 (user-directed).
		{ new ZeroSumReward(new CatchBallOnCarReward(), TEAM_SPIRIT), 0.5f },
		// Uncommented FlickReward on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 10.f weight.
		// Commented out FlickReward on 2026-11-05 - too easy to farm at this weight.
		// { new ZeroSumReward(new FlickReward(), TEAM_SPIRIT), 10.f },
		// { new ZeroSumReward(new AdvancedFlickReward(), 0.3f), 5.f },
		// -- Movement / aerial
		// RETIRED 2026-11-01: SupersonicReward - speed/energy is already priced by CarEnergyPotentialReward. Do not re-enable (bare positive income term; see docs/reward_scenarios/SupersonicReward_2026-11-01.md).
		// Uncommented RolvWavedashReward on 2026-11-05 after 1.75B steps of Phase A, bot can hit the ball consistently now. Added at 3.f weight.
		// 2026-11-07: Weight increased 3 -> 4 (user-directed) to increase the bot's wavedash rate.
		// 2026-11-12 (user-directed): RolvWavedashReward weight 5 -> 2.5 (the file said 4.f at this edit; the request named 5) and the simple WavedashReward (CommonRewards.h:
		// pays 1.0 on landing on the step after a flip began airborne) added at 5.f, NOT zero-sum (bare per-player income, ~5 per wavedash: farmable only by repeating
		// wavedashes, each needs a jump+flip+landing cycle). Telemetry: Wavedash/* panels count WavedashReward::Condition. Revert: delete the WavedashReward line, Rolv back to 4.
		{ new RolvWavedashReward(), 2.5f },                      // v3 Gold 20. wavedash = landing on a step where the car is/was flipping: check at tickSkip 8.
		// 2026-11-12: Weight increased 5 -> 6.25 (+25%, user-directed; coarse-rewards-first).
		// 2026-11-12 (later): 6.25 -> 7.81 (+25%, user-directed).
		// 2026-11-12 (later): 7.81 -> 10 (user-directed).
		// 2026-11-13: 10 -> 5 (-50%, user-directed).
		{ new WavedashReward(), 5.f },                          // CommonRewards.h: 1.0 on the landing step after a flip began airborne. Bare, not zero-sum.
		// { new ZeroSumReward(new PitchControlAerialReward(), 0.3f), 12.f },   // v3 Gold 12. needs a jump/pitch/second-jump sequence within 0.55s: check at tickSkip 8.
		// { new ZeroSumReward(new MultiAirTouchReward(), 0.3f), 50.f },        // v3 Gold 50 (Plat 60). Overlaps ConsecutiveAirTouchReward (40) already live..
		// 2026-11-07: Added UnifiedAirDribbleReward at 5.8B steps (bot can already aerial at this point, so the formative window is over). Weight 2: a single roof-side touch is worth ~+1.5 at 2 
		// (audit 2026-11-07). The raw sequence cap is 65, so 2 ~ one goal. Watch for ceiling/juggle farming: if the bot's air-touch rate climbs without goals, cut the weight.
		// 2026-11-09: Weight doubled 2 -> 4 (user-directed). Raw cap 65, so 4 ~ two goals at the cap; watch for ceiling/juggle farming.
		{ new ZeroSumReward(new UnifiedAirDribbleReward(), TEAM_SPIRIT), 4.f },     // v3 Plat 40 does NOT carry over: raw sequence cap is 65, so 2 ~ one goal (audit 2026-11-07).
		//   Needs state.ballPred; 2.0s horizon (v3: 4s). Pays only from the 2nd roof-side touch; tests/test_unified_air_dribble.cpp.

		// FlipResetReward re-enabled 2026-11-07 at user-directed weight 90 (60% of a goal) after the audit fix (wheels-first geometry,
		// touch-step-or-next event; tests/test_flip_reset_reward.cpp). Pays ballFrac in [0,1] per reset, <= 1 per second. Paired with
		// AirPlayState (0.15 of resets). Watch for ceiling/juggle farming: if resets/hour climbs without goals, cut the weight.
		// 2026-11-07: Weight increased 90 -> 120 to increase likelihood of hitting flip resets.
		{ new ZeroSumReward(new FlipResetReward(), TEAM_SPIRIT), 120.f },

		// FLIP-RESET SHAPING (2026-11-09, user-directed; docs/reward_scenarios/FlipResetShaping_2026-11-09.md). Two stage rewards in front of FlipReset 120:
		//  Setup 10   : ground control of the ball toward a wall/backboard/corner in the attacking half, scaled by boost (ramp 0.2..1 over 0..50), leaky-bucket capped.
		//  Approach 20: after that setup the ball goes airborne; post-apex closing/underside/speed-match terms plus a one-shot contact bonus
		//               (vz -600..+100 best -250, car 30-60 deg below the ball, away from the goal, handbrake x1.25).
		// ONE lever with FlipReset: judge by FlipReset events per hour vs Goal rate; revert (delete both lines) if resets stay ~0 after ~500M steps,
		// or if the bot farms wall carries (Setup share of per-term |r| > ~10%) without launches.
		{ new ZeroSumReward(new FlipResetSetupReward(), TEAM_SPIRIT), 10.f },
		{ new ZeroSumReward(new FlipResetApproachReward(), TEAM_SPIRIT), 20.f },
		// 2026-11-11 (user-directed): COARSE flip-reset reward, no geometry/height gates: pays 1.0 when the player touched the ball on the previous step and
		// HasFlipReset() has just turned true (false -> true). Weight 30 is a starting guess (a quarter of FlipReset 120). Coarse on purpose: a wall/ramp exit
		// without jumping also sets HasFlipReset(), so a touch just before one pays too; FlipReset/* telemetry (After Touch vs Any) measures it.
		// Revert: delete this line.
		// 2026-11-12: Weight increased 30 -> 120 (user-directed, 4x; now equal to FlipReset's old 120). Watch FlipReset/After Touch Rate vs Any Rate: if the gap
		// (wall/ramp exits farmed for the coarse edge) widens instead of After Touch growing with real resets, revert to 30.
		// 2026-11-12: Weight decreased 120 -> 60 (user-directed) when FlipResetAirTouchReward (below) took over the high-ball share.
		// 2026-11-12: Coarse FlipResetTouchReward weight increased 60 -> 75 (+25%, user-directed; coarse-rewards-first). The Air variant (120) is unchanged.
		// 2026-11-12 (later): coarse FlipResetTouchReward DECREASED 75 -> 56.25 (-25%, user-directed).
		// 2026-11-12 (later): COMMENTED OUT (user-directed); FlipResetAirTouchReward carries flip-reset credit alone. FlipReset/* telemetry still reads its predicates.
		// Revert: uncomment (weight was 56.25).
		// { new ZeroSumReward(new FlipResetTouchReward(), TEAM_SPIRIT), 56.25f },
		// 2026-11-12 (user-directed): FlipResetAirTouchReward = the same rule, but only when the ball was above z=400 at the touch. Stacks with the line above:
		// a high-ball reset pays 60 + 120 = 180, a low-ball/wall one 60. Telemetry: FlipReset/Air After Touch Rate. Revert: delete this line, set the above back to 120.
		// 2026-11-12: FlipResetAirTouchReward weight increased 120 -> 150 (+25%, user-directed). A high-ball reset now pays 75 + 150 = 225 (> Goal 150).
		// 2026-11-12 (later): 150 -> 187.5 (+25%, user-directed). High-ball reset now pays 56.25 + 187.5 = 243.75.
		// 2026-11-12 (later): 187.5 -> 250 (user-directed; > Goal 150, now the only flip-reset term).
		// 2026-11-13: 250 -> 125 (-50%, user-directed).
		{ new ZeroSumReward(new FlipResetAirTouchReward(), TEAM_SPIRIT), 125.f },

		// The objective. 2026-11-09 (user-directed): scorer +150 (scored weight 1.00) / conceder -127.5 (concede weight 0.85).
		// DELIBERATELY NOT zero-sum any more: every goal now nets +22.5 across the pair (see docs/REWARD_CHANGE_LOG.md).
		// Revert: GoalReward() (concedeScale -1) restores the exact +-150.
		{ new GoalReward(-0.85f), 150 }
	};
}

// Steered-practice arena split (set in main() from cfg.steering before the Learner is built;
// the Learner applies the SAME first-N rule for row tagging + collection steering, so these
// two sites agree by construction). 0 = feature off = every arena is a normal match arena.
static int g_NumPracticeArenas = 0;


// Team-mode arena split (set in main(): zero in PHASE A, the PHASE_B_FRAC_* fractions once
// the phase marker exists). Team arenas occupy the END of the index range — see the
// PHASE_B_FRAC_2V2 comment for why.
static int g_NumGames = 0;
static int g_NumArenas2v2 = 0;
static int g_NumArenas3v3 = 0;
// UNEVEN ARENAS (2026-11-26, user-directed): 2v1 / 3v1 / 3v2 arenas on the trailing indices (RLGymCPP/TeamLayout.h). Off unless the
// --pulsar3 checkpoint folder holds the marker file below (its content is the share of arenas, empty = the default). Enable: write the
// marker and restart. Revert: delete it and restart. The reference battery and gauntlet stay symmetric.
static int g_NumArenasUneven = 0;
static constexpr const char* UNEVEN_MARKER = "UNEVEN_ARENAS";
static constexpr float UNEVEN_DEFAULT_FRAC = 0.15f;

// Same trailing-team layout for the skill tracker's own small eval fleet (set in main()
// alongside the split above; zero in PHASE A). Separate from the training split because the
// eval EnvSet has its own numArenas — cloning the training create-func there would land every
// eval arena on a low (= 1v1) index, which is exactly why Rating/2v2 / Rating/3v3 never
// appeared in wandb after the flip.
static int g_SkillNumArenas = 0;
static int g_SkillArenas2v2 = 0;
static int g_SkillArenas3v3 = 0;

// Phase-B trigger state (iteration callback below)
static bool g_PhaseB = false;
static int g_PhaseBStreak = 0;
static int64_t g_PhaseBEngageTs = -1;   // timestep the PHASE B marker was written at (-1: not in PHASE B / unreadable)
static float g_PhaseBLRScale = 1.f;   // policy-LR scale currently applied by the PHASE B ramp

// EXPLOITER RUN (--exploiter-auto / --slot N; docs/EXPLOITERS.md): goal-only reward, kickoff-only resets, and always
// the PHASE B fleet (1v1/2v2/3v3), whatever the main run's phase. Set in main() before the Learner is built.
static bool g_ExploiterMode = false;
// External-bot exploiter (docs/GCO_EXPLOITER_PLAN.md): trains on GCO main's env (reset mix, no-touch ending with penalty), not
// the plain exploiter's kickoffs, so its carried-over critic keeps seeing the return structure it was trained on.
static bool g_ExploiterExternal = false;

// GCO RUN (--gco; docs/GCO.md): main's opponents with the exploiter's env (goal-only reward, kickoffs, PHASE B fleet)
static bool g_GCOMode = false;
// 2026-11-14 (user-directed): `--gco` is now GCO ON THE CURRENT MAIN LINEAGE (6.1: ball-prediction obs, GELU nets, all four external bots,
// the 6.0 exploiter pool), seeded from checkpoints_6.1 into its own folder. The original 5.3-lineage GCO is `--gco-5.3` (g_GCOLegacy).
static bool g_GCOLegacy = false;
// --gco-fresh (docs/GCO_PURE_SELFPLAY_ARM.md section 9): a TRUE fresh start, 1v1 only, goal-only reward, pure self-play (no old versions, bots or exploiters
// in training), its own folder. The ordinary --gco run is untouched by this flag.
static bool g_GCOFresh = false;
static const char* GCO_FRESH_CHECKPOINT_FOLDER = "checkpoints_gco_fresh";
// --gco-fresh2 (2026-11-19, user-directed): the second fresh start. Same as --gco-fresh (1v1, pure self-play, goal-only) with its own folder, a near-goal-heavy
// reset mix and the V-dagger composition-critic twins ON (docs/GCO_FRESH2.md). --gco-fresh itself is unchanged so the first run can still be resumed.
static bool g_GCOFresh2 = false;
static const char* GCO_FRESH2_CHECKPOINT_FOLDER = "checkpoints_gco_fresh2";
// --gco-fresh3 (2026-11-19, user-directed): the ablation of fresh2 - the SAME reset mix and everything else, V-dagger twins OFF (docs/GCO_FRESH3.md).
static bool g_GCOFresh3 = false;
static const char* GCO_FRESH3_CHECKPOINT_FOLDER = "checkpoints_gco_fresh3";
// --gco-fresh4 (2026-11-20, docs/GCO_CRITIC_HEADS_FRESH.md): fresh3's exact config (mix, twins off) plus the detached critic measurement heads (GGL_CRITIC_HEADS=1 is set below).
static const char* GCO_FRESH4_CHECKPOINT_FOLDER = "checkpoints_gco_fresh4";
static const char* GCO_FRESH4C_CHECKPOINT_FOLDER = "checkpoints_gco_fresh4c"; // H-010: fresh4 with the heads COUPLED (GGL_HEADS_COUPLE=0.1), forked from a fresh4 checkpoint
// --gco-fork-ctrl|kick|opp (2026-11-20, docs/GCO_POSTWALL_FORKS.md): post-wall arms forked from run 1's final checkpoint, each in its own folder checkpoints_gco_fork_<arm>.
// ctrl = nothing changed (control); kick = Kickoff slice 0.35; opp = old versions as training opponents at 0.30. Built on ConfigureGCOFresh (1v1, goal-only, twins off).
static bool g_GCOForkKick = false;
static const char* GCO_CHECKPOINT_FOLDER = "checkpoints_gco_6.1";
static const char* GCO_LEGACY_CHECKPOINT_FOLDER = "checkpoints_gco";
// What a 20s no-touch timeout costs every car in a GCO game, in goals (a goal is +-1)
static constexpr float GCO_TIMEOUT_PENALTY = 0.5f;
// GCO's mode split, for training and the skill tracker alike: 1/3 of the arenas each. Rows scale with players, so the
// data share is 1 : 2 : 3 (17% / 33% / 50%), on purpose: 2v2 and 3v3 are the more complex modes. 14.76B-14.8B ran
// 6/12, 4/12, 2/12 (30% / 40% / 30% of rows); 6/11, 3/11, 2/11 would give even rows.
static constexpr float GCO_FRAC_2V2 = 1.f / 3;
static constexpr float GCO_FRAC_3V3 = 1.f / 3;
// The main lineage GCO is seeded from (--gco-5.3 seeds from 5.3: a different obs, so the two lineages can't cross)
static const char* GCO_SOURCE_FOLDER = "checkpoints_6.1";
static const char* GCO_LEGACY_SOURCE_FOLDER = "checkpoints_5.3";

// BALL-PREDICTION OBS (6.0 lineage, 2026-11-01, user-directed): the padded obs gains the ball's predicted pos + vel
// every 0.25s out to 2s (8 slices, 48 floats, appended after the presence flags; AdvancedObsPadded.h). The common
// format among the RLBot botpack's GigaLearn bots (GalactusV2 samples 0.25/0.5/1/1.5/2s). Shape-breaking, so it is
// its own lineage from step 0: main (checkpoints_6.0) and its exploiters use it; GCO keeps the 5.3 obs so its
// checkpoints still load. Set in main() before the Learner (and so every env) is built.
static bool g_BallPredObs = false;
static constexpr int BALL_PRED_SLICES = 8;
// Exploiters are lineage-scoped: an exploiter's net has its lineage's obs width, so main 6.0 can't import the 5.3/GCO
// lineage's finished exploiters (or restart from them). The GCO lineage keeps the original folder.
static const char* MAIN_EXPLOITERS_FOLDER = "exploiters_6.0";
static const char* GCO_EXPLOITERS_FOLDER = "exploiters";


// Render mode only (GGL_RENDER_TEAM_SIZE, set in main()): the viewer's single arena plays
// this team size regardless of the curriculum split. 0 = not in render mode. The padded obs
// makes any size checkpoint-compatible, so the viewer can watch 1v1/2v2/3v3 off the same run.
static int g_RenderTeamSize = 0;

// Optimistic-Critic Ladder: impossible-control drill family (LADDER.md 3.2) on the
// LAST N arenas of the 1v1 block - the SAME rule the Learner uses for row tagging
// and the injection mask, so the two sites agree by construction. Trailing indices
// keep the low-index eval clones clear.
static int g_NumImpossibleArenas = 0;
static bool IsImpossibleArena(int index) {
	if (g_NumImpossibleArenas <= 0)
		return false;
	int n1 = g_NumGames - g_NumArenas2v2 - g_NumArenas3v3 - g_NumArenasUneven; // 1v1 block = [0, n1)
	return index >= n1 - g_NumImpossibleArenas && index < n1;
}

// Shared env body for the training and skill-eval create-funcs: everything except the
// team size and the practice-terminal decision is identical (and the skill tracker
// overwrites eval rewards/state setters/terminal conditions anyway — for eval arenas only
// the arena's team size, the obs builder and the action parser matter).
// orangePlayers < 0: the same number as blue (every caller but the uneven training arenas)
static EnvCreateResult MakeEnv(int playersPerTeam, bool practiceArena, int orangePlayers = -1) {
	// NoTouch 10 -> 20 (2026-07-16, user hypothesis): the timeout truncation was
	// cutting dead-play episodes before RECOVERY could ever be experienced - the
	// re-enter-play trajectory never existed in the data (same shape as the takeoff
	// finding: states past the cut can't be learned). 20s doubles the recovery
	// window and lets TimeCost's idle penalty accumulate into a real signal, while
	// keeping the anti-freeze bound and the reset/curriculum throughput.
	std::vector<TerminalCondition*> terminalConditions = {
		new NoTouchCondition(20),
		new GoalScoreCondition()
	};

	auto arena = Arena::Create(GameMode::SOCCAR);
	if (orangePlayers < 0)
		orangePlayers = playersPerTeam;
	// Blue and orange alternate, as before; a bigger team's extra cars follow
	for (int i = 0; i < RS_MAX(playersPerTeam, orangePlayers); i++) {
		if (i < playersPerTeam)
			arena->AddCar(Team::BLUE);
		if (i < orangePlayers)
			arena->AddCar(Team::ORANGE);
	}

	EnvCreateResult result = {};
	result.actionParser = new DefaultAction();
	// Padded team obs (4.0): fixed 230-dim for any team size up to 3v3 (51 header + 6x29
	// player slots + 5 presence flags). Ball@0 and self@51 offsets match AdvancedObs exactly,
	// which the steering landing sims and analysis tooling rely on. NOT weight-compatible
	// with the 3.1 lineage's 109-dim AdvancedObs checkpoints - 4.0 is a fresh run.
	// Slot shuffling OFF in the viewer: it draws from a clock-seeded engine, so with it on
	// the same game state yields a different obs (and can yield a different action) every
	// build — which makes the control panel's rewind unable to replay a play. Training
	// keeps it on; the policy is trained slot-invariant, so the viewer loses nothing.
	// 6.0: + 8 ball-prediction slices (g_BallPredObs), 230 -> 278.
	result.obsBuilder = new AdvancedObsPadded(MAX_PLAYERS_PER_TEAM, /*shuffleSlots=*/g_RenderTeamSize == 0,
		g_BallPredObs ? BALL_PRED_SLICES : 0);
	// The proven cf993b7 reset mix - effective near-ball share 0.55 (0.35 ground + 0.20 aerial
	// drill), no drill-replay slice (that came with the drill bank in the regression).
	// Aerial drill, REVERSE CURRICULUM: classically the car spawns ALREADY AIRBORNE and
	// climbing at an overhead ball, boost-fed, so it only has to COMPLETE the touch
	// (replaced the old ground-ring drill that let the bot wait the ball down - 0.1%
	// aerial touches after 17B steps). ALTITUDE ANNEALING (2026-07-15, AERIAL_GAP.md):
	// that curriculum stopped one stage early - at 30.3B the bot completes from mid-air
	// (44%, touches above goal height) but from the GROUND converts 0/300 (jumps 98%,
	// reaches z>500 only 9%): the jump->boost-climb transition was never in the training
	// (D=0) toward grounded takeoff (D=1), gated on the live aerial-conversion EMA.
	if (g_ExploiterMode && !g_ExploiterExternal) {
		// Exploiters (ported from RLGymBot_v3): goals scored/conceded only and natural kickoffs only. An exploiter's
		// job is to WIN against a frozen target, so main's shaping (which describes how main should play) would only
		// pull it back toward main's own style. Same terminal conditions as main.
		result.stateSetter = new KickoffState();
		result.terminalConditions = terminalConditions;
		result.rewards = { { new GoalReward(), 1.f } };
		result.arena = arena;
		return result;
	}
	if (g_GCOMode || g_ExploiterExternal) {
		// GCO (docs/GCO.md): goal-only like an exploiter, but on main's reset mix below (it was kickoffs only until
		// 12.81B, 2026-11-01). The 20s no-touch timeout is a real ending here, not a truncation: it costs every car
		// GCO_TIMEOUT_PENALTY, so neither team gains by keeping the ball dead (no bootstrapped value hides the cost).
		delete terminalConditions[0];
		terminalConditions[0] = new NoTouchCondition(20, /*truncate=*/false);
		result.rewards = {
			{ new GoalReward(g_ExploiterExternal ? -0.85f : -1.f), 1.f }, // external exploiter: concede -0.85 (see ConfigureExploiter)
			{ new NoTouchTimeoutPenalty(20), GCO_TIMEOUT_PENALTY },
		};
	} else {
		result.rewards = g_Pulsar3 ? BuildRewardsPulsar3(g_TrainGamma, g_RewardStepScale) : BuildRewards(g_TrainGamma, g_RewardStepScale);
	}
	if (g_GCOFresh) {
		// FRESH-START GCO reset mix (user-directed 2026-11-18): the live mix's five 20% slices with air drill and air play cut to 10% each and the
		// freed 20% given to NearGoalState (ball and players near a goal, a denser goal signal for a policy that has never scored). Fixed and
		// non-adaptive. Revert: do not pass --gco-fresh.
		// 2026-11-18 at ~1B steps (user-directed, after the acquisition wall broke: touches 15x, goals 2x, time-in-air 0.87 -> 0.44):
		// NearGoal 0.20 -> 0.10, BallNearCar 0.20 -> 0.24, AirDrill 0.10 -> 0.13, AirPlay 0.10 -> 0.13. Kickoff/Random unchanged.
		// Revert: restore 0.20/0.20/0.10/0.10/0.20/0.20 (BallNearCar/NearGoal/AirDrill/AirPlay/Kickoff/Random).
		// REVERTED the same day (user-directed): the mix is back to 0.20/0.10/0.10/0.20/0.20/0.20 as launched; see docs/GCO_PURE_SELFPLAY_ARM.md section 13.
		if (g_GCOForkKick) {
			// FORK ARM K (docs/GCO_POSTWALL_FORKS.md section 3): Kickoff 0.19 -> 0.35, every other slice of run 1's final mix scaled by 0.65/0.81 and rounded (sum 1.00).
			result.stateSetter = new CombinedState({
				{ new BallNearCarState(600, 900), 0.16f },
				{ new AirDrillState(), 0.07f },
				{ new AirPlayState(), 0.07f },
				{ new KickoffState(), 0.35f },
				{ new RandomState(true, true, false), 0.11f },
				{ new NearGoalState(), 0.16f },
				{ new NearGoalState(1600, 3200), 0.08f },
			});
			result.terminalConditions = terminalConditions;
			result.arena = arena;
			return result;
		}
		if (g_GCOFresh2 || g_GCOFresh3) {
			// FRESH2 reset mix (shared by fresh3, the no-twins ablation) (user-directed 2026-11-19): NearGoal 30%, the far "kinda near goal" NearGoal(1600,3200) 20%, and the remaining 50% split evenly over
			// the five other setters (10% each). Fixed and non-adaptive. See docs/GCO_FRESH2.md.
			result.stateSetter = new CombinedState({
				{ new NearGoalState(), 0.30f },
				{ new NearGoalState(1600, 3200), 0.20f },
				{ new BallNearCarState(600, 900), 0.10f },
				{ new AirDrillState(), 0.10f },
				{ new AirPlayState(), 0.10f },
				{ new KickoffState(), 0.10f },
				{ new RandomState(true, true, false), 0.10f },
			});
			result.terminalConditions = terminalConditions;
			result.arena = arena;
			return result;
		}
		result.stateSetter = new CombinedState({
			// 2026-11-19 (user-directed, at ~3.1B steps): NearGoalState(1600, 3200) added as a sibling slice at 0.10 (same setter, ball 1000 uu deeper
			// than the near one: 1600..3200 uu in front of the attacked goal line vs 600..2200). Donors: Random 0.20 -> 0.14, BallNearCar/AirDrill/
			// AirPlay/Kickoff -0.01 each; the proven near slice stays 0.20. Revert: remove the far line and restore Random 0.20, BallNearCar 0.20,
			// AirDrill 0.10, AirPlay 0.10, Kickoff 0.20.
			{ new BallNearCarState(600, 900), 0.19f },
			{ new AirDrillState(), 0.09f },
			{ new AirPlayState(), 0.09f },
			{ new KickoffState(), 0.19f },
			{ new RandomState(true, true, false), 0.14f },
			{ new NearGoalState(), 0.20f },
			{ new NearGoalState(1600, 3200), 0.10f },
		});
		result.terminalConditions = terminalConditions;
		result.arena = arena;
		return result;
	}
	AirDrillState* airDrill = new AirDrillState();
	// 2026-11-27 (user-directed): Pulsar3 only, KickoffState 0.20 -> 0.25 of all resets, the other four slices 0.20 -> 0.1875 each. Other lineages keep
	// five equal slices. Revert: set kickoffShare to 0.20f.
	// 2026-12-07 (user-directed, applied at about 42.5B): Pulsar3 kickoff 0.25 -> 0.20, the freed 0.05 goes to RandomState only (0.1875 -> 0.2375).
	// Why: kickoff play is strong (Nexto goals against within 5 s 0.15%) while random-start gauntlets run 8-12 points under kickoff ones
	// (3v3 worst), and the 0.20 -> 0.25 raise missed its own prediction (LESSONS_SIM P9.A1). Revert: kickoffShare 0.25f, randomExtra 0.f.
	const float kickoffShare = g_Pulsar3 ? 0.20f : 0.20f;
	const float randomExtra = g_Pulsar3 ? 0.05f : 0.f;
	const float wallShare = (g_Pulsar3 && g_Pulsar3FlipChain) ? 0.10f : 0.f; // 2026-12-10 user-directed: 0.075 -> 0.10 (from AirDrill; revert 0.075f)
	const float resetReadyShare = (g_Pulsar3 && g_Pulsar3FlipChain) ? 0.05f : 0.f;
	const float otherShare = (1.f - kickoffShare - randomExtra) / 4.f;
	const float airDrillShare = otherShare - wallShare - resetReadyShare; // pays for the two slices above
	// 2026-12-04 (user-directed, docs/ZERO_BOOST_RESET_PLAN.md): Pulsar3 only, 2v2 / 3v3 only, 27% of the BallNearCar and Random resets start with EVERY car at 0 boost
	// (about 10% of team-mode resets). Revert: set zeroBoostChance to 0.f.
	const float zeroBoostChance = 0.f; // removed 2026-12-04 (failed its 34.23B final read; user: remove after the 3v3 verdict). Was: g_Pulsar3 ? 0.27f : 0.f
	// 2026-12-04 second slice (user-directed): a further 27% of the same resets start with one random team at 0 boost and the other at 100. Revert: 0.f.
	const float oneSidedBoostChance = 0.f; // reverted 2026-12-04 14:00 (3v3 five-bot guard broke; user chose this lever). Was: g_Pulsar3 ? 0.27f : 0.f
	// 2026-12-07 MATCH-LIKE STARTS (user-directed, docs/SMART_RANDOM_STATE.md sections 5-6; auto-applied by tools/queued_steps.py 0.5B after the
	// BoostPotential cut; the user waived the viewer sign-off). Pulsar3 only, same-size teams only: 10% of all resets taken from Random
	// (0.2375 -> 0.1375), split over the nine families by the per-mode weights of section 5. Each family is its own slice ("MatchLike F1"...),
	// so one family can be reverted alone with weight 0. Revert all: matchLikeShare 0.f (Random back to 0.2375).
	const bool matchLikeOn = g_Pulsar3 && (orangePlayers == playersPerTeam);
	// 2026-12-08 (user-directed, after the read in docs/SMART_RANDOM_STATE.md: 3v3 36.7 vs target 37.8, every guard passed): 3v3 ONLY
	// 0.10 -> 0.15, so 3v3 Random 0.1375 -> 0.0875; 1v1 and 2v2 unchanged and act as the comparison. Revert: 0.10f for every mode.
	const float matchLikeShare = matchLikeOn ? (playersPerTeam >= 3 ? 0.15f : 0.10f) : 0.f;
	static const float kMatchLikeMix[3][MatchLikeState::FAMILY_N] = {
		{ 0.20f, 0.30f, 0.25f, 0.10f, 0.10f, 0.05f, 0.f, 0.f, 0.f },           // 1v1: F7/F8 need a teammate
		{ 0.15f, 0.20f, 0.15f, 0.10f, 0.10f, 0.05f, 0.10f, 0.075f, 0.075f },  // 2v2
		{ 0.10f, 0.20f, 0.20f, 0.10f, 0.05f, 0.05f, 0.10f, 0.10f, 0.10f },    // 3v3
	};
	// 2026-12-12 DRILL BANK (docs/DRILL_BANK_CYCLE.md): a static, hand-swapped bank of fuzzed states mined from goals the bot conceded, taken from
	// Random. OFF (0): kDrillBankShare is 0, so this slice has weight 0 and the mix is bit-for-bit what it was. To switch on, put a bank file at
	// drill_bank/bank_<N>v<N>.txt (next to the working directory of the trainer) and set kDrillBankShare (user decision, pre-registration first).
	// With the file missing or emptied every drill-bank reset falls back to RandomState, i.e. exactly the donor slice. Revert: 0.f.
	constexpr float kDrillBankShare = 0.f;
	const std::string drillBankPath = "drill_bank/bank_" + std::to_string(playersPerTeam) + "v" + std::to_string(playersPerTeam) + ".txt";
	const float bankShare = (g_Pulsar3 && kDrillBankShare > 0.f && (orangePlayers == playersPerTeam) && std::filesystem::exists(drillBankPath)) ? kDrillBankShare : 0.f;
	const int mlMode = RS_CLAMP(playersPerTeam, 1, 3) - 1;
	auto mlW = [&](int f) { return matchLikeShare * kMatchLikeMix[mlMode][f]; };
	result.stateSetter = new CombinedState({
		// Ground touch bootstrap - the proven anti-freeze state
		// 2026-11-11: Weight decreased 0.30 -> 0.25 (user-directed) to make room for AirPlayState (0.15 -> 0.20).
		// 2026-11-13 (user-directed): DemoLaneState 0.10 added; carved from BallNearCar 0.25 -> 0.20 and RandomState 0.15 -> 0.10 (AirPlay, which was just raised, untouched).
		// Revert: delete the DemoLane line, BallNearCar 0.25, Random 0.15.
		{ new ZeroBoostState(new BallNearCarState(600, 900), zeroBoostChance, oneSidedBoostChance), otherShare },
		// Aerial takeoff/climb-to-touch drill (the completion rung)
		{ airDrill, airDrillShare },
		// ADVANCED-AIR SEEDING (2026-07-20, user-directed): flip-reset-ready +
		// air-carry setups so the ZERO-RATE mechanics get VISITED - reward alone
		// can't shape unentered states. Strong 0.15 slice (biggest single air-
		// exposure lever this run has had); paired with FlipResetReward. Carved
		// from RandomState (0.30->0.25) and Kickoff (0.15->0.10).
		// 2026-11-11 (user-directed): AirPlayState gained a WALL_TO_AIR mode (ball rolling 300..2300 uu/s at a side wall / corner / backboard with one blue car behind it,
		// docs/reward_scenarios/AirPlayWall_2026-11-11.md): 30% of its resets. Weight raised 0.15 -> 0.20 the same day (user-directed; carved from BallNearCar 0.30 -> 0.25),
		// so of ALL resets: wall 6%, flip-reset-ready 7% (was 7.5%), air-carry 7% (was 7.5%).
		// Revert: new AirPlayState(900, 0.5f, 1500, 3000, 0.0f) at 0.15 restores the old mix exactly.
		// 2026-11-12 (user-directed): AirPlayState 0.20 -> 0.30, carved from RandomState 0.25 -> 0.15 (the user gave no donor; Random is the broad catch-all and keeps 0.15).
		// Of ALL resets now: wall 9%, flip-reset-ready ~10.5%, air-carry ~10.5%. Revert: 0.20 / Random 0.25.
		// 2026-11-17 (user-approved, docs/GCO_RESET_MIX.md P1): AirPlayState 0.30 -> 0.20, KickoffState 0.10 -> 0.20. The kickoff phase is 7-9x
		// under-represented in training rows vs match time (1.1/0.43/0.35% vs 9.2/3.2/2.3% in 1v1/2v2/3v3) and the 1v1 gauntlet reads 0/96
		// first touches. Of ALL resets now: wall 6%, flip-reset-ready 7%, air-carry 7%. Shared by main and --gco.
		// Revert: AirPlay 0.30, Kickoff 0.10.
		// 2026-12-10 (user-directed): with the flip chain on, resetFrac 0.5 -> 0.8 (more flip-reset-ready, fewer air carries). Revert: new AirPlayState().
		{ new AirPlayState(900, (g_Pulsar3 && g_Pulsar3FlipChain) ? 0.8f : 0.5f), otherShare },
		{ new KickoffState(), kickoffShare },
		// Sole source of chaotic/defensive/air-recovery states (bounds widened to corners/goal lines)
		// 2026-11-13 (user-directed): DemoLaneState removed from the mix (header/test kept); its 0.10 went to RandomState 0.10 -> 0.20. BallNearCar stays 0.20.
		{ new ZeroBoostState(new RandomState(true, true, false), zeroBoostChance, oneSidedBoostChance), otherShare + randomExtra - matchLikeShare - bankShare },
		// 2026-11-28: wall carry / wall pop / under-the-ball starts (weight 0 unless g_Pulsar3FlipChain)
		{ new WallSetupState(), wallShare },
		// 2026-12-07 match-like starts, one slice per family (weights above; 0 outside Pulsar3 and in uneven arenas)
		{ new MatchLikeState(MatchLikeState::F1_NEUTRAL), mlW(MatchLikeState::F1_NEUTRAL) },
		{ new MatchLikeState(MatchLikeState::F2_COUNTER), mlW(MatchLikeState::F2_COUNTER) },
		{ new MatchLikeState(MatchLikeState::F3_DEFEND), mlW(MatchLikeState::F3_DEFEND) },
		{ new MatchLikeState(MatchLikeState::F4_OFFENCE), mlW(MatchLikeState::F4_OFFENCE) },
		{ new MatchLikeState(MatchLikeState::F5_LOOSE), mlW(MatchLikeState::F5_LOOSE) },
		{ new MatchLikeState(MatchLikeState::F6_LOW_BOOST), mlW(MatchLikeState::F6_LOW_BOOST) },
		{ new MatchLikeState(MatchLikeState::F7_ESCORT), mlW(MatchLikeState::F7_ESCORT) },
		{ new MatchLikeState(MatchLikeState::F8A_PASS_RECV), mlW(MatchLikeState::F8A_PASS_RECV) },
		{ new MatchLikeState(MatchLikeState::F8B_PASS_MAKE), mlW(MatchLikeState::F8B_PASS_MAKE) },
		// 2026-12-10: flip-reset-ready only (AirPlayState with resetFrac 1, no wall mode); weight 0 unless g_Pulsar3FlipChain
		{ new AirPlayState(900, 1.f, 1500, 3000, 0.f), resetReadyShare },
		// 2026-12-12 drill bank (weight 0 unless kDrillBankShare > 0 and the bank file exists)
		{ new BankState(drillBankPath, new RandomState(true, true, false)), bankShare },
	});
	// 2026-12-07 per-slice telemetry: names for the "Slice <name>/..." panels (order must match the list above).
	((CombinedState*)result.stateSetter)->WithNames({ "BallNearCar", "AirDrill", "AirPlay", "Kickoff", "Random", "WallSetup",
		"MatchLike F1", "MatchLike F2", "MatchLike F3", "MatchLike F4", "MatchLike F5", "MatchLike F6", "MatchLike F7", "MatchLike F8a", "MatchLike F8b", "FlipResetReady", "DrillBank" });
	result.terminalConditions = terminalConditions;

	result.arena = arena;

	return result;
}

// Create the RLGymCPP environment for each of our games (the TRAINING fleet).
// PHASE A: every arena is 1v1. PHASE B raises FRAC_2V2/FRAC_3V3, putting team modes on the
// trailing indices — the padded obs keeps the net identical either way, so the phase switch
// is checkpoint-compatible.
EnvCreateResult EnvCreateFunc(int index) {
	// Render viewer: one arena, team size picked by GGL_RENDER_TEAM_SIZE (never a
	// practice arena). MATCH-LIKE VIZ (2026-07-16, user request): kickoff-only
	// resets and goal-only terminals - no drill-mix spawns, no NoTouch cutoff - so
	// the viewer shows continuous real games incl. dead-play recovery, instead of
	// the training reset mix truncating every stall.
	if (g_RenderTeamSize > 0) {
		EnvCreateResult r = MakeEnv(g_RenderTeamSize, false);
		delete r.stateSetter;
		r.stateSetter = new KickoffState();
		for (TerminalCondition* tc : r.terminalConditions)
			delete tc;
		r.terminalConditions = { new GoalScoreCondition() };
		return r;
	}
	const TeamSizes sizes = ArenaTeamSizes(index, g_NumGames, g_NumArenas2v2, g_NumArenas3v3, g_NumArenasUneven);
	EnvCreateResult result = MakeEnv(sizes.blue, index < g_NumPracticeArenas, sizes.orange);
	return result;
}

// Create-func for the skill tracker's eval fleet: the same trailing-team layout, scaled to
// the eval EnvSet's g_SkillNumArenas, so PHASE B evals also play 2v2/3v3 and per-mode Elo
// (Rating/2v2, Rating/3v3) reaches wandb. Arena 0 is always 1v1 — it feeds the render
// sender, and Rating/1v1 (the guard/trigger key) stays continuous across the flip. Never
// a practice arena: eval matches must keep full consequences.
EnvCreateResult SkillEnvCreateFunc(int index) {
	if (g_SkillNumArenas > 0 && index >= g_SkillNumArenas) { // the uneven rating arenas, appended after the symmetric ones
		const TeamSizes sizes = UnevenShape(index - g_SkillNumArenas);
		return MakeEnv(sizes.blue, false, sizes.orange);
	}
	int playersPerTeam = 1;
	if (g_SkillNumArenas > 0 && index >= g_SkillNumArenas - g_SkillArenas3v3)
		playersPerTeam = 3;
	else if (g_SkillNumArenas > 0 && index >= g_SkillNumArenas - g_SkillArenas3v3 - g_SkillArenas2v2)
		playersPerTeam = 2;
	return MakeEnv(playersPerTeam, false);
}

// Create-func for the exploiter stack's deterministic eval arenas (ExploiterEval): 1v1 / 2v2 / 3v3 in rotation, so
// every mode gets the same number of arenas and the per-mode quotas stay even. Used by exploiter runs (vs their
// target) and by the main run (vs imported exploiters); the eval overwrites rewards, state setters and terminals.
EnvCreateResult ExploiterEvalEnvCreateFunc(int index) {
	return MakeEnv(1 + index % MAX_PLAYERS_PER_TEAM, false);
}

// --exploiter-target name -> external bot kind (false = unknown name)
static bool ExternalTargetKind(const std::string& name, ExternalBotKind* out) {
	ExternalBotKind kind;
	if (name == "galactus")      kind = ExternalBotKind::GALACTUS_V2;
	else if (name == "chronos")  kind = ExternalBotKind::CHRONOS_V2;
	else if (name == "dice")     kind = ExternalBotKind::DICE;
	else if (name == "nexto")    kind = ExternalBotKind::NEXTO;
	else return false;
	if (out) *out = kind;
	return true;
}

// === EXPLOITER SETTINGS (ported from RLGymBot_v3's ConfigureExploiterSettings; docs/EXPLOITERS.md) ===
// Exploiter runs: tools/run_exploiter.sh --slot N (./GigaLearnBot --exploiter-auto --slot N) trains exploiters back to
// back. Slot 0 is the MAIN exploiter (plays a frozen snapshot of the newest main checkpoint); slot 1 is the LEAGUE
// exploiter (plays the snapshot plus the newest main policy versions and finished exploiters, the ones it loses to
// most). Plain ./GigaLearnBot is main training, which imports finished exploiters through the exploiter pool.
// Live switches without restarting anything: build/exploiters/CONTROL.json.
static void ConfigureExploiterSettings(LearnerConfig& cfg) {
	cfg.exploiter.sourceCheckpointFolder = cfg.checkpointFolder; // Main run's checkpoints, where new snapshots come from
	cfg.exploiter.slotRoles = { "main", "league" };
	cfg.exploiter.mainComputeShare = 0.5f;      // Together: main gets half of numGames, the two slots a quarter each
	cfg.exploiter.togetherGamesScale = 0.875f;  // ...of 1024 * 0.875 = 896: main 448, slots 224 each
	// VRAM caps, of the 3090's 24 GiB, sized so all three stay under 90% of the card: Windows holds 2.5-3.6 GiB and
	// each process's CUDA context ~0.5 GiB on top of these, so 0.36 + 2 * 0.16 lands at <= ~21.6 GiB. Measured
	// 2026-10-31 (after the collect-stream fix in Learner.cpp): main at a 12.5k minibatch peaks ~5.8 GiB allocated
	// (~9.5 GiB reserved on its every-16th-iteration eval spike; the allocator frees cache before OOMing at the cap).
	// Main also halves its miniBatchSize when together (see the split below).
	cfg.exploiter.mainVramFraction = 0.36f;
	cfg.exploiter.slotVramFraction = 0.16f;
	cfg.exploiter.leagueMaxMain = 16;           // League capacity: 16 newest main policy versions...
	cfg.exploiter.leagueMaxExploiters = 16;     // ...+ 16 newest finished exploiters (32 combined, plus the snapshot)

	// A run ends at whichever comes first, then writes SUMMARY.json + FINISHED (main can import it) and the slot's
	// wrapper starts the next run
	cfg.exploiter.maxTimesteps = 500'000'000;   // Step cap (raise to 1B later; 0 = run until stopped)
	cfg.exploiter.earlyStopWinRate = 0.70f;     // Deterministic headline vs the target (mean over 1v1/2v2/3v3)...
	cfg.exploiter.earlyStopGames = 192;         // ...of this many games (64 per mode)...
	cfg.exploiter.earlyStopInterval = 25'000'000; // ...every this many exploiter steps
	cfg.exploiter.evalGames = 504;              // Step-0 baseline, periodic and final evals (168 per mode)
	cfg.exploiter.tsPerEval = 500'000'000;
	cfg.exploiter.evalArenas = 12;              // 4 per mode
	cfg.exploiter.evalEnvCreateFn = ExploiterEvalEnvCreateFunc;

	cfg.exploiter.policyLRStartScale = 0.1f;    // Policy LR starts at 10%...
	cfg.exploiter.explainedVarThreshold = 0.5f; // ...until the critic explains half the (goal-only) return variance...
	cfg.exploiter.policyLRRampSteps = 100'000'000; // ...then ramps to 100% over this many steps
	cfg.exploiter.opponentLossFloor = 0.05f;    // League opponent weight = loss rate + this, so none drops to zero

	// Adaptive restart: a new run starts from an unused, finished exploiter of the same role that wins 20-50% vs the
	// role's target (closest to 50%), else from the main snapshot
	cfg.exploiter.restartGames = 96;            // Per candidate (32 per mode)
	cfg.exploiter.restartMaxCandidates = 8;
	cfg.exploiter.restartMinWinRate = 0.20f;
	cfg.exploiter.restartMaxWinRate = 0.50f;

	// Main run's exploiter pool (unused by exploiter runs). Every finished exploiter joins; every 3rd is held out as
	// an honest exploitability check; ones main beats >= 60% get 1/4 weight and rare (2B) forgetting checks.
	cfg.exploiterPool.enabled = true;
	cfg.exploiterPool.exploitersFolder = cfg.checkpointFolder.parent_path()
		/ (g_BallPredObs ? MAIN_EXPLOITERS_FOLDER : GCO_EXPLOITERS_FOLDER);
	cfg.exploiterPool.trainShare = 0.15f;       // Of ALL iterations, taken from the old-version share (CONTROL.json overrides live)
	cfg.exploiterPool.admitMinWinRate = 0.0f;
	cfg.exploiterPool.retireConsecutive = 0;    // Never retired: loss-weighted sampling plays the ones main beats less often
	cfg.exploiterPool.maxTraining = 0;          // No limit
	cfg.exploiterPool.heldOutEvery = 3;
	cfg.exploiterPool.masteredWinRate = 0.60f;
	cfg.exploiterPool.masteredWeightScale = 0.25f;
	cfg.exploiterPool.evalGames = 252;          // 84 per mode
	cfg.exploiterPool.evalArenas = 12;
	cfg.exploiterPool.evalEnvCreateFn = ExploiterEvalEnvCreateFunc;
	cfg.exploiterPool.tsPerEval = 500'000'000;
	cfg.exploiterPool.tsPerRetiredEval = 2'000'000'000;

	// GGL_SMOKE re-application (after the production values, per this file's rule): small evals on a short cadence so
	// a CPU-scale smoke exercises snapshot -> eval -> finish -> SUMMARY -> import -> restart within a few iterations.
	// Never set on the trainer.
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0") {
		cfg.exploiter.earlyStopInterval = 50'000;
		cfg.exploiter.earlyStopGames = 12;
		cfg.exploiter.evalGames = 12;
		cfg.exploiter.restartGames = 12;
		cfg.exploiter.evalMaxGameTime = 30;
		cfg.exploiter.tsPerEval = 100'000;
		cfg.exploiter.maxTimesteps = 150'000;
		cfg.exploiterPool.scanInterval = 2;
		cfg.exploiterPool.evalGames = 12;
		cfg.exploiterPool.evalMaxGameTime = 30;
		cfg.exploiterPool.tsPerEval = 50'000;
		RG_LOG("GGL_SMOKE: exploiter evals 12 games / 30s caps, early stop every 50k, step cap 150k, pool scan every 2 iters");
	}
}

// Turns this process into an exploiter run (called by main() after the launcher picked the run). Called AFTER every
// main-run setting is in place, so the scalings below are relative to main's live values.
static void ConfigureExploiter(LearnerConfig& cfg, const std::filesystem::path& snapshotFolder, const std::string& name,
	const std::string& role) {
	// Own folder in the lineage's exploiters folder, never the main checkpoint folder
	cfg.checkpointFolder = cfg.exploiterPool.exploitersFolder / name;

	cfg.exploiter.enabled = true;
	cfg.exploiter.role = role;
	cfg.exploiter.snapshotFolder = snapshotFolder;
	cfg.exploiterPool.enabled = false;           // Exploiter runs don't import other exploiters

	// Entropy at 0.4x MAIN's coefficient, derived (not hard-coded) so a change to main's carries over. Goal-only
	// rewards give a much weaker policy signal than main's shaped stack, so main's coefficient lets the entropy bonus
	// win and sampled play spreads out (RLGymBot_v3 measured the ratio and tuned it to 0.4x).
	float mainEntropy = cfg.ppo.entropyScale;
	// 2026-11-16 (user-directed): the external-bot exploiter's fresh restart runs 20% more entropy (0.48x main's), since the first one
	// settled into stalemates. Other exploiter roles stay 0.4x.
	const float entropyMul = (role == "external") ? 0.4f * 1.2f : 0.4f;
	cfg.ppo.entropyScale = mainEntropy * entropyMul;
	RG_LOG("Exploiter entropyScale " << cfg.ppo.entropyScale << " (" << entropyMul << "x main's " << mainEntropy << ")");

	// Opponents come from the exploiter's own frozen set only: no self-play pool, no Nexto, no Elo ladder, no
	// best-rated archive (all of those describe MAIN)
	cfg.trainAgainstOldVersions = false;
	cfg.savePolicyVersions = false;
	cfg.skillTracker.enabled = false;
	if (role == "external") {
		// EXTERNAL-TARGET exploiter (docs/GCO_EXPLOITER_PLAN.md, 2026-11-16, user-directed): the ONLY opponent is one external
		// bot, every iteration, so only that bot stays loaded (its model folder must exist or the run refuses to start).
		// Starts from the latest GCO main checkpoint WITH its optimizer state, return statistic and policy-LR step level
		// (main is already an exploiter-style run). Entropy stays at main's GCO value (0.4x, set above). The LR then steps up
		// every 50M steps, or sooner after 3 iterations in a row of explained variance > 0.5. Ends at 70% three evals in a
		// row, or 1B steps.
		ExternalBotKind want;
		ExternalTargetKind(cfg.exploiter.externalTarget, &want);
		std::vector<ExternalBotSpec> kept;
		for (auto& b : cfg.externalOpponent.bots)
			if (b.kind == want) { b.trainServe = true; kept.push_back(b); }
		cfg.externalOpponent.bots = kept;
		cfg.exploiter.keepOptimizers = true;
		cfg.exploiter.earlyStopConsecutive = 3;
		cfg.exploiter.maxTimesteps = 1'000'000'000;
		cfg.exploiter.explainedVarThreshold = 0.5f;
		cfg.exploiter.policyLRStepInterval = 50'000'000;
		cfg.exploiter.policyLRStepAlways = true;
		cfg.exploiter.policyLRStreakIters = 3;
		// 2026-11-16 (user-directed): conceding costs -0.85, scoring stays +1 (dense GoalReward AND the goal critic's channel). The Galactus exploiter was
		// reaching stalemates (draws up, losses down); a concede that is worth less than a score tilts it toward attacking. Deliberately NOT zero-sum
		// (every goal nets +0.15 across the pair), the same asymmetry the 2026-11-09 main stack used. Revert: -1.
		cfg.exploiter.goalConcedeValue = -0.85f;
		cfg.exploiter.policyLRMinStepGap = 10'000'000; // each LR step lasts >= 10M steps; the 50M interval is the backstop
		if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0") {
			cfg.exploiter.policyLRStepInterval = 200'000;
			cfg.exploiter.policyLRMinStepGap = 50'000;
		}
	} else {
		cfg.externalOpponent.bots.clear();
	}
	cfg.bestCheckpointsToKeep = 0;

	// SLIMMED for VRAM (three trainers share one 24 GB card; one full Pulsar2 trainer peaks ~9.5-13.5 GB): the
	// auxiliary learners that only shape or measure MAIN are off, and the minibatch is halved. The policy, shared
	// trunk and critic are untouched, so main's snapshot loads and main can load the exploiter back as an opponent.
	cfg.ppo.reachability.enabled = false;
	if (role != "external") // external-target exploiter keeps main's long-horizon goal critic (experimental, 2026-11-16)
		cfg.ppo.goalCritic.enabled = false;
	cfg.ppo.vdagEnabled = false;
	cfg.ppo.geoEnabled = false;
	cfg.gapSensor.enabled = false;
	cfg.ppo.miniBatchSize /= 2;                  // Must still divide batchSize (200k / 12.5k)

	cfg.metricsGroupName = "exploiters";
	cfg.metricsRunName = "exploiter-" + name;
}

// === GCO: GOAL-CONCEDE-ONLY MAIN RUN (docs/GCO.md) ===
// An exploiter's training recipe on a main run: starts from main's weights (seeded by SeedGCORun with fresh optimizers
// and return stats), goal-only reward (+1 scored / -1 conceded), 0.4x entropy, and the policy-LR ramp, but instead of
// a frozen target it self-plays against everything main does: its own old versions (main's, copied at the start),
// Nexto, and the imported exploiters. Its checkpoints are the lineage the exploiter slots target under --gco.
// Called AFTER every main-run setting is in place, like ConfigureExploiter.
static void ConfigureGCO(LearnerConfig& cfg) {
	cfg.gcoRun = true;

	float mainEntropy = cfg.ppo.entropyScale;
	cfg.ppo.entropyScale = mainEntropy * 0.4f;
	RG_LOG("GCO entropyScale " << cfg.ppo.entropyScale << " (0.4x main's " << mainEntropy << ")");

	// Skill tracker: 32 eval games (main uses 16), split like GCO's training fleet (GCO_FRAC_*): 10 / 11 / 11
	cfg.skillTracker.numArenas = 32;

	// Policy LR: the exploiter's 10% start, then GATED steps of 4.5% (1/20 of the way to 100%) instead of a continuous
	// ramp. A check every 25M steps steps up only if the median explained variance since the previous check is above
	// 0.41, so full LR takes >= 500M steps. The first GCO run's continuous ramp (start at EV 0.4, 100% within 100M)
	// peaked at Rating/1v1 1287 just before full LR, then slid to 1231 over the next 150M steps at 100%. The gate
	// started at 0.5, but 178 checks (to 12.43B) never stepped: window medians sat at 0.35-0.38, so it was lowered.
	cfg.exploiter.explainedVarThreshold = 0.41f;
	cfg.exploiter.policyLRStepInterval = 25'000'000;
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.exploiter.policyLRStepInterval = 200'000;

	// 2026-11-17: a criticLR 3e-4 test was reverted to main's 1.5e-4 (neutral: EV +0.022, gate never stepped; docs/GCO_CRITIC_LR_TEST.md).

	// Same learners as an exploiter: the auxiliary ones that shape or measure main's shaped-reward play are off.
	// EXCEPTION (2026-11-14, user-directed, branch gco-goalcritic; docs/GCO_CRITIC_VARIANT.md): the long-horizon GOAL
	// CRITIC is ON (main's settings: gamma 0.9994, beta 0.25). One lever: V-dagger, geo, gap sensor and reachability
	// stay off, V_real stays seeded. Its head has no files in the old checkpoints_gco, so it starts fresh on resume.
	// Revert: put `cfg.ppo.goalCritic.enabled = false;` back.
	cfg.ppo.reachability.enabled = false;
	cfg.ppo.vdagEnabled = false;
	cfg.ppo.geoEnabled = false;
	cfg.gapSensor.enabled = false;

	// 2026-11-17: a gaeLambda 0.99 test was reverted to the 0.95 default (-3.5 pts goals-for share vs bots; docs/GCO_LAMBDA_TEST.md section 12).

	cfg.metricsRunName = g_GCOLegacy ? "gco-goalcritic" : "gco-6.1";
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.metricsRunName = "SMOKE-" + cfg.metricsRunName;
}

// === GCO FRESH: a true fresh start, 1v1, pure self-play (docs/GCO_PURE_SELFPLAY_ARM.md section 9) ===
// Called AFTER every main-run setting is in place, like ConfigureGCO, but it does NOT seed from any checkpoint, keeps main's entropy (0.035, not
// 0.4x), runs the policy at its full LR from step one, trains against itself only, and plays 1v1 only. Old versions, references and the four bots
// stay LOADED for the skill tracker and the gauntlet (metrics only); none of them is sampled for training.
static void ConfigureGCOFresh(LearnerConfig& cfg) {
	cfg.gcoRun = true; // goal-only reward path, the "GCO/" panel prefix, the EV panels

	// Entropy: main's 0.035 (cfg.ppo.entropyScale is untouched here)
	// Policy LR fixed at main's 1.5e-4 from the start: start scale 1.0 makes the Learner's gated/continuous ramp a no-op (lrScale = 1 at every step)
	cfg.exploiter.policyLRStartScale = 1.0f;
	cfg.exploiter.policyLRStepInterval = 0;

	// Pure self-play: no old versions, no external bots served, no imported exploiters
	cfg.trainAgainstOldVersions = false;
	cfg.externalOpponent.serveFrac = 0.f;
	cfg.exploiterPool.enabled = false;

	// 1v1 only: the gauntlet plays 1v1 against the four bots, nothing in 2v2/3v3
	cfg.gauntlet.extraTeamSizes.clear();
	cfg.gauntlet.teamEnvCreateFn = nullptr;
	cfg.skillTracker.numArenas = 32;

	// Critics: V_real + the long-horizon goal critic (main's settings: gamma 0.9994, beta 0.25); everything else off
	cfg.ppo.reachability.enabled = false;
	cfg.ppo.vdagEnabled = false;
	cfg.ppo.geoEnabled = false;
	cfg.gapSensor.enabled = false;

	cfg.metricsRunName = "gco-fresh";
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.metricsRunName = "SMOKE-" + cfg.metricsRunName;
}

// === GCO FRESH2: ConfigureGCOFresh plus the V-dagger composition-critic twins (docs/GCO_FRESH2.md) ===
// Everything else is the first fresh run's configuration. Twins on the shared trunk from step zero (the paper's co-adaptation), tau 0.75, seek beta 0.15
// (the paper's deployed value, research/reports/COMPOSITION_CRITIC.md section on beta), Phi = +H. The config default beta is 0.30; 0.15 is the paper's choice
// for long budgets and keeps the injected term near 6% of the advantage scale.
static void ConfigureGCOFresh2(LearnerConfig& cfg) {
	ConfigureGCOFresh(cfg);
	cfg.ppo.vdagEnabled = true;
	cfg.ppo.vdagTau = 0.75f;
	cfg.ppo.vdagSeekBeta = 0.15f;
	cfg.metricsRunName = "gco-fresh2";
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.metricsRunName = "SMOKE-" + cfg.metricsRunName;
}

// === GCO FRESH3: ConfigureGCOFresh with fresh2's reset mix and the V-dagger twins OFF (docs/GCO_FRESH3.md) - the mix-only arm of the ablation ===
static void ConfigureGCOFresh3(LearnerConfig& cfg) {
	ConfigureGCOFresh(cfg);
	cfg.ppo.vdagEnabled = false; // explicit: the whole point of this arm (ConfigureGCOFresh already disables it)
	cfg.metricsRunName = "gco-fresh3";
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.metricsRunName = "SMOKE-" + cfg.metricsRunName;
}

// === PULSAR3 (user-directed 2026-11-23; docs/PULSAR3.md, ledger H-020) ===
// The main 6.1 lineage (278-dim ball-prediction obs, RocketSim 0.3.5, composition critic, reach heads, goal critic, phased play, Nexto/Galactus/Chronos/Dice serving)
// re-timed to tickSkip 4 / actionDelay 0 (30 Hz, zero actuation latency) as a FRESH lineage in its own folder. One edit set: (1) gamma 0.9969 -> 0.99846 and the goal critic
// 0.9994 -> 0.9997, both keeping their half-lives in SECONDS (15 s, ~77 s); the reward potentials' gamma is g_TrainGamma, set to the same value; (2) the per-step reward terms
// halved (g_RewardStepScale 0.5, BuildRewards) so their cost per second is unchanged; (3) the value side deeper (critic trunk, critic head and goal-critic head
// {1280 x 4}, as the ts2critdeep arm; the V-dagger twins mirror the critic); (4) the external bots wrapped to decide at their own 8-tick / 7-delay rate (DecimatedOpponent).
// GAE lambda stays 0.95 (user-directed: one fewer change from 6.1; its span in seconds halves). Everything else (rewards, reset mix, phases, optimizer, batch) is main's.
static void ConfigurePulsar3(LearnerConfig& cfg);

// GGL_P2GPU=1 (with --pulsar3): the shapes and timing of the RocketGPU trial's "tick8" profile (~/pulsar_rg/pulsar/profile.py,
// user-directed 2026-11-25), so that this binary can score its checkpoints offline: Pulsar2's timing (tickSkip 8, actionDelay 7)
// and gammas, policy and value side 2 deep, the outside bots at the learner's own rate. Without the variable nothing changes.
static void ConfigureP2GPU(LearnerConfig& cfg) {
	cfg.tickSkip = 8;
	cfg.actionDelay = 7;
	cfg.ppo.gaeGamma = 0.9969f;
	cfg.ppo.goalCritic.gamma = 0.9994f;
	cfg.ppo.policy.layerSizes = { 1024, 1024 };
	cfg.ppo.criticTrunk.layerSizes = { 1280, 1280 };
	cfg.ppo.critic.layerSizes = { 1280, 1280 };
	cfg.ppo.goalCritic.model.layerSizes = { 1280, 1280 };
	cfg.externalOpponent.botTickSkip = 8;
	cfg.externalOpponent.botActionDelay = 7;
}

// GGL_P2GPU=train: a FRESH CPU-engine training run to compare 1:1 with the RocketGPU trial (user-directed 2026-11-25,
// docs/ROCKETGPU_TRIAL_STAGE4_PREP.md). ConfigureP2GPU's shapes and timing, the trial's reward list (Wavedash 1, RolvWavedash 0), no old versions, no reach
// heads or gap sensor, 30% of iterations against Pulsar2 / Galactus / Chronos / Nexto and the rest self-play. Its own folder: the Pulsar3
// lineage is untouched. Applied after every other setting, so nothing later in main() overrides it.
static bool P2GPUTrain() {
	const char* e = std::getenv("GGL_P2GPU");
	return e && std::string(e) == "train";
}

static void ConfigureP2GPUTrain(LearnerConfig& cfg) {
	cfg.checkpointFolder = "checkpoints_p2gpu_cpu";
	cfg.metricsRunName = "pulsar2cpu-t8";
	cfg.trainAgainstOldVersions = false;
	cfg.savePolicyVersions = false;
	cfg.skillTracker.enabled = false; // also keeps the team-phase trigger quiet (it reads Rating/1v1)
	cfg.gauntlet.enabled = false;     // scored offline with the same evaluator as the GPU run
	cfg.exploiterPool.enabled = false;
	cfg.ppo.reachability.enabled = false;
	cfg.gapSensor.enabled = false;
	cfg.externalOpponent.serveFrac = 0.30f;
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0") {
		cfg.metricsRunName = "SMOKE-" + cfg.metricsRunName;
		cfg.checkpointFolder = "checkpoints_p2gpu_cpu_SMOKE"; // never the real run's folder
		cfg.externalOpponent.serveFrac = 0.75f;
	}
}

static void ConfigurePulsar3(LearnerConfig& cfg) {
	cfg.tickSkip = 4;
	cfg.actionDelay = 0;
	cfg.ppo.gaeGamma = PULSAR3_GAMMA;
	cfg.ppo.goalCritic.gamma = PULSAR3_GOAL_GAMMA;
	cfg.ppo.criticTrunk.layerSizes = { 1280, 1280, 1280, 1280 };
	cfg.ppo.critic.layerSizes = { 1280, 1280, 1280, 1280 };
	cfg.ppo.goalCritic.model.layerSizes = { 1280, 1280, 1280, 1280 };
	// The bots were trained at 8 ticks / 7-tick latency; DecimatedOpponent needs (botActionDelay - actionDelay) % tickSkip == 0, and 7 is not a multiple of 4. User-directed
	// 2026-11-23: latency 4 (their action lands 3 ticks = 25 ms earlier than trained), only on served iterations.
	cfg.externalOpponent.botTickSkip = 8;
	cfg.externalOpponent.botActionDelay = 4;
	// Opponent swap (user-directed 2026-11-23): Dice stays loaded for the gauntlet but no longer serves training iterations; our own best packaged bot, Pulsar2 v1.0.28
	// (best gauntlet win, 51%; checkpoint bestgauntlet_w510_44566197613, 6.x architecture trained at 8 ticks / latency 7), serves in its place. The 0.20 serve share is split
	// among the serving bots by a uniform pick, so Nexto, GalactusV2, ChronosV2 and Pulsar2 get 5% each. It also joins the gauntlet (every loaded bot does).
	for (auto& b : cfg.externalOpponent.bots)
		if (b.kind == ExternalBotKind::DICE)
			b.trainServe = false;
	{
		const char* pulsar2Folder = "../rlbot-run/releases/v1.0.28/checkpoint";
		if (std::filesystem::exists(std::filesystem::path(pulsar2Folder) / "POLICY.lt"))
			cfg.externalOpponent.bots.push_back({ ExternalBotKind::PULSAR2, pulsar2Folder, true });
		else
			RG_LOG("WARNING: Pulsar2 v1.0.28 checkpoint not found at " << pulsar2Folder << ", Pulsar3 trains without it");
	}
	// Ripple v1.1 (user-directed 2026-11-30, docs/RIPPLE_OPPONENT.md; Rolv, CC BY-NC-SA 4.0): serves and joins the gauntlet. With it the 0.20 serve share is split
	// among the serving bots (see the share lines below). It runs at its own tickSkip 4 with its built-in delay (not decimated).
	// Revert: delete this block, rebuild, restart.
	{
		const char* rippleModel = "../rlbot-run/ripple/ripple-v1.1.pt";
		if (std::filesystem::exists(rippleModel))
			cfg.externalOpponent.bots.push_back({ ExternalBotKind::RIPPLE, rippleModel, true });
		else
			RG_LOG("WARNING: Ripple model not found at " << rippleModel << ", Pulsar3 trains without it");
	}
	// Fury 200B (user-directed 2026-12-01, docs/NEW_OPPONENTS.md; HappyBavarian07, MIT): an 8-tick bot, wrapped like Nexto (latency 4 here; its trained latency is 7).
	// Serves and joins the gauntlet. Revert: delete this block, rebuild, restart.
	{
		const char* furyFolder = "../rlbot-run/fury";
		if (std::filesystem::exists(std::filesystem::path(furyFolder) / "POLICY.lt"))
			cfg.externalOpponent.bots.push_back({ ExternalBotKind::FURY, furyFolder, true });
		else
			RG_LOG("WARNING: Fury model not found at " << furyFolder << ", Pulsar3 trains without it");
	}
	// Megabyte (user-directed 2026-12-06; SubparNova ByteBotpack, MIT, commit c13cf55; docs/MEGABYTE_OPPONENT.md): an 8-tick bot, wrapped like Fury. Serves and joins the gauntlet.
	// Revert: delete this block (and serveFrac 0.28 -> 0.24, old chance back to 0.20 / 0.76), rebuild, restart.
	{
		const char* megaFolder = "../rlbot-run/megabyte";
		if (std::filesystem::exists(std::filesystem::path(megaFolder) / "POLICY.lt"))
			cfg.externalOpponent.bots.push_back({ ExternalBotKind::MEGABYTE, megaFolder, true });
		else
			RG_LOG("WARNING: Megabyte model not found at " << megaFolder << ", Pulsar3 trains without it");
	}
	// PER-MODE RETIREMENT (user rule 2026-12-02, docs/BOT_RETIREMENT.md): ../RETIRED_SERVES.json, e.g. {"Nexto":[1],"Fury":[2,3]}, lists the team sizes (1 = 1v1) in which a bot
	// no longer serves training. It stays loaded and in the gauntlet (measurement only). Read once at start; tools/gate_retire_bots.py writes it. Missing file = nobody retired.
	// Revert: delete the file (or the entry) and restart.
	{
		std::ifstream f("../RETIRED_SERVES.json");
		std::string txt((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
		auto nameOf = [](ExternalBotKind k) -> const char* {
			switch (k) {
			case ExternalBotKind::NEXTO: return "Nexto"; case ExternalBotKind::GALACTUS_V2: return "GalactusV2";
			case ExternalBotKind::CHRONOS_V2: return "ChronosV2"; case ExternalBotKind::DICE: return "Dice";
			case ExternalBotKind::RIPPLE: return "Ripple"; case ExternalBotKind::FURY: return "Fury"; case ExternalBotKind::MEGABYTE: return "Megabyte";
			case ExternalBotKind::PULSAR2: return "Pulsar2";
			}
			return "";
		};
		for (auto& bot : cfg.externalOpponent.bots) {
			size_t at = txt.find(std::string("\"") + nameOf(bot.kind) + "\"");
			if (at == std::string::npos) continue;
			size_t lo = txt.find('[', at), hi = txt.find(']', at);
			if (lo == std::string::npos || hi == std::string::npos || hi < lo) continue;
			for (size_t i = lo + 1; i < hi; i++)
				if (txt[i] >= '1' && txt[i] <= '3') bot.retiredTeamSizeMask |= 1 << (txt[i] - '0');
			RG_LOG("Retired from training serves: " << nameOf(bot.kind) << " mask " << bot.retiredTeamSizeMask << " (team sizes, bit n = n per team)");
		}
		// "DEAD TO US" (user rule 2026-12-07, docs/BOT_RETIREMENT.md): ../DEAD_BOTS.json, same format, lists modes where a bot held >= 95% in BOTH the
		// kickoff and the random-start gauntlet over 1B steps. Those modes are dropped from both gauntlets and never served. tools/gate_retire_bots.py
		// writes it (--apply). Missing file = nobody dead. Revert: delete the entry and restart.
		std::ifstream fd("../DEAD_BOTS.json");
		std::string dtxt((std::istreambuf_iterator<char>(fd)), std::istreambuf_iterator<char>());
		for (auto& bot : cfg.externalOpponent.bots) {
			size_t at = dtxt.find(std::string("\"") + nameOf(bot.kind) + "\"");
			if (at == std::string::npos) continue;
			size_t lo = dtxt.find('[', at), hi = dtxt.find(']', at);
			if (lo == std::string::npos || hi == std::string::npos || hi < lo) continue;
			for (size_t i = lo + 1; i < hi; i++)
				if (dtxt[i] >= '1' && dtxt[i] <= '3') bot.deadTeamSizeMask |= 1 << (dtxt[i] - '0');
			bot.retiredTeamSizeMask |= bot.deadTeamSizeMask;
			RG_LOG("Dead to us (no gauntlet, no serves): " << nameOf(bot.kind) << " mask " << bot.deadTeamSizeMask << " (team sizes, bit n = n per team)");
		}
	}
	// Outside bots 0.20 -> 0.24, taken from old versions (user, 2026-12-01): six serving bots (GalactusV2, ChronosV2, Nexto, Pulsar2, Ripple, Fury; Nexto kept, SeerV6
	// left out) at 4% each. trainAgainstOldChance 0.30 -> 0.20 / 0.76, so old versions go from 24% to 20% of iterations and self-play stays at 56%.
	// Revert: delete these two lines (serveFrac back to 0.20, old chance to 0.30).
	if (const char* sm = std::getenv("GGL_SMOKE"); !(sm && sm[0] && std::string(sm) != "0"))
		cfg.externalOpponent.serveFrac = 0.15f; // 2026-12-12 (user): 0.28 -> 0.15, see the opponent-mix block below (revert 0.28f; 0.24f before Megabyte)
	cfg.trainAgainstOldChance = 0.22f / 0.85f; // 2026-12-12 (user): old versions 16% -> 22% of iterations (revert 0.16f / 0.72f)
	// OPPONENT MIX (user-directed 2026-12-12, docs/OPPONENT_MIX_PROPOSAL_2026-12-11.md, test tests/test_opponent_mix.cpp): lean on self-play and past versions.
	// Fury and Megabyte stop serving training (still loaded, still in every gauntlet, so they become held-out probes). Ripple keeps serving, in 3v3 ONLY
	// (RETIRED_SERVES.json "Ripple":[1,2]). Nexto stays loaded but its pick weight is 0: it is retired in every mode, so its pick used to be a dead 4% of iterations
	// (plain self-play); at weight 0 the 15% means 15%. Serving: GalactusV2, ChronosV2, Pulsar2, Ripple at 3.75% of iterations each (Ripple's only hit 3v3 arenas).
	// Per mode: external 11.25% (1v1, 2v2) / 15% (3v3), old versions 22%, the rest self-play. Revert: Fury and Megabyte trainServe back on, Nexto weight 1,
	// serveFrac 0.28f, trainAgainstOldChance 0.16f / 0.72f, remove "Ripple" from RETIRED_SERVES.json, rebuild, stop/start.
	for (auto& b : cfg.externalOpponent.bots) {
		if (b.kind == ExternalBotKind::FURY || b.kind == ExternalBotKind::MEGABYTE)
			b.trainServe = false;
		if (b.kind == ExternalBotKind::NEXTO)
			b.serveWeight = 0.f;
	}
	// Batch halved (user-directed 2026-11-23, at ~315M steps): 400k -> 200k steps per iteration (8 minibatches of 25k per epoch). Updates per step double, and each arena's
	// slice is ~195 steps (~6.5 s) so more trajectories end in a critic bootstrap. Iteration-denominated cadences are scaled to keep their STEP spacing: the gauntlet runs
	// every 100 iterations (still every 20M steps). Not applied under GGL_SMOKE, which sets its own tiny batch.
	if (const char* sm = std::getenv("GGL_SMOKE"); !(sm && sm[0] && std::string(sm) != "0")) {
		cfg.ppo.tsPerItr = 200'000;
		cfg.ppo.batchSize = 200'000;
		cfg.gauntlet.everyIterations = 100;
		// Seeded random-start gauntlet (user, 2026-12-02, docs/RANDOM_GAUNTLET.md): a separate series beside the kickoff one, 96 games per mode per bot every 200 iterations
		// (about +9% wall clock). Revert: set randomEveryIterations = 0 (the kickoff series is not touched either way).
		cfg.gauntlet.randomEveryIterations = 200;
	}
	// BF16 learn pass (user-directed 2026-11-25, docs/ledger/H-021.md): 21-22% faster per minibatch in the offline test; effect on playing
	// strength untested. Revert: delete this line, rebuild, restart (checkpoints stay compatible; the pre-switch copy is in
	// build/checkpoints_pulsar3_pre_bf16).
	cfg.ppo.bf16Learn = true;
	// Short-horizon goal critic (user-directed 2026-11-28): goals only, at the main critic's horizon, 2 x 1280. Panels GoalCriticShort/*.
	// Revert: delete these three lines, rebuild, restart (its checkpoint file is then simply ignored).
	cfg.ppo.goalCriticShort.enabled = true;
	// Policy influence (user-directed 2026-11-28, watch-only until about 15.0B): 12.5% of the critic weights, taken from the main critic. Weights in units of
	// the advantage std: main 0.84 (was 1), short goal 0.161, long goal 0.25, seek 0.04 -> shares 65.1 / 12.5 / 19.4 / 3.1% (was 77.5 / 0 / 19.4 / 3.1).
	// ON from 18.035B (2026-11-29, user-directed) at a 15% share of the critic weights: main 0.806 (was 1), short goal 0.194, long goal 0.25, seek 0.04
	// -> 62.5 / 15 / 19.4 / 3.1%. Restore copy from just before: build/checkpoints_pulsar3_fork_mix15. Off again: beta = 0.f, mainScale = 1.f.
	// (An earlier 12.5% trial ran only 15.157B-15.182B, docs/EXPERIMENT_SHORT_GOAL_CRITIC.md.)
	cfg.ppo.goalCriticShort.beta = 0.5f; // stage 1; stage 0 was 0.258f // stage 2; stage 0 was 0.258f // stage 1; stage 0 was 0.258f
	cfg.ppo.goalCriticShort.mainScale = 0.5f; // main-critic anneal stage 1 (docs/GCO_CRITIC_ANNEAL_PLAN.md, 2026-12-02); stage 0 was 0.742f // main-critic anneal stage 2 (docs/GCO_CRITIC_ANNEAL_PLAN.md, 2026-12-02); stage 0 was 0.742f // main-critic anneal stage 1 (docs/GCO_CRITIC_ANNEAL_PLAN.md, 2026-12-02); stage 0 was 0.742f
	// Long goal critic to a 25% share (2026-11-30, docs/LESSONS_SIM.md P14.A7): shares main 51.9 / short 20 / long 25 / seek 3.1%. Off: beta 0.25f, mainScale 0.742f.
	cfg.ppo.goalCritic.beta = 0.25f;
	cfg.checkpointFolder = "checkpoints_pulsar3";
	cfg.metricsRunName = "pulsar3";
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.metricsRunName = "SMOKE-" + cfg.metricsRunName;
}

// === GCO FORK ARMS (docs/GCO_POSTWALL_FORKS.md): ConfigureGCOFresh plus the one lever of the arm ===
static void ConfigureGCOFork(LearnerConfig& cfg, const std::string& arm) {
	ConfigureGCOFresh(cfg);
	cfg.metricsRunName = "gco-fork-" + arm;
	if (arm == "nexchron2" || arm == "kick2") cfg.randomSeed = 456; // replicate arms (H-011 / H-007): same start, same config as nexchron / kick, a different seed (all other arms use 123)
	if (arm == "opp" || arm == "kickopp") {
		// Opponent exposure: old versions from the ring, drawn per iteration. The four gauntlet bots are NOT served (serveFrac stays 0) so the gauntlet stays held out.
		cfg.trainAgainstOldVersions = true;
		cfg.trainAgainstOldChance = 0.30f;
		cfg.externalOpponent.serveFrac = 0.f;
	}
	if (arm.rfind("ts2", 0) == 0) { // ts2, ts2deep, ts2critdeep, ts2wide: the architecture-comparison family (H-014..H-017)
		// BATCH 800k ROWS, ONE EPOCH (user-directed 2026-11-23, ledger H-019; first tried at 1.6M for ~3 minutes, then changed to 800k; supersedes the 400k / 2-epoch settings of the first ts2 runs, whose folders are quarantined as
		// *_OLD_B400K_E2_20261123). Rationale: sparse learning signal and 4x as many (smaller) steps per second of play, so each pass should see more data. Consequence to read
		// against: one optimizer step per iteration (the gradient is accumulated over all minibatches), so 1 step per 800k rows against 1 per 200k before = 4x fewer nudges per row
		// at the SAME learning rate; the learning rate is deliberately not retuned (one lever). miniBatchSize stays 25k (divides 800k: 32 accumulated minibatches), so the
		// learn-pass memory peak is unchanged. GGL_TS2_LEGACY=1 restores 400k / 2 epochs to resume the quarantined runs.
		if (!(std::getenv("GGL_TS2_LEGACY") && std::getenv("GGL_TS2_LEGACY")[0] == '1')) {
			cfg.ppo.tsPerItr = 800'000;
			cfg.ppo.batchSize = 800'000;
			cfg.ppo.epochs = 1;
			// miniBatchSize stays 25k: a 6.25k trial (2026-11-23) gave a faster collection but a slower learn pass and no clear overall gain; reverted (docs/GCO_SPEED.md).
		}
		// TICKSKIP-2 FRESH RUN (user-directed 2026-11-22, docs/GCO_TS2.md): decisions at 60 Hz (tickSkip 2, actionDelay 1), a fresh network. Every step-denominated
		// horizon is multiplied by 4 so the horizons in SECONDS are unchanged: gamma 0.9969 (322 steps) -> 0.99922 (1288 steps), the goal critic 0.9994 (1667 steps) ->
		// 0.99985 (6667 steps), and GAE lambda 0.95 (20 steps) -> 0.9875 (80 steps; the lambda scaling goes beyond the two gammas the user named: it is the same compensation
		// and keeps the bias/variance balance in seconds). Time-based parts (the 20 s no-touch timeout, gauntlet game length, skill tracker) already derive from tickSkip.
		cfg.tickSkip = 2;
		cfg.actionDelay = 1;
		cfg.ppo.gaeGamma = 0.99922f;
		cfg.ppo.gaeLambda = 0.9875f;
		cfg.ppo.goalCritic.gamma = 0.99985f;
		// The four external bots were trained at one decision per 8 ticks with a 7-tick latency: each is wrapped (DecimatedOpponent) so it still decides at that rate.
		cfg.externalOpponent.botTickSkip = 8;
		cfg.externalOpponent.botActionDelay = 7;
	}
	if (arm == "ts2deep") {
		// H-015 (user-directed 2026-11-23, revised from a 1.5x-width plan the same day): the ts2 run with every network DEEPER, widths unchanged, nothing else changed
		// (fresh network, same seed, mix, opponents, horizons). The residual machinery (Models.cpp, addResiduals is already on) turns every PAIR of layers after the
		// stem into a residual block, and {W,W} gets no block, so ts2's shared trunk {1152,1152} and critic bodies {1280,1280} are plain and its policy {1024 x4} is stem + 1 block + 1 plain.
		// Here: shared trunk 2 -> 4 layers (stem + 1 block + plain), policy 4 -> 6 (stem + 2 blocks + plain), critic trunk 2 -> 4, critic and goal-critic heads 2 -> 4
		// (stem + 1 block + plain). So the deeper stacks are residual where ts2's were plain; that is part of the lever (plain deep stacks measured worse, ExampleMain 5.0 notes).
		// Policy path 6.08M -> ~10.8M params. The policy learning rate and miniBatchSize are deliberately NOT retuned: one lever.
		cfg.ppo.sharedHead.layerSizes = { 1152, 1152, 1152, 1152 };
		cfg.ppo.policy.layerSizes = { 1024, 1024, 1024, 1024, 1024, 1024 };
		cfg.ppo.criticTrunk.layerSizes = { 1280, 1280, 1280, 1280 };
		cfg.ppo.critic.layerSizes = { 1280, 1280, 1280, 1280 };
		cfg.ppo.goalCritic.model.layerSizes = { 1280, 1280, 1280, 1280 };
	}
	if (arm == "ts2critdeep") {
		// H-016 (user-directed 2026-11-23): the VALUE side only is deeper (critic trunk, critic head and goal-critic head 2 -> 4 layers, 1280 wide); the shared trunk and the
		// policy keep ts2's shapes, so the deployed bot is exactly ts2's size. Same residual-block caveat as ts2deep for the value stacks.
		cfg.ppo.criticTrunk.layerSizes = { 1280, 1280, 1280, 1280 };
		cfg.ppo.critic.layerSizes = { 1280, 1280, 1280, 1280 };
		cfg.ppo.goalCritic.model.layerSizes = { 1280, 1280, 1280, 1280 };
	}
	if (arm == "ts2wide") {
		// H-017 (user-directed 2026-11-23): every network 1.5x wider, depth unchanged: shared trunk 1152 -> 1728, policy 4 x 1024 -> 4 x 1536, critic trunk / critic / goal-critic 1280 -> 1920.
		cfg.ppo.sharedHead.layerSizes = { 1728, 1728 };
		cfg.ppo.policy.layerSizes = { 1536, 1536, 1536, 1536 };
		cfg.ppo.criticTrunk.layerSizes = { 1920, 1920 };
		cfg.ppo.critic.layerSizes = { 1920, 1920 };
		cfg.ppo.goalCritic.model.layerSizes = { 1920, 1920 };
	}
	if (arm == "nexchron" || arm == "nexchronkick" || arm == "nexchron2" || arm.rfind("ts2", 0) == 0) { // nexchronkick (H-009): the same opponent mix plus the kick reset mix (g_GCOForkKick)
		// Nexto + ChronosV2 together (user-directed 2026-11-21, after the single-bot arms): the same 30% total serve share, split by the uniform pick (15% each).
		// Galactus and Dice stay in the gauntlet as the held-out bots.
		int served = 0;
		for (auto& b : cfg.externalOpponent.bots) { b.trainServe = (b.kind == ExternalBotKind::NEXTO || b.kind == ExternalBotKind::CHRONOS_V2); served += b.trainServe; }
		if (served != 2) { RG_LOG("ERROR: nexchron arm: Nexto and Chronos must both be in the bot list"); std::exit(1); }
		cfg.externalOpponent.serveFrac = 0.30f;
	}
	if (arm == "nexto" || arm == "galactus" || arm == "chronos" || arm == "dice") {
		// External-opponent arms (docs/GCO_EXTOPP_FORKS.md): ONE bot is served on 30% of iterations (the same total non-self exposure as the opp arm); the
		// other three stay in the gauntlet bot list (trainServe false) so they remain a held-out yardstick. The served bot's own gauntlet column is contaminated.
		ExternalBotKind want = arm == "nexto" ? ExternalBotKind::NEXTO : arm == "galactus" ? ExternalBotKind::GALACTUS_V2
			: arm == "chronos" ? ExternalBotKind::CHRONOS_V2 : ExternalBotKind::DICE;
		int served = 0;
		for (auto& b : cfg.externalOpponent.bots) { b.trainServe = (b.kind == want); served += b.trainServe; }
		if (served != 1) { RG_LOG("ERROR: external-opponent arm " << arm << ": the bot is not in the list (model file missing?)"); std::exit(1); }
		cfg.externalOpponent.serveFrac = 0.30f;
	}
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.metricsRunName = "SMOKE-" + cfg.metricsRunName;
}

void StepCallback(Learner* learner, const std::vector<GameState>& states, Report& report) {
	// Completed passes per arena-minute (2026-12-09, with CompletedPassReward; reads 0 until that reward is registered).
	if (!states.empty() && states[0].deltaTime > 0)
		report.AddAvg("Pass/Completed per Arena Min", CompletedPassReward::TakeCompletions() * 60.f / (states[0].deltaTime * states.size()));
	// 2026-12-10 (user-requested): real flip resets as UnifiedAirDribble sees them, counts per iteration by mode (all arenas)
	for (int ts = 1; ts <= 3; ts++) {
		auto& c = UnifiedAirDribbleReward::Counts(ts);
		const std::string m = std::to_string(ts) + "v" + std::to_string(ts);
		report["UAD/Real Resets " + m] += (float)c.resets.exchange(0);
		report["UAD/Real Resets Paid Double " + m] += (float)c.paid.exchange(0);
		report["UAD/Real Reset Extra Raw " + m] += c.extraMilli.exchange(0) / 1000.f;
	}
	// To prevent expensive metrics from eating at performance, we will only run them on 1/4th of steps
	// This doesn't really matter unless you have expensive metrics (which this example doesn't)
	bool doExpensiveMetrics = (rand() % 4) == 0;

	// Per-arena demo-window memory (Telemetry/DemoTelemetry.h). StepCallback runs on the single collection thread; states[i] is arena i.
	static std::vector<DemoTelemetry::ArenaMem> demoMem;
	if (demoMem.size() != states.size()) demoMem.assign(states.size(), DemoTelemetry::ArenaMem());

	// Per-slice telemetry (2026-12-07, user-directed, MEASUREMENT ONLY): which reset slice started each arena's current episode, and how
	// many steps it has run. Lets a skill be read separately in episodes that did NOT start from the drill that seeds it (a transfer test).
	static std::vector<int> sliceEpSteps;
	if (sliceEpSteps.size() != states.size()) sliceEpSteps.assign(states.size(), 0);

	// Add our metrics
	for (size_t stateIdx = 0; stateIdx < states.size(); stateIdx++) {
		const GameState& state = states[stateIdx];
		sliceEpSteps[stateIdx] = state.prev ? sliceEpSteps[stateIdx] + 1 : 0;

		// 2026-12-05 (user-directed): wavedashes per player-minute and the share that chain, by mode. Telemetry/WavedashChainTelemetry.h.
		// Stateful, so it runs on every step; only every 4th arena to keep the collection thread cheap.
		if (stateIdx % 4 == 0) {
			static std::vector<WavedashChainTelemetry::Arena> dashMem;
			if (dashMem.size() != states.size()) dashMem.assign(states.size(), WavedashChainTelemetry::Arena());
			dashMem[stateIdx].Step(state);
			static std::vector<WavedashChainTelemetry::TickArena> tickDashMem;
			if (tickDashMem.size() != states.size()) tickDashMem.assign(states.size(), WavedashChainTelemetry::TickArena());
			tickDashMem[stateIdx].Step(state);
			// 2026-12-08 (user-directed): the same 120 Hz chain share at the reward's configured window (g_WavedashChainWindowSecs), beside the 0.75 s one above
			static std::vector<WavedashChainTelemetry::TickArena> tickDashCfgMem;
			if (tickDashCfgMem.size() != states.size()) tickDashCfgMem.assign(states.size(), WavedashChainTelemetry::TickArena(g_WavedashChainWindowSecs));
			tickDashCfgMem[stateIdx].Step(state);
			int blue = 0, orange = 0;
			for (const Player& other : state.players) (other.team == Team::BLUE ? blue : orange)++;
			const std::string mode = std::string("Player ") + (blue != orange ? std::string("Uneven") : std::to_string(blue) + "v" + std::to_string(blue)) + "/";
			const float perMin = 60.f / state.deltaTime;
			// 2026-12-12 (user-requested, MEASUREMENT ONLY): enemy-bump telemetry for BumpImpulseReward, by mode. A private instance of the reward
			// (same constants, own per-pair cooldown) is stepped on every sampled arena step and evaluated for each bumper, so these read what the
			// live reward pays without touching it. Enemy Bumps per Min = enemy non-demo bump events per player-minute (the bumper's view).
			// Over the bump events only: Mean Reward = pays after the pair cooldown (before the weight, includes the x2 air bonus), Mean Impulse =
			// victim speed change in uu/s, Paid Share = fraction that paid more than 0 (the rest were under the floor or on cooldown),
			// Airborne Low Share = fraction where the victim was off the ground and below 900 uu (the pre-registered farm line is 40%).
			static std::vector<BumpImpulseReward> bumpMem;
			if (bumpMem.size() != states.size()) bumpMem.assign(states.size(), BumpImpulseReward());
			if (!state.prev) bumpMem[stateIdx].Reset(state);
			bumpMem[stateIdx].PreStep(state);
			for (const Player& player : state.players) {
				const BumpImpulseReward::Sample bs = bumpMem[stateIdx].Evaluate(player, state, true);
				report.AddAvg(mode + "Enemy Bumps per Min", bs.valid ? perMin : 0.f);
				if (bs.valid) {
					report.AddAvg(mode + "Bump Mean Reward", bs.pays);
					report.AddAvg(mode + "Bump Mean Impulse", bs.impulse);
					report.AddAvg(mode + "Bump Paid Share", bs.pays > 0.f);
					report.AddAvg(mode + "Bump Airborne Low Share", bs.airMult > 1.f);
				}
			}
			for (const Player& player : state.players) {
				const auto dash = dashMem[stateIdx].Get(player.carId);
				report.AddAvg(mode + "Wavedashes per Min", dash.landed ? perMin : 0.f);
				report.AddAvg(mode + "Productive Wavedashes per Min", dash.productive ? perMin : 0.f);
				if (dash.chained >= 0) report.AddAvg(mode + "Wavedash Chain Share", (float)dash.chained);
				if (dash.productiveChained >= 0) report.AddAvg(mode + "Productive Wavedash Chain Share", (float)dash.productiveChained);
				// 2026-12-06: tick-level (120 Hz) count from EnvSet's per-tick probe, next to the 30 Hz count above.
				if (WavedashTickProbe::enabled) {
					report.AddAvg(mode + "Wavedashes per Min 120Hz", player.tickDodgeLandings * perMin);
					if (player.tickDodgeLandings > 0) {
						report.AddAvg(mode + "Wavedash Seen at 30Hz", dash.landed ? 1.f : 0.f);
						const float g = player.tickDodgeGain / player.tickDodgeLandings;
						report.AddAvg(mode + (dash.landed ? "Wavedash Gain Seen" : "Wavedash Gain Hidden"), g);
					}
					{ // 2026-12-06 mechanic probe (measurement only): tick-level counts next to what the 30 Hz step-level rules see
						const std::string mp = mode + "Mech/";
						const bool bigStep = player.ballTouchedStep && state.prev && (state.ball.vel - state.prev->ball.vel).Length() >= WavedashTickProbe::BIG_JUMP;
						report.AddAvg(mp + "Touches per Min 120Hz", player.tickTouches * perMin);
						report.AddAvg(mp + "Touch Steps per Min 30Hz", player.ballTouchedStep ? perMin : 0.f);
						report.AddAvg(mp + "Big Jump Touches per Min 120Hz", player.tickBigJumpTouches * perMin);
						report.AddAvg(mp + "Big Jump Touches per Min 30Hz", bigStep ? perMin : 0.f);
						report.AddAvg(mp + "Flip Reset After Touch per Min 120Hz", player.tickResetAfterTouch * perMin);
						report.AddAvg(mp + "Flip Reset After Touch per Min 30Hz", FlipResetTouchReward::ResetAfterTouch(player) ? perMin : 0.f);
						report.AddAvg(mp + "Flip Reset Used Within 8 Ticks per Min", player.tickResetUsedFast * perMin);
						report.AddAvg(mp + "Dodge Within 8 Ticks After Touch per Min", player.tickDodgeSoonAfterTouch * perMin);
						report.AddAvg(mp + "Touch Then Dodge Same Step per Min", player.tickTouchThenDodge * perMin);
						report.AddAvg(mp + "Dodge Then Touch Same Step per Min", player.tickDodgeThenTouch * perMin);
						report.AddAvg(mp + "Dodges per Min 120Hz", player.tickDodgeStarts * perMin);
						{ // 2026-12-06 pinch probe (measurement only; definitions in WavedashTickProbe.h): per car-minute, 120 Hz truth vs the 30 Hz step view
							const std::string pp = mp + "Pinch/";
							report.AddAvg(pp + "Pinches per Min 120Hz", player.tickPinches * perMin);
							for (int k = 0; k < WavedashTickProbe::SURF_N; k++)
								report.AddAvg(pp + "Pinches per Min 120Hz " + WavedashTickProbe::SurfaceName(k), player.tickPinchSurf[k] * perMin);
							report.AddAvg(pp + "Team Touches per Min 120Hz", player.tickTeamTouches * perMin);
							report.AddAvg(pp + "Team Pinches per Min 120Hz", player.tickTeamPinches * perMin);
							report.AddAvg(pp + "Squeeze Touches per Min 120Hz", player.tickSqueezeTouches * perMin);
							report.AddAvg(pp + "Squeeze Pinches per Min 120Hz", player.tickSqueezePinches * perMin);
							report.AddAvg(pp + "Good Pinches per Min 120Hz", player.tickGoodPinches * perMin);
							// 2026-12-06 (user): team window widened to 4 ticks beside the agreed 2, and pinches an opponent squeezed split out of the totals
							report.AddAvg(pp + "Team Touches per Min 120Hz 4Tick", player.tickTeamTouches4 * perMin);
							report.AddAvg(pp + "Team Pinches per Min 120Hz 4Tick", player.tickTeamPinches4 * perMin);
							report.AddAvg(pp + "Squeezed Pinches per Min 120Hz", player.tickSqzOwnPinches * perMin);
							report.AddAvg(pp + "Pinches Excl Squeeze per Min 120Hz", RS_MAX(0, player.tickPinches - player.tickSqzOwnPinches) * perMin);
							report.AddAvg(pp + "Good Pinches Excl Squeeze per Min 120Hz", RS_MAX(0, player.tickGoodPinches - player.tickSqzOwnGood) * perMin);
							for (int k = 0; k < WavedashTickProbe::SURF_N; k++)
								report.AddAvg(pp + "Pinches Excl Squeeze per Min 120Hz " + WavedashTickProbe::SurfaceName(k), RS_MAX(0, player.tickPinchSurf[k] - player.tickSqzOwnSurf[k]) * perMin);
							report.AddAvg(pp + "Touch Jump 1000 per Min 120Hz", player.tickJump1000 * perMin);
							report.AddAvg(pp + "Touch Jump 2500 per Min 120Hz", player.tickJump2500 * perMin);
							if (player.tickPinches > 0) {
								report.AddAvg(pp + "Pinch Ball Speed After", player.tickPinchSpeedSum / player.tickPinches);
								report.AddAvg(pp + "Pinch Max Ball Speed After", player.tickPinchMaxSpeed);
								report.AddAvg(pp + "Pinch Toward Opp Net Share", (float)player.tickPinchTowardNet / player.tickPinches);
							}
							if (bigStep) { // 30 Hz view: a touched step whose ball velocity changed by >= 1500 across the step; surface from the step-end ball
								const float spd = state.ball.vel.Length();
								const bool toward = WavedashTickProbe::TowardOpponentNet(state.ball.pos, state.ball.vel, player.team == Team::BLUE);
								report.AddAvg(pp + "Pinch Ball Speed After 30Hz", spd);
								report.AddAvg(pp + "Pinch Toward Opp Net Share 30Hz", toward ? 1.f : 0.f);
							}
							report.AddAvg(pp + "Pinches per Min 30Hz", bigStep ? perMin : 0.f);
							report.AddAvg(pp + "Good Pinches per Min 30Hz",
								(bigStep && state.ball.vel.Length() > WavedashTickProbe::GOOD_SPEED && WavedashTickProbe::TowardOpponentNet(state.ball.pos, state.ball.vel, player.team == Team::BLUE)) ? perMin : 0.f);
							for (int k = 0; k < WavedashTickProbe::SURF_N; k++)
								report.AddAvg(pp + "Pinches per Min 30Hz " + WavedashTickProbe::SurfaceName(k), (bigStep && WavedashTickProbe::Surface(state.ball.pos) == k) ? perMin : 0.f);
						}
					}
					const auto tdash = tickDashMem[stateIdx].Get(player.carId);
					report.AddAvg(mode + "Productive Wavedashes per Min 120Hz", tdash.productive ? perMin : 0.f);
					if (tdash.chained >= 0) report.AddAvg(mode + "Wavedash Chain Share 120Hz", (float)tdash.chained);
					if (tdash.productiveChained >= 0) report.AddAvg(mode + "Productive Wavedash Chain Share 120Hz", (float)tdash.productiveChained);
					const auto cdash = tickDashCfgMem[stateIdx].Get(player.carId);
					if (cdash.chained >= 0) report.AddAvg(mode + "Wavedash Chain Share 120Hz Reward Window", (float)cdash.chained);
					if (cdash.productiveChained >= 0) report.AddAvg(mode + "Productive Wavedash Chain Share 120Hz Reward Window", (float)cdash.productiveChained);
				}
			}
		}

		// Demo telemetry (2026-11-09), every step (demos and goals are rare, so no sampling). Panels: see Telemetry/DemoTelemetry.h.
		{
			namespace DG = DemoGeometry;
			{ // wavedash counts (2026-11-12): WavedashReward::Condition only. Per player-episode mean (flushed when the next episode's first state arrives), per iteration, cumulative.
				static std::vector<std::array<int, 6>> wdEp; static std::vector<char> wdSeen; static double wdCum = 0;
				if (wdEp.size() != states.size()) { wdEp.assign(states.size(), std::array<int, 6>{}); wdSeen.assign(states.size(), 0); }
				if (!state.prev) {
					if (wdSeen[stateIdx]) for (size_t i = 0; i < state.players.size() && i < 6; i++) report.AddAvg("Wavedash/Per Episode", wdEp[stateIdx][i]);
					wdEp[stateIdx] = std::array<int, 6>{};
				}
				wdSeen[stateIdx] = 1;
				int nWd = 0;
				for (size_t i = 0; i < state.players.size(); i++)
					if (WavedashReward::Condition(state.players[i])) { nWd++; if (i < 6) wdEp[stateIdx][i]++; }
				wdCum += nWd;
				report["Wavedash/Total"] += nWd;
				report["Wavedash/Total Cumulative"] = wdCum;
			}
			DemoTelemetry::Advance(demoMem[stateIdx], state);
			{ // demo FUNNEL (2026-11-13, measurement only; Telemetry/DemoFunnelTelemetry.h): near -> closing -> supersonic -> attempt -> demo.
				static std::vector<DemoFunnel::ArenaMem> funnelMem; static double attemptsCum = 0;
				if (funnelMem.size() != states.size()) funnelMem.assign(states.size(), DemoFunnel::ArenaMem());
				for (auto& pl : state.players) {
					if (pl.isDemoed) continue;
					DemoFunnel::Stage st = DemoFunnel::Evaluate(pl, state);
					report.AddAvg("Demo/Funnel Near Rate", st.near);
					report.AddAvg("Demo/Funnel Closing Rate", st.closing);
					report.AddAvg("Demo/Funnel Supersonic Rate", st.supersonic);
				}
				DemoFunnel::Out fo = DemoFunnel::Advance(funnelMem[stateIdx], state);
				attemptsCum += fo.attempts;
				report["Demo/Funnel Attempts"] += fo.attempts;
				report["Demo/Funnel Attempts Cumulative"] = attemptsCum;
				for (char c : fo.closed) report.AddAvg("Demo/Attempt Conversion", (float)c);
				for (char u : fo.unattempted) report.AddAvg("Demo/Unattempted Demo Share", (float)u);
			}
			{ // demo COUNTS (2026-11-12): one per bumper flagged eventState.demo this step. Per episode (arena, all players; flushed when the next episode's
			  // first state arrives, the running one is reported next iteration), per iteration, and cumulative since this process started.
				static std::vector<int> demoEp; static std::vector<char> demoEpSeen; static double demoCum = 0;
				if (demoEp.size() != states.size()) { demoEp.assign(states.size(), 0); demoEpSeen.assign(states.size(), 0); }
				if (!state.prev) {
					if (demoEpSeen[stateIdx]) report.AddAvg("Demo/Per Episode", demoEp[stateIdx]);
					demoEp[stateIdx] = 0;
				}
				demoEpSeen[stateIdx] = 1;
				int nDemo = 0; for (auto& pl : state.players) if (pl.eventState.demo) nDemo++;
				demoEp[stateIdx] += nDemo; demoCum += nDemo;
				report["Demo/Total"] += nDemo;
				report["Demo/Total Cumulative"] = demoCum;
			}
			const bool teamGame = DG::IsTeamGame(state);
			for (auto& player : state.players) {
				if (!player.eventState.demo) continue;
				DG::Sample d = DG::Evaluate(player, state);
				report.AddAvg("Demo/Unresolved Rate", !d.valid);
				if (!d.valid) continue;
				report.AddAvg("Demo/Offensive Factor", d.f);
				report.AddAvg("Demo/High Factor Share", d.f >= DemoTelemetry::HIGH_FACTOR);
				report.AddAvg("Demo/Multiplier", d.mult);
				report.AddAvg("Demo/Victim Line Dist", d.lineDist);
				report.AddAvg("Demo/Victim Ball Dist", d.ballDist);
				if (const Player* victim = DG::FindVictim(player, state))
					report.AddAvg("Demo/Implausible Rate", !DemoTelemetry::DemoPlausible(player, *victim));
				if (teamGame) report.AddAvg("Demo/Offensive Factor (team games)", d.f);
			}
			{ // are the demo flags on the cars whose isDemoed really rose? (Telemetry/DemoTelemetry.h, tests/test_envset_event_routing.cpp)
				DemoTelemetry::CreditCheck chk = DemoTelemetry::StateEventCheck(state);
				if (chk.evaluable && chk.anything) {
					report.AddAvg("Demo/Event-State Mismatch Rate", chk.mismatch);
					report["Demo/Events Checked"] += 1;
				}
			}
			if (teamGame) {
				for (Team t : { Team::BLUE, Team::ORANGE })
					report.AddAvg("Demo/Own Demo Window Fraction", DemoTelemetry::WindowOpen(demoMem[stateIdx], t));
				if (state.goalScored)
					report.AddAvg("Demo/Goal After Own Demo", DemoTelemetry::WindowOpen(demoMem[stateIdx], DemoTelemetry::Scorer(state)));
			}
		}

		// Flip-reset telemetry (2026-11-11), every step. Panels (all per player unless noted; Telemetry/FlipResetTelemetry.h):
		//   FlipReset/Any Rate, FlipReset/After Touch Rate : HasFlipReset false->true edges per player-step, any cause / after a ball touch the step before.
		//   FlipReset/Per Episode Any, FlipReset/Per Episode After Touch : mean count per player-episode (flushed when the next episode starts).
		//   FlipReset/Episode Has After Touch Share : share of player-episodes with at least one.
		//   FlipReset/Total Any, FlipReset/Total After Touch : counts this iteration; ...Cumulative: since this process started.
		{
			static std::vector<FlipResetTelemetry::EpisodeMem> frMem;
			static double frCumAny = 0, frCumTouch = 0, frCumAir = 0;
			if (frMem.size() != states.size()) frMem.assign(states.size(), FlipResetTelemetry::EpisodeMem());
			FlipResetTelemetry::EpisodeMem& m = frMem[stateIdx];
			if (!state.prev) { // first step of a new episode: report the one that just ended
				if (FlipResetTelemetry::HasEpisode(m))
					for (int i = 0; i < m.nPlayers; i++) {
						report.AddAvg("FlipReset/Per Episode Any", m.any[i]);
						report.AddAvg("FlipReset/Per Episode After Touch", m.afterTouch[i]);
						report.AddAvg("FlipReset/Episode Has After Touch Share", m.afterTouch[i] > 0);
						report.AddAvg("FlipReset/Per Episode Air After Touch", m.airAfterTouch[i]);
					}
				m = FlipResetTelemetry::EpisodeMem();
			}
			FlipResetTelemetry::StepEvents ev = FlipResetTelemetry::Observe(m, state);
			for (auto& player : state.players) {
				report.AddAvg("FlipReset/Any Rate", FlipResetTouchReward::ResetEdge(player));
				report.AddAvg("FlipReset/After Touch Rate", FlipResetTouchReward::ResetAfterTouch(player));
				report.AddAvg("FlipReset/Air After Touch Rate", FlipResetAirTouchReward::AirResetAfterTouch(player, state));
			}
			report["FlipReset/Total Any"] += ev.any;
			report["FlipReset/Total After Touch"] += ev.afterTouch;
			frCumAny += ev.any; frCumTouch += ev.afterTouch; frCumAir += ev.airAfterTouch;
			report["FlipReset/Total Any Cumulative"] = frCumAny;
			report["FlipReset/Total After Touch Cumulative"] = frCumTouch;
			report["FlipReset/Total Air After Touch"] += ev.airAfterTouch;
			report["FlipReset/Total Air After Touch Cumulative"] = frCumAir;
		}

		if (doExpensiveMetrics) {
			// Baseline for Demo/Offensive Factor: f of every opponent, as if each were the demo victim (team games, sampled).
			if (DemoGeometry::IsTeamGame(state))
				for (auto& player : state.players)
					for (auto& opp : state.players)
						if (opp.team != player.team)
							report.AddAvg("Demo/Opp Mean Factor", DemoTelemetry::OppFactor(opp, player.team, state));

			for (auto& player : state.players) {
				report.AddAvg("Player/In Air Ratio", !player.isOnGround);
				report.AddAvg("Player/Ball Touch Ratio", player.ballTouchedStep);
				report.AddAvg("Player/Demoed Ratio", player.isDemoed);

				report.AddAvg("Player/Speed", player.vel.Length());
				Vec dirToBall = (state.ball.pos - player.pos).Normalized();
				report.AddAvg("Player/Speed Towards Ball", RS_MAX(0, player.vel.Dot(dirToBall)));

				report.AddAvg("Player/Boost", player.boost);

				// Dodge (flip) telemetry, 2026-12-01, MEASUREMENT ONLY (audit docs/reward_scenarios/CarEnergyPotential_FlipAudit_2026-12-01.md):
				// does the energy potential push low-boost cars to flip for no reason? A dodge = hasFlipped turning on this step.
				// Rate is per player-step (x1800 = per minute at tickSkip 4). The three boost buckets use the boost BEFORE the step, and each one
				// averages the dodge flag over the steps spent in that bucket, so Under 10 against Over 50 shows the pull of low boost directly.
				// Far From Ball Share, Speed Gain and On Ground Share average over dodge steps only.
				const bool dodge = player.prev && player.hasFlipped && !player.prev->hasFlipped;
				auto dodgeStats = [&](const std::string& pre) {
					report.AddAvg(pre + "Dodge Rate", dodge);
					if (player.prev) {
						const char* bucket = player.prev->boost < 10 ? "Dodge Rate Boost Under 10" : (player.prev->boost < 50 ? "Dodge Rate Boost 10 to 50" : "Dodge Rate Boost Over 50");
						report.AddAvg(pre + bucket, dodge);
					}
					if (dodge) {
						report.AddAvg(pre + "Dodge Far From Ball Share", (state.ball.pos - player.pos).Length() > 1500.f);
						report.AddAvg(pre + "Dodge Speed Gain", player.vel.Length() - player.prev->vel.Length());
						report.AddAvg(pre + "Dodge On Ground Share", player.prev->isOnGround);
					}
				};
				dodgeStats("Player/");
				report.AddAvg("Player/Team Bump Rate", (float)player.eventState.teamBump); // teammate hits per player-step (2026-12-01, with TeammateBumpPenalty)

				if (player.ballTouchedStep)
					report.AddAvg("Player/Touch Height", state.ball.pos.z);

				// The same player stats split by game mode (2026-11-29, user-directed): sections "Player 1v1" / "Player 2v2" / "Player 3v3"
				// ("Player Uneven" for unequal teams). The totals above stay, and are the car-weighted mix of these.
				{
					int blue = 0, orange = 0;
					for (const Player& other : state.players) (other.team == Team::BLUE ? blue : orange)++;
					const std::string mode = std::string("Player ") + (blue != orange ? std::string("Uneven") : std::to_string(blue) + "v" + std::to_string(blue)) + "/";
					report.AddAvg(mode + "In Air Ratio", !player.isOnGround);
					report.AddAvg(mode + "Ball Touch Ratio", player.ballTouchedStep);
					report.AddAvg(mode + "Demoed Ratio", player.isDemoed);
					report.AddAvg(mode + "Speed", player.vel.Length());
					report.AddAvg(mode + "Speed Towards Ball", RS_MAX(0, player.vel.Dot(dirToBall)));
					report.AddAvg(mode + "Boost", player.boost);
					report.AddAvg(mode + "Under 10 Boost Ratio", player.boost < 10);
					// 2026-12-05 (user-directed): boost per minute by mode. Collected / Used are per car; Team Boost Collected is that times the team size.
					if (const auto flow = BoostFlowTelemetry::Step(player, state.deltaTime); flow.valid) {
						report.AddAvg(mode + "Boost Collected per Min", flow.collectedPerMin);
						report.AddAvg(mode + "Boost Used per Min", flow.usedPerMin);
						report.AddAvg(mode + "Team Boost Collected per Min", flow.collectedPerMin * (player.team == Team::BLUE ? blue : orange));
					}
					if (player.ballTouchedStep)
						report.AddAvg(mode + "Touch Height", state.ball.pos.z);
					report.AddAvg(mode + "Aerial Touch Ratio", player.ballTouchedStep && !player.isOnGround && state.ball.pos.z > 400);
					report.AddAvg(mode + "Demo Rate", (float)player.eventState.demo);
					dodgeStats(mode);
					report.AddAvg(mode + "Team Bump Rate", (float)player.eventState.teamBump);

					// Per-slice telemetry (2026-12-07, measurement only; see sliceEpSteps above). "Late" = 3 s or more after the reset, i.e. past the
					// drill's own opening. Sampled on the same 1-in-4 steps as the rest of this block, so the per-minute rates stay unbiased.
					const RLGC::CombinedState* mix = (learner && learner->envSet && stateIdx < learner->envSet->stateSetters.size())
						? dynamic_cast<const RLGC::CombinedState*>(learner->envSet->stateSetters[stateIdx]) : nullptr;
					if (mix && mix->lastChoice >= 0) {
						const std::string modeShort = blue != orange ? std::string("Uneven") : std::to_string(blue) + "v" + std::to_string(blue);
						for (int k = 0; k < mix->NumChoices(); k++)
							report.AddAvg("Slice Rows/" + modeShort + " " + mix->ChoiceName(k), mix->lastChoice == k);
						const std::string sp = "Slice " + mix->ChoiceName(mix->lastChoice) + "/" + modeShort + " ";
						const float perMin = 60.f / state.deltaTime;
						const bool late = sliceEpSteps[stateIdx] * state.deltaTime >= 3.f;
						const bool aerial = player.ballTouchedStep && !player.isOnGround && state.ball.pos.z > 400;
						const float goodPinch = RS_MAX(0, player.tickGoodPinches - player.tickSqzOwnGood) * perMin;
						report.AddAvg(sp + "Ball Touch Ratio", player.ballTouchedStep);
						report.AddAvg(sp + "Aerial Touch Ratio", aerial);
						report.AddAvg(sp + "Good Pinches per Min", goodPinch);
						report.AddAvg(sp + "Wavedashes per Min", player.tickDodgeLandings * perMin);
						if (late) {
							report.AddAvg(sp + "Late Aerial Touch Ratio", aerial);
							report.AddAvg(sp + "Late Good Pinches per Min", goodPinch);
						}
						// (No goals-for share: every arena's cars on both teams are counted, so it would read 0.5 by construction.)
						report.AddAvg(sp + "Goals per Min", state.goalScored ? perMin : 0.f);
					}
				}

				// Tripwires for the reward stack: aerials emerging / demo farming
				report.AddAvg("Player/Aerial Touch Ratio",
					player.ballTouchedStep && !player.isOnGround && state.ball.pos.z > 400);
				report.AddAvg("Player/Demo Rate", (float)player.eventState.demo);

				// Carry / catch telemetry (2026-11-08). State-only, so it reads the same with DribbleMastery and
				// CatchBallOnCar in or out of the stack (Telemetry/CarryCatchTelemetry.h; audit docs/reward_scenarios/*_2026-11-08.md).
				//   Carry/Time Fraction : share of player-steps with the ball carried on the roof/hood (the DribbleMastery gates).
				//   Carry/Start Rate    : carries beginning per player-step. Mean carry length in seconds = Time Fraction / Start Rate * (8/120).
				//   Carry/Toward Net Ratio, Carry/Canonical Ball Y, Carry/Speed: averaged over carry steps only (commitment vs circling).
				//   Catch/Slowing Touch Rate  : first-contact touches that removed >= 35% of a >= 400 uu/s car-relative incoming ball speed (Rev 5).
				//   Catch/Possession Catch Rate : those touches after which the ball sits on the car and moves with it.
				{
					namespace CCT = CarryCatchTelemetry;
					bool carry = CCT::InCarry(player, state);
					report.AddAvg("Carry/Time Fraction", carry);
					report.AddAvg("Carry/Start Rate", carry && !CCT::InCarryPrev(player, state));
					if (carry) {
						report.AddAvg("Carry/Toward Net Ratio", CCT::CarryTowardOpp(player, state) > 0.4f);
						report.AddAvg("Carry/Canonical Ball Y", CCT::CanonicalBallY(player, state));
						report.AddAvg("Carry/Speed", player.vel.Length());
					}
					report.AddAvg("Catch/Slowing Touch Rate", CCT::SlowingTouch(player, state));
					report.AddAvg("Catch/Possession Catch Rate", CCT::PossessionCatch(player, state));
				}
			}
		}

		if (state.goalScored)
			report.AddAvg("Game/Goal Speed", state.ball.vel.Length());
	}
}

int main(int argc, char* argv[]) {
	WavedashTickProbe::enabled = getenv("GGL_RENDER") == NULL; // 2026-12-06: tick-level wavedash count on every 4th arena (measurement only)
	// Keep stdout live when it isn't a terminal (kept from the current codebase - a logging fix,
	// not part of the regression). Under tools/run_trainer.sh stdout is a log file, so glibc
	// block-buffers; unitbuf flushes after every insertion so --follow behaves like a terminal.
	std::cout << std::unitbuf;

	// Exploiter-stack options (docs/EXPLOITERS.md). Plain launches are main training. --exploiter-auto (what
	// tools/run_exploiter.sh passes) resumes the slot's active exploiter or starts one from the newest main checkpoint;
	// --exploiter, --exploiter-name, --new-exploiter, --exploiter-steps and --slot also make it an exploiter run.
	// --together / --alone: whether main and the exploiter slots share this machine (compute split) or this run is alone.
	// --gco (docs/GCO.md): the GCO lineage (checkpoints_gco) instead of main's. Without exploiter options it's the GCO
	// run itself (--gco-from <checkpoint folder> picks the main checkpoint a new one starts from); with them, the
	// exploiter takes its snapshots and league from the GCO run.
	// --no-exploiter-pool: a main or GCO run that imports no exploiters (opponents are self-play, old versions and Nexto).
	std::string exploiterSnapshotArg, exploiterNameArg, gcoFromArg, exploiterTargetArg;
	int64_t exploiterStepsArg = 0;
	bool exploiterAuto = false, newExploiter = false, finishExploiter = false, discardExploiter = false;
	bool runTogether = false, slotGiven = false, gcoArg = false, noExploiterPool = false, gcoLegacyArg = false, gcoFreshArg = false, gcoFresh2Arg = false, gcoFresh3Arg = false, gcoFresh4Arg = false, gcoFresh4cArg = false, gcoFresh4c2Arg = false, gcoFresh4k2Arg = false;
	bool pulsar3Arg = false; // --pulsar3: the tickSkip-4 / actionDelay-0 fresh main lineage (ConfigurePulsar3)
	std::string gcoForkArm; // "ctrl" / "kick" / "opp" (--gco-fork-<arm>)
	int exploiterSlot = 0;
	for (int i = 1; i < argc; i++) {
		std::string arg = argv[i];
		if (arg == "--exploiter" && i + 1 < argc) {
			exploiterSnapshotArg = argv[++i];  // Main checkpoint folder to exploit, e.g. checkpoints_5.3/7467947161
		} else if (arg == "--exploiter-target" && i + 1 < argc) {
			exploiterTargetArg = argv[++i];    // External-bot exploiter (docs/GCO_EXPLOITER_PLAN.md): galactus|chronos|dice|nexto
		} else if (arg == "--exploiter-name" && i + 1 < argc) {
			exploiterNameArg = argv[++i];
		} else if (arg == "--exploiter-steps" && i + 1 < argc) {
			exploiterStepsArg = std::stoll(argv[++i]); // Final eval, save and finish at this many timesteps
		} else if (arg == "--exploiter-auto") {
			exploiterAuto = true;
		} else if (arg == "--new-exploiter") {
			newExploiter = true;
		} else if (arg == "--finish-exploiter" || arg == "--discard-exploiter") {
			(arg == "--finish-exploiter" ? finishExploiter : discardExploiter) = true;
			if (i + 1 < argc && argv[i + 1][0] != '-')
				exploiterNameArg = argv[++i];
		} else if (arg == "--slot" && i + 1 < argc) {
			exploiterSlot = std::atoi(argv[++i]);
			slotGiven = true;
		} else if (arg == "--together" || arg == "--alone") {
			runTogether = (arg == "--together");
		} else if (arg == "--gco") {
			gcoArg = true;
		} else if (arg == "--gco-fresh") {
			gcoArg = true;
			gcoFreshArg = true;
		} else if (arg == "--gco-fresh2") {
			gcoArg = true;
			gcoFreshArg = true;
			gcoFresh2Arg = true;
		} else if (arg == "--gco-fresh4") {
			gcoArg = true;
			gcoFreshArg = true;
			gcoFresh3Arg = true; // the same configuration as fresh3 (mix, twins off), then the heads on and its own folder / run name
			gcoFresh4Arg = true;
			setenv("GGL_CRITIC_HEADS", "1", 1); // before the first CriticHeadsEnabled() call (the models are built later)
		} else if (arg == "--gco-fresh4c2") { // H-010 replicate: the coupled fork with seed 456 and its own folder
			gcoArg = true; gcoFreshArg = true; gcoFresh3Arg = true; gcoFresh4Arg = true; gcoFresh4cArg = true; gcoFresh4c2Arg = true;
			setenv("GGL_CRITIC_HEADS", "1", 1);
			setenv("GGL_HEADS_COUPLE", "0.1", 1);
		} else if (arg == "--gco-fresh4k2") { // H-010 replicate control: detached heads (coupling 0), seed 456, own folder
			gcoArg = true; gcoFreshArg = true; gcoFresh3Arg = true; gcoFresh4Arg = true; gcoFresh4k2Arg = true;
			setenv("GGL_CRITIC_HEADS", "1", 1);
		} else if (arg == "--gco-fresh4c") {
			gcoArg = true; gcoFreshArg = true; gcoFresh3Arg = true; gcoFresh4Arg = true; gcoFresh4cArg = true;
			setenv("GGL_CRITIC_HEADS", "1", 1);
			setenv("GGL_HEADS_COUPLE", "0.1", 1);
		} else if (arg == "--gco-fresh3") {
			gcoArg = true;
			gcoFreshArg = true;
			gcoFresh3Arg = true;
		} else if (arg == "--gco-fork-ctrl" || arg == "--gco-fork-kick" || arg == "--gco-fork-opp" || arg == "--gco-fork-kickopp" || arg == "--gco-fork-ctrl2"
			|| arg == "--gco-fork-nexto" || arg == "--gco-fork-galactus" || arg == "--gco-fork-chronos" || arg == "--gco-fork-dice" || arg == "--gco-fork-nexchron" || arg == "--gco-fork-nexchronkick" || arg == "--gco-fork-nexchron2" || arg == "--gco-fork-ts2" || arg == "--gco-fork-ts2deep" || arg == "--gco-fork-ts2critdeep" || arg == "--gco-fork-ts2wide" || arg == "--gco-fork-kick2") {
			gcoArg = true;
			gcoFreshArg = true;
			gcoForkArm = arg.substr(std::string("--gco-fork-").size());
		} else if (arg == "--gco-5.3") {
			gcoArg = true;
			gcoLegacyArg = true;
		} else if (arg == "--gco-from" && i + 1 < argc) {
			gcoFromArg = argv[++i];
			gcoArg = true;
		} else if (arg == "--no-exploiter-pool") {
			noExploiterPool = true;
		} else if (arg == "--pulsar3") {
			pulsar3Arg = true;
		} else {
			std::cout << "Unknown argument \"" << arg << "\". Options: --exploiter-auto, --slot <N>, --new-exploiter, "
				<< "--exploiter <checkpoint folder>, --exploiter-name <name>, --exploiter-steps <N>, --exploiter-target <bot>, "
				<< "--finish-exploiter [name], --discard-exploiter [name], --together, --alone, "
				<< "--gco, --gco-fresh, --gco-5.3, --gco-from <checkpoint folder>, --no-exploiter-pool, --pulsar3\n";
			return 1;
		}
	}
	bool exploiterRunArg = exploiterAuto || !exploiterSnapshotArg.empty() || !exploiterNameArg.empty() || newExploiter
		|| exploiterStepsArg > 0 || slotGiven || !exploiterTargetArg.empty();
	// Main 6.0 and its exploiters use the ball-prediction obs; the GCO lineage (and exploiters targeting it) keep 5.3's
	g_GCOLegacy = gcoLegacyArg;
	g_BallPredObs = !gcoLegacyArg;
	if (pulsar3Arg) {
		if (gcoArg || exploiterRunArg) {
			std::cout << "[CONFIG] --pulsar3 is its own lineage and can't be combined with --gco* or exploiter options. Not starting.\n";
			return 1;
		}
		// Before any env is built: the reward potentials read these in MakeEnv, and they must equal cfg.ppo.gaeGamma (ConfigurePulsar3) or PBRS stops telescoping.
		g_Pulsar3 = true;
		g_TrainGamma = PULSAR3_GAMMA;
		g_RewardStepScale = 0.5f;
		if (P2GPUTrain()) {
			g_TrainGamma = 0.9969f; // ConfigureP2GPU's gaeGamma
			g_RewardStepScale = 1.f;
			g_Pulsar3OldWavedash = true;
			g_Pulsar3WavedashWeight = 1.f;
			g_Pulsar3RolvWeight = 0.f;
		}
		noExploiterPool = true; // the 6.1 exploiter pool was trained at 15 Hz: wrong rate for this lineage's arenas
	}

	// Initialize RocketSim with collision meshes (run from the repo/build dir;
	// provision them with tools/get_collision_meshes.sh if missing)
	RocketSim::Init("collision_meshes");

	// Make configuration for the learner
	LearnerConfig cfg = {};

	// Per-platform default, deliberately NOT AUTO: the training box must fail LOUDLY if CUDA
	// goes missing (AUTO would silently fall back to CPU at ~1/100 speed on a driver hiccup),
	// and the Mac checkout (render/analysis/smoke) should use the Apple GPU without env vars.
#ifdef __APPLE__
	cfg.deviceType = LearnerDeviceType::GPU_MPS;
#else
	cfg.deviceType = LearnerDeviceType::GPU_CUDA;
#endif
	// Override the device with GGL_DEVICE=cpu|cuda|mps|auto. Handy for running a live viewer
	// (GGL_RENDER=1) on CPU while the GPU is fully occupied by a training process — a single
	// render arena is cheap.
	if (const char* d = std::getenv("GGL_DEVICE")) {
		std::string dev = d;
		if (dev == "cpu" || dev == "CPU")        cfg.deviceType = LearnerDeviceType::CPU;
		else if (dev == "auto" || dev == "AUTO") cfg.deviceType = LearnerDeviceType::AUTO;
		else if (dev == "mps" || dev == "MPS")   cfg.deviceType = LearnerDeviceType::GPU_MPS;
		else                                     cfg.deviceType = LearnerDeviceType::GPU_CUDA;
	}

	// 5.0: tickSkip 8, actionDelay 0 (from 4.0's tickSkip 4 + delay 3). The 4.0 choice
	// optimized the CONTROL CEILING; the 4.0 record settled that the binding constraint
	// is LEARNABILITY: ts8 halves every action chain in decision-space and doubles
	// per-decision consequence mass (MECHANICS.md sample-economics — wavedash stuck at
	// 11% for billions of steps at ts4, per-instance SNR ~0.18), and Nexto-class bots
	// developed wavedashes/speedflips AT ts8. Zero delay = max action-effect
	// correlation for precision mechanics (revisit only if RLBot sim-to-real matters).
	// Gamma re-derived above; fresh run required (obs prevAction + dynamics semantics).
	// 6.0: actionDelay 7 (was 0). Matches the live RLBot client (play with 0 was erratic) and
	// Chronos/Galactus (both trained with 7), so the in-training opponents act as trained.
	// Requires actionDelay <= tickSkip.
	cfg.tickSkip = 8;
	cfg.actionDelay = 7;

	cfg.numGames = 1024;

	// Pipelined collection: collect iteration N+1 (worker, frozen policy snapshot) while N
	// processes+learns. Collection and consumption are near-equal (~0.6s each at ts8) and fully
	// sequential without this — the single biggest throughput lever, ~1.5-2x.
	// KILL SWITCH if anything looks off (ratio/KL spikes, entropy crash, Elo bleed):
	// set false, rebuild, restart — the flag-off path is the exact pre-pipeline sequential code.
	cfg.pipelinedCollection = true;

	// Leave this empty to use a random seed each run
	cfg.randomSeed = 123;

	// 200k, the proven-good-era value (the recent uncommitted 100k edit was NOT in the good run).
	// 2026-11-17 (user-directed): 200k -> 400k rows per iteration (noisier sparse-goal advantages under GCO). batchSize follows it.
	// miniBatchSize stays 25k (divides 400k, 16 passes), so the learn-pass peak is unchanged. Revert: 200'000.
	int tsPerItr = 400'000;
	cfg.ppo.tsPerItr = tsPerItr;
	cfg.ppo.batchSize = tsPerItr;
	// 100k (was 200k): at 512-wide the learn pass holds autograd for policy+critic+goal-critic
	// simultaneously — 200k rows peaked ~12.7GB of saved activations and OOM'd the 16GB card at the
	// goal critic's forward. Halving the minibatch halves that peak; the minibatch loop accumulates
	// gradients so the update is mathematically identical, just two passes instead of one.
	// 50k (2026-07-12, late): OOM'd again mid-run with ~6GB of the card held by DESKTOP GRAPHICS
	// (viz viewer + browser) - the trainer's burst headroom was ~700MB. 50k halves the learn peak
	// again (same accumulated math, 4 passes). Side effect kept in mind: the reachability InfoNCE
	// subsample (512/minibatch) now runs 4x per epoch instead of 2x - mildly more aux training,
	// same as the accepted 200k->100k change. Revert to 100k if the graphics pressure goes away.
	// 2026-07-22 (6M cold start): the 512->1152 width bump ~2.25x'd the per-row saved activations
	// across the trunk + all three dense heads, so the learn-pass autograd peak scales the same.
	// Cut 50k -> 20k to hold that peak roughly constant (gradient accumulation => mathematically
	// identical update, 10 passes instead of 4). Raise back toward 25-30k only if the card shows
	// headroom in practice (no desktop-graphics contention). The reachability InfoNCE subsample
	// (512/minibatch) now runs 10x/epoch - same benign side effect as the earlier 200k->50k cuts.
	// 2026-07-28: the theory-from-parts merge added the rhat1/rhat2 twins, which mirror the
	// critic's config like the vdag twins do - so the 5x1280 critic-family head count went 3 -> 5
	// and it is that count, times the per-row saved activations, that dominates the learn peak
	// (measured: 11.91GB of PyTorch tensors, OOM on a 20000x1280 head forward = the 98MiB alloc
	// in the crash, on a card with ~13.2GB free after desktop graphics). That path is now
	// DISABLED (PPOLearnerConfig::vdagTheoryEnabled), putting the head count back at 3.
	// Held at 10k rather than restored to 20k: the overnight 2026-07-28 run (theory ON, 10k)
	// trained fine for ~5h but sat at 12.0-12.7GB with ~240MB free and took 8 memory-pressure
	// crash-restarts in 8h as desktop graphics moved. Dropping to 3 heads at this same 10k is
	// what buys the headroom back; 20k would spend it again.
	// ^ That paragraph is stale: the value has been 20k since (committed), so the run has in fact
	// been spending that headroom. Recorded rather than deleted because the crash-restart count is
	// the only measured datapoint on this card's real margin.
	// 2026-07-29 (critic trunk): the value heads were factored behind a shared critic_trunk, so
	// per-row saved activations fall to ~57% of the previous config. Counting 1280-equivalent
	// width x layers per row, ignoring the LN/act intermediates that scale everything alike:
	//     before  trunk 3456 x2 forwards + critic 6400 + vdag 12800 + goal 6400 + policy 2304
	//             ~= 34.8k
	//     after   trunk 3456 x1 + critic_trunk 3840 + 4 heads x 2560 + policy 2304 ~= 19.8k
	// So the ROW BUDGET at a constant peak rises ~1.75x: 20k -> ~35k. Spending only part of that
	// (20k -> 25k, ~0.71x the previous peak) deliberately banks the rest as OOM margin, because
	// this run has NO automatic memory guard and the measured history above is 8 crash-restarts in
	// 8h at ~240MB free. 40k is the next rung and is ~1.14x the previous peak - i.e. RISKIER than
	// what was already crash-looping; only go there after watching actual GPU memory across a
	// learn pass with the viz running.
	// miniBatchSize MUST DIVIDE batchSize (200k) - PPOLearner's ctor hard-fails otherwise, so the
	// tempting round numbers 32k/30k are not available. Legal rungs from here: 25k, 40k, 50k.
	// DO NOT put this back to 100k: that value belongs to the 512-wide era two architecture
	// changes ago (see the 200k->100k->50k->20k ladder above, each step forced by a capacity
	// increase). At this width 100k is ~10x the per-minibatch activation peak of a config that
	// already measured ~12GB of 16.3GB - it OOMs on the first learn pass.
	cfg.ppo.miniBatchSize = 25'000;

	// BF16 inference for collection + GAE value preds. rho/gate evals request fp32 explicitly and
	// grad-enabled forwards (InfoNCE training) always run fp32, so the gate is unaffected.
	cfg.ppo.useHalfPrecision = true;

	// GGL_SMOKE=1: shrink the fleet + iteration so an offline sandbox (Mac CPU, resuming a
	// COPY of the real checkpoints with WANDB_MODE=offline) can complete iterations in
	// tens of seconds and exercise the full loop - env creation, checkpoint resume, boot
	// probe, steering derivation/gates, metric send. Everything else stays production.
	// NEVER set on the training box.
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0") {
		cfg.numGames = 128;
		int smokeTs = 25'000;
		cfg.ppo.tsPerItr = smokeTs;
		cfg.ppo.batchSize = smokeTs;
		cfg.ppo.miniBatchSize = smokeTs;
		// bf16 is a CUDA fast path; on CPU (the smoke device) it hits conversion-per-op
		// slow paths that stretch one iteration into tens of minutes
		cfg.ppo.useHalfPrecision = false;
		// Sequential collection: (a) a smoke should be deterministic; (b) torch-cpu on
		// macOS produced non-finite trunk outputs from FINITE weights+obs exactly when the
		// learn pass started overlapping the collect worker's inference (concurrent
		// Accelerate GEMMs from two threads) - an environment bug this box's CUDA build
		// does not have. Diagnosed 2026-07-14 via the InferPolicyProbsFromModels probe.
		cfg.pipelinedCollection = false;
		// NOTE: any override of a value assigned LATER in this function does not belong
		// here - this block runs first and would be clobbered. Re-apply it next to the
		// production assignment instead (see the Nexto serveFrac and reference-cadence
		// smoke overrides).
		RG_LOG("GGL_SMOKE: numGames 128, tsPerItr 25k, fp32, sequential (offline sandbox smoke)");
	}

	cfg.ppo.epochs = 2;
	cfg.ppo.entropyScale = 0.035f;

	// ADVANTAGE FILTERING (2026-07-29, user-directed): the policy trains only on the top 50% of
	// rows by post-injection advantage; the threshold is a buffer-wide quantile taken after GAE
	// and after the HEADROOM/goal-critic injectors, so it selects on the number the policy loss
	// actually consumes. Value heads (critic, goal critic, V-dagger twins, reachability) keep
	// every row - only the PPO term is filtered - and the kept rows are renormalized by their
	// count, so this is a change of WHICH rows teach, not of step size. Revert = 1.0f.
	// Watch, in order: AdvFilter/Kept Positive Frac (near 1.0 = the update is pure
	// self-imitation, the clipping-ratchet asymmetry that once bled Elo while the viewer looked
	// better), Policy Entropy (a collapse means overcommitment), then the Nexto/* goal slope -
	// the only pool-inflation-proof read on whether this actually helped.
	cfg.ppo.advFilterFrac = 0.5f;
	// MAGNITUDE (2026-07-30, user-directed): rank by |advantage|, not signed advantage, so the
	// retained half is the two TAILS rather than "everything above the median". Reason: the PPO
	// per-row gradient is |A| * grad(log pi), so a median cut spends the entire budget on the
	// least informative half of the positives (rows near A ~ +0 that the critic already
	// predicted) while discarding the largest-|A| rows in the buffer. Same kept count, same
	// renormalization - only WHICH rows teach changes. This also defuses the known ratchet risk
	// above rather than merely watching it.
	// PRE-REGISTERED: Kept Positive Frac must fall off ~1.0 (confirms the switch took effect) and
	// Dropped Abs Adv Mean must fall relative to its TOP_SIGNED value (confirms the dropped rows
	// really are the low-information ones). Success = Nexto/* goal slope at or above its current
	// trend over the next ~1B steps; Policy Entropy must not collapse. Revert = TOP_SIGNED.
	cfg.ppo.advFilterMode = AdvFilterMode::MAGNITUDE;

	// Reachability: aux InfoNCE heads on the shared trunk. gateEnabled = false under FRONTIER-9:
	// every reward component is now zero-sum/antisymmetric and ungated by design (gating breaks ZS
	// symmetry - positive side muted, mirror charged in full - and PBRS telescoping), so the gate
	// would be a mathematical no-op anyway; this makes that explicit. Keep enabled=true: the heads
	// still feed the InfoNCE trunk aux + Reach/* plasticity canaries.
	cfg.ppo.reachability.enabled = true;
	cfg.ppo.reachability.gateEnabled = false;
	// Third goal-space head (2026-07-14): canonical CAR pos+vel - the movement-capability
	// frontier for META steering. Offline (conservative frozen-phi test): calibration
	// DECISIVELY monotone (~7x the ball head's margin; window 45 chosen by margin across
	// {20,45,90}); per-cluster causal steerability NOT yet demonstrated offline (0/3
	// clusters clean). Revert = false. Record: research/tools/carstate_head_validate.py.
	// INCIDENT (2026-07-14, same day): the first deployment let this head's InfoNCE
	// co-train phi AND the shared trunk while the fresh head was at chance - its loss
	// alone (~2x every other aux term combined; Reach/Aux Loss 0.5 -> 1.0+) churned the
	// policy's representation and Rating slid ~125 off its 1462 peak across ALL modes in
	// ~500 iterations, with every guard green (no guard watched this gradient path). The
	// head now trains DETACHED by default (carStateCouple = 0, PPOLearnerConfig.h): only
	// psi_carstate gets gradients - exactly the offline-validated frozen-phi regime the
	// detector gate passed in. Its loss reports separately (Reach/Car State Loss) so
	// Reach/Aux Loss keeps its ~0.5 baseline = the live verification that this is fixed.
	cfg.ppo.reachability.carStateHead = true;
	// With the gate off, the rho/gate reads (3 full-buffer model passes/iter, the biggest single
	// consumption cost after PPO Learn) feed only the Reach/* panels — refresh those every 16
	// iterations instead. The InfoNCE trunk aux (the part that helps learning) is unaffected.
	cfg.ppo.reachability.diagEveryIters = 16;

	// The goal proposer / drill bank / car-proposer bundle was REMOVED 2026-07-25. It had been
	// explicitly disabled since the 9uz761ua regression (enabling it decelerated the best run
	// ~10x), and its config block configured a delta net that was never constructed.
	// History: git log -- GigaLearnCPP/src/private/GigaLearnCPP/PPO/Proposer.cpp

	// Wide clip (cold return-sigma is ~2-4 under this near-sparse stack; default 10 compressed the
	// first goals). 50 releases the full 150 once sigma >= 3 and bounds the tail.
	cfg.ppo.rewardClipRange = 50;

	cfg.ppo.gaeGamma = TRAIN_GAMMA; // ~15s half-life at 15Hz (5.0 tickSkip 8); MUST match the PBRS reward gammas above

	// Secondary goal-only critic: long-horizon credit on the one unfarmable signal. Independent net,
	// raw obs in; advantages blended at beta = 25% of dense-advantage scale (std-matched, centered).
	// VALIDATION: GoalCritic/Value-Outcome Corr and Adv-Outcome Corr must be POSITIVE once goals flow;
	// negative = channel/sign bug -> set beta = 0 (critic still trains, no blend) and investigate.
	cfg.ppo.goalCritic.enabled = true;
	cfg.ppo.goalCritic.gamma = 0.9994f;   // ~77s half-life at 15Hz (5.0 tickSkip 8; re-derived)
	cfg.ppo.goalCritic.beta = 0.25f;
	cfg.ppo.goalCritic.lr = 1.5e-4f;
	// Private head on top of critic_trunk (2026-07-29): 5x1280 on raw obs -> 2x1280 on the shared
	// value body, 6.87M -> 3.29M. This is the change that gives up its gradient isolation - see
	// the criticTrunk block below and PPOLearnerConfig::criticTrunk.
	cfg.ppo.goalCritic.model.layerSizes = { 1280, 1280 };

	cfg.ppo.policyLR = 1.5e-4;
	cfg.ppo.criticLR = 1.5e-4;

	// ASYMMETRIC RESIDUAL NETS (2026-07-24 cold start, user-directed). Three changes at once,
	// all shape-breaking, so this needs its own checkpoint folder (see cfg.checkpointFolder):
	//
	//   (a) RESIDUALS everywhere (PartialModelConfig::addResiduals). layerSizes[0] is a plain
	//       stem, every following PAIR becomes x <- Act(x + LN(W2 Act(LN(W1 x)))). {W,W} is
	//       unchanged by the flag, {W,W,W} = stem+1 block, 5 entries = stem+2 blocks. This is
	//       the BroNet shape (Nauman et al. 2024); the local bake-off (~/Projects/experiments/
	//       arch/RESULTS.md, 5 seeds x 10 min) measured residual+LN nets at ~20x the SAMPLE
	//       efficiency of a plain LN-MLP (60 vs 3 touches at matched 0.9M steps) with the
	//       tightest seed spread of any arm. It also directly targets the effective-rank decay
	//       noted below: a residual stream is the documented fix for on-policy plasticity loss
	//       (arXiv 2405.19153), where widening only treats the symptom.
	//
	//   (b) POLICY SHRUNK 1152 -> 768 (3 entries = stem + 1 block): ~4.09M -> ~2.14M params.
	//       SimBa (2410.09754) and BRO (2405.16158) both find actor scaling contributes ~nothing
	//       while critic scaling pays - SimBa's own defaults are actor 128 / critic 512, a 4x
	//       ratio, so 768/1280 here is mild. The freed SPS funds (c).
	//
	//   (c) VALUE HEADS WIDENED AND DEEPENED to 5x1280 (stem + 2 blocks): critic ~3.98M ->
	//       ~8.03M, goal critic ~2.92M -> ~6.85M. Depth is only safe now because of (a) - the
	//       bake-off's plain 16-layer stack LOST badly to a 4-layer one (142 vs 214).
	//       *** COST WARNING: vdag1/vdag2 mirror the critic's config automatically
	//       (PPOLearner.cpp), so every critic parameter is paid THREE times: critic-family goes
	//       ~11.9M -> ~24.1M. Total dense params ~20M -> ~38M. ***
	//       ^ SUPERSEDED 2026-07-29: those numbers described four INDEPENDENT 5x1280 value stacks.
	//       They are now factored behind a shared critic_trunk (see the criticTrunk block below),
	//       critic family ~17.9M / net ~24.9M. The "paid three times" mechanism is unchanged and
	//       still the reason head depth is the expensive dimension here.
	//       Widths stay 128-aligned (768=6x128, 1280=10x128) for tensor cores. The learn-pass
	//       activation peak grows with width x depth, so watch for OOM - the 512->1152 bump
	//       already forced a miniBatchSize cut, and this one may force another.
	//
	// The trunk keeps its 1152 width but gains a third layer so it gets a residual stream too
	// ({1152,1152} would be flag-immune); it is shared perception feeding both heads, so it is
	// deliberately NOT shrunk with the policy.
	// History kept: the 256->512 bump was licensed by a saturation probe (49-74% spectral
	// utilization at 256, effective rank grinding down all run); 512->1152 followed the same
	// "underused capacity is nearly free" logic. Inference is latency-bound on the 5080, so SPS
	// cost stays sub-proportional to dense FLOPs - but measure it from the log, and if the
	// policy shrink costs strength, revert (b) alone by putting policy back to 1152.
	bool addResiduals = true;
	cfg.ppo.sharedHead.addResiduals = addResiduals;
	cfg.ppo.policy.addResiduals = addResiduals;
	cfg.ppo.critic.addResiduals = addResiduals;
	cfg.ppo.criticTrunk.addResiduals = addResiduals;
	cfg.ppo.goalCritic.model.addResiduals = addResiduals;
	cfg.ppo.reachability.phi.addResiduals = addResiduals;
	cfg.ppo.reachability.psi.addResiduals = addResiduals;


	cfg.ppo.sharedHead.layerSizes = { 1152, 1152, 1152 };  // stem + 1 residual block
	cfg.ppo.policy.layerSizes = { 768, 768, 768 };         // SHRUNK: stem + 1 block
	// 6.0 (2026-11-01, user-directed): a shallower trunk feeding deeper heads. Shared head 2 deep (a stem and one
	// plain layer: {W,W} gets no residual block), policy 4 deep and wider (stem + 1 block + a trailing plain layer,
	// ~2.14M -> ~3.9M params). The critic side gets its 4 below the trunk from critic_trunk 2 + each head's 2 (below).
	// The 5.3/GCO lineage keeps the sizes above: its checkpoints have those shapes.
	if (g_BallPredObs) {
		cfg.ppo.sharedHead.layerSizes = { 1152, 1152 };
		cfg.ppo.policy.layerSizes = { 1024, 1024, 1024, 1024 };
	}

	// SECOND SHARED TRUNK, VALUE-SIDE ONLY (2026-07-29, user-directed). The four value heads used
	// to be four independent 5x1280 stacks reading the main trunk (critic + vdag1 + vdag2, which
	// mirror the critic's config automatically, + a standalone raw-obs goal critic) = ~31.0M
	// params, 82% of the whole net. The first three layers are now factored out into critic_trunk
	// and each head keeps two private layers:
	//     critic_trunk {1280,1280,1280} = 4.76M     (stem + 1 block, on the 1152 main trunk)
	//     critic / vdag1 / vdag2 / goal_critic {1280,1280} = 3.29M each
	//     critic family 31.0M -> 17.9M (-42%); whole net ~38.0M -> ~24.9M (-34%)
	// The point is NOT the parameter count - it is the learn-pass activation peak, which is what
	// actually caps miniBatchSize: saved 1280-wide layer activations per row go 20 -> 11, and the
	// main trunk is now materialized ONCE for all value heads instead of twice (PPOLearner::Learn's
	// fnValueTrunk). That is what funds the miniBatchSize bump above.
	// TWO LAYERS PER HEAD IS A FLOOR, NOT A TUNING CHOICE: vdag1/vdag2 are only useful as the
	// min() anti-ratchet if they are genuinely different functions. Give them one private layer
	// each on a shared body and they collapse toward the same function, disarming the guard that
	// COMPOSITION_CRITIC.md section 4.4 measured (H inflating 0.3 -> 11.8 with nothing behind it).
	// If params must come down further, take them from critic_trunk's depth, not the heads'.
	cfg.ppo.criticTrunk.layerSizes = { 1280, 1280, 1280 };
	// 6.0: 2 deep, so the value path below the shared head is 4 (trunk 2 + the 2-layer floor per head kept)
	if (g_BallPredObs)
		cfg.ppo.criticTrunk.layerSizes = { 1280, 1280 };
	cfg.ppo.criticTrunk.addOutputLayer = false;  // it is a body; MakeModels asserts this
	cfg.ppo.critic.layerSizes = { 1280, 1280 };  // private head on top of critic_trunk
	// Reachability phi/psi are CONTRASTIVE/regression heads, not value
	// heads: the critic-scaling evidence above does not cover them, and over-parameterized
	// InfoNCE embeddings can overfit the contrastive task. Grown only modestly (256x2 ->
	// 384x3 = stem + 1 block); if reach accuracy or drill quality regresses, revert these two
	// lines first - they are the least-supported part of this change.
	cfg.ppo.reachability.phi.layerSizes = { 384, 384, 384 };
	cfg.ppo.reachability.psi.layerSizes = { 384, 384, 384 };
	cfg.ppo.reachability.lr = 3e-4f;

	// Speed knob kept from the post-good-era "speed 2" commit (2211cce): larger rho-read chunks
	// fill the GPU better. This only changes CHUNKING of the gate's rho reads, never their values,
	// so it's a pure throughput win with zero behavioral effect on the gate.
	cfg.ppo.reachability.scoreChunkSize = 16384;

	// Muon for the dense nets (RMS-matched, Adam LRs transfer). Reachability heads stay Adam:
	// contrastive InfoNCE embeddings train poorly under orthogonalized updates.
	auto optim = ModelOptimType::MUON;
	cfg.ppo.policy.optimType = optim;
	cfg.ppo.critic.optimType = optim;
	cfg.ppo.criticTrunk.optimType = optim;
	cfg.ppo.sharedHead.optimType = optim;
	// The goal critic was the ONLY dense net still on Adam, and not by decision: its
	// activationType / addLayerNorm / addResiduals were all set explicitly on the lines around
	// here while optimType was never assigned, so it fell through to PartialModelConfig's ADAM
	// default. Muon now, like every other dense net (2026-07-29). The vdag twins get it for free
	// by mirroring the critic's config. NOTE this is a real change, not a cleanup: the LRs here
	// were chosen as Adam LRs that transfer to Muon RMS-matched, so it lands with the cold start.
	cfg.ppo.goalCritic.model.optimType = optim;

	// 6.0 (2026-11-01, user-directed): GELU everywhere, critic_trunk included (5.3 never set its activation,
	// so it fell through to PartialModelConfig's RELU default, the same way the goal critic's optimizer once
	// did). The 5.3/GCO lineage keeps LeakyReLU and its RELU critic trunk: an activation isn't stored in a
	// checkpoint, so a GCO checkpoint would load under GELU without error and play wrong.
	auto activation = g_BallPredObs ? ModelActivationType::GELU : ModelActivationType::LEAKY_RELU;
	cfg.ppo.policy.activationType = activation;
	cfg.ppo.critic.activationType = activation;
	cfg.ppo.sharedHead.activationType = activation;
	cfg.ppo.reachability.phi.activationType = activation;
	cfg.ppo.reachability.psi.activationType = activation;
	cfg.ppo.goalCritic.model.activationType = activation;
	if (g_BallPredObs)
		cfg.ppo.criticTrunk.activationType = activation;

	bool addLayerNorm = true;
	cfg.ppo.policy.addLayerNorm = addLayerNorm;
	cfg.ppo.critic.addLayerNorm = addLayerNorm;
	cfg.ppo.criticTrunk.addLayerNorm = addLayerNorm;
	cfg.ppo.sharedHead.addLayerNorm = addLayerNorm;
	cfg.ppo.reachability.phi.addLayerNorm = addLayerNorm;
	cfg.ppo.reachability.psi.addLayerNorm = addLayerNorm;
	cfg.ppo.goalCritic.model.addLayerNorm = addLayerNorm;

	// GEOMETRY (4th rung) — three INDEPENDENT nets on raw obs, no trunk. Deliberately small:
	// geo_v is a scalar field whose only job is to satisfy a local PDE, and its cost is one
	// extra input-gradient per minibatch, so width here buys little and costs learn-pass peak
	// memory (the constraint that forced the r-hat heads off in the first place).
	// ON as of the 5.3 cold start. This is a FRESH-RUN mechanism (see the config comment and
	// research/reports/GEOMETRIC_CRITIC.md): it actuates as a PERMANENT 4th potential at a
	// constant mix weight, and its largest measured wins are early, so it belongs to a lineage
	// from step 0 rather than being inserted mid-run. Revert is this flag.
	cfg.ppo.geoEnabled = true;
	cfg.ppo.geoModel.layerSizes = { 384, 384 };
	cfg.ppo.geoModel.activationType = activation;
	cfg.ppo.geoModel.addLayerNorm = addLayerNorm;
	cfg.ppo.geoModel.addResiduals = false;   // 2 layers: addResiduals is a no-op at this depth

	// Skill rating: Elo-style eval matches vs saved versions (logged as Rating/1v1). Also turns on
	// savePolicyVersions.
	//
	// Rating/1v1 IS INFLATED and is kept only for continuity. AddVersion copies the main's CURRENT
	// rating into each new version (PolicyVersionManager.cpp:50) and every goal moves BOTH sides,
	// so the pool's rating tracks the agent and the number is a treadmill: measured ~6x overstatement
	// (54% real win share against a predicted 75%). Read Ref/Oldest Share instead - the reference set
	// below is fixed, is never trained against, and therefore cannot inflate. Both series publish for
	// this run so the two can be compared directly; retire Rating/1v1 in a later change.
	cfg.skillTracker.enabled = true;

	// Permanent reference set: the honest yardstick. Log-spaced past checkpoints kept OUTSIDE the
	// rotating version ring, never evicted at the oldest end, never trained against.
	cfg.skillTracker.maxReferences = 8;
	cfg.skillTracker.referenceUpdateInterval = 64;

	// Train against archived past selves. ON since 2026-07-25, when the QD league was removed:
	// it is now the only self-play opponent source. The cascade is sequential and Nexto rolls
	// first, so the realized share is (1 - 0.15) * 0.30 = 0.255, and total non-self exposure is
	// 0.15 + 0.255 = 0.405 - deliberately equal to what the run measured before the strip
	// (Nexto 0.089 + league 0.319 = 0.408). That holds "how much non-self exposure" fixed while
	// "who the opponents are" changes, so the two are not confounded in one step. The exposure
	// level itself was tuned once (descendOpponentFrac 0.25 -> 0.35, after measuring
	// exploitability by archived styles) and should move only as its own experiment.
	cfg.trainAgainstOldVersions = true;
	cfg.trainAgainstOldChance = 0.30f;

	// GGL_SMOKE re-application (MUST live here, after the production assignments above - the
	// smoke block higher up runs first and would be clobbered). At production cadence a version
	// is archived every 25M steps and the reference battery runs every 64 iterations, so a short
	// smoke would report Ref/* never and prove nothing about the archive -> decimate -> save ->
	// reload -> battery path. These values exercise all of it within ~10 CPU iterations.
	// Never set on the trainer.
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0") {
		cfg.tsPerVersion = 50'000;                        // ~2 smoke iterations per version
		cfg.skillTracker.updateInterval = 2;
		cfg.skillTracker.referenceUpdateInterval = 3;
		cfg.skillTracker.simTime = 20;                    // long enough that a random-init
		                                                  // policy actually scores, so the smoke
		                                                  // exercises Ref/Share and its persistence
		cfg.skillTracker.maxReferences = 4;               // small enough that decimation fires
		RG_LOG("GGL_SMOKE: tsPerVersion 50k, reference battery every 3 iters "
			"(exercises archive -> decimate -> save -> reload -> Ref/* panels)");
	}

	// FRESH RUN (4.0): the team-play lineage - padded 230-dim obs (AdvancedObsPadded(3)),
	// PHASE A all-1v1 curriculum, otherwise the proven 3.1 config (512-wide, secondary
	// goal critic; the 5.0 cold start re-timed it: tickSkip 4 -> 8, gamma 0.9985 ->
	// 0.9969, see TRAIN_GAMMA). Its own checkpoint folder + wandb run name so it
	// can NEVER accidentally resume the 3.1 lineage (obs 109 -> 230; the loader would abort
	// on the trunk's first Linear anyway, but the folder split keeps the failure impossible
	// rather than merely loud).
	// COLD START 2026-07-25 ("5.1"). The net is UNCHANGED from checkpoints_resid except for the
	// policy head's input width: conforming to COMPOSITION_CRITIC.md removed the 5-column Ladder
	// wire, so the head is 1152 (plain trunk width) where the resid lineage's checkpoints are
	// 1157. That alone forces a fresh lineage - resuming would abort on the policy head's first
	// Linear. Riding the same restart: the QD league removal, training against archived past
	// selves, and the permanent reference set.
	// A FRESH FOLDER is what makes this safe rather than merely loud: checkpoints_resid stays
	// fully intact (7.0 GB, 8 checkpoints, ~950M steps) instead of having every checkpoint in it
	// renamed corrupt_* by the loader's fallback, and PHASE A / an empty version pool / no
	// PHASE_B marker all follow by construction (the marker lives in the checkpoint folder).
	// 5.2 (2026-07-29): the critic trunk changes CRITIC.lt, GOAL_CRITIC.lt and both VDAG*.lt
	// shapes, so 5.1's checkpoints cannot load. The folder MUST move with the architecture and
	// this line is the whole safety mechanism: the loader walks newest->oldest and RENAMES every
	// checkpoint it fails to load to corrupt_<ts>, so booting this binary against checkpoints_5.1
	// would destroy that lineage (13.87B steps) rather than merely refuse to start. Same reason
	// the 5.1 cold start got its own folder instead of trusting the loader to abort loudly.
	// checkpoints_5.1 is therefore left fully intact as the restore point for this change: revert
	// = put this line and the criticTrunk/goalCritic/advFilter blocks back, rebuild, restart.
	// NOTE the flip side: with the code staged but not deployed, any restart of a REBUILT binary
	// starts 5.2 from step 0 rather than resuming 5.1. That is loud (Total Timesteps resets, new
	// wandb run) and non-destructive, but it is not a resume.
	// 5.3 (2026-07-30): the geometric critic (4th rung) is ON from step 0. Unlike 5.2 this is
	// NOT a shape break in the existing nets — geo_sigma/geo_rew/geo_v are three ADDITIONAL
	// files, so 5.2's checkpoints would technically load. The fresh folder is deliberate anyway,
	// for two reasons. First, the mechanism is validated as a cold-start accelerant actuating a
	// permanent potential; resuming a 175M-step policy into it measures neither the cold start
	// nor a clean ablation. Second, and the reason this is a hard rule rather than a preference:
	// a resumed 5.2 would carry a V_geo initialised at random into a live advantage stream, and
	// the HJB field needs to solve before its gap term means anything (Geo/Residual is the gate).
	// checkpoints_5.2 stays fully intact (2.3 GB, ~175M steps) as the restore point: revert =
	// put this line back and set cfg.ppo.geoEnabled = false, rebuild, restart.
	// 6.0 (2026-11-01): the ball-prediction obs (g_BallPredObs; 230 -> 278 wide) is a shape break in every net's
	// first layer, so a fresh lineage from step 0 on 5.3's config, with GalactusV2 + ChronosV2 in place of Nexto
	// (below). checkpoints_5.3 stays intact (and still seeds/feeds the GCO lineage, which keeps the 5.3 obs).
	// 6.1 (2026-11-06): fresh lineage on the corrected RocketSim 0.3.5 engine (car-ball hit impulse fixed); 6.0 was trained on the old weak-hit
	// physics and stays intact as the restore point. Same obs/net as 6.0, so package_bot treats it as ball-pred.

	cfg.checkpointFolder = "checkpoints_6.1";
	cfg.metricsRunName = "6.1-rs035";

	// A smoke MUST NOT be able to masquerade as the real run in wandb. Three sandbox smokes on
	// 2026-07-25 landed in the shared project under this exact display name, indistinguishable
	// at a glance from the live lineage. Prefer WANDB_MODE=offline too; this is the backstop for
	// when that is forgotten. Lives here, after the production assignment, per the rule above.
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.metricsRunName = "SMOKE-" + cfg.metricsRunName;

	// 1M default => a save every ~6s at ~170k SPS, making the 8-deep rotation window ~50
	// SECONDS wide - which is why the 2026-07-13 GPU lockup poisoned EVERY checkpoint in
	// it. 25M = a save every ~2.5 min, window ~20 min, and far less IO. Worst-case crash
	// loss rises from ~6s to ~2.5min of training - the wrapper restart costs more anyway.
	cfg.tsPerSave = 25'000'000;
	// GGL_SMOKE: force a real checkpoint round-trip within a few CPU iterations, so the smoke
	// actually exercises SaveVersions/SaveReferences and the reference_goals persistence rather
	// than only the in-memory path. MUST live here, AFTER the production assignment above - an
	// earlier override is silently clobbered (this exact mistake cost a smoke cycle on
	// 2026-07-25, which is why the rule is written down in three places). Never on the trainer.
	if (const char* s = std::getenv("GGL_SMOKE"); s && s[0] && std::string(s) != "0")
		cfg.tsPerSave = 100'000;
	// Golden archive + boot sanity probe use LearnerConfig defaults (keep 3 best-rated
	// checkpoints outside rotation; probe loaded checkpoints rated >= 400).

	cfg.sendMetrics = true; // Send metrics
	if (const char* h = std::getenv("GGL_H2H_OPP"); h && h[0]) cfg.sendMetrics = false;
	if (const char* h = std::getenv("GGL_H2H_BOTS"); h && h[0] && std::string(h) != "0") cfg.sendMetrics = false; // offline head-to-head (docs/GCO_H2H_EVAL.md): no W&B run

	// Render/visualization mode. Off by default (this binary trains). Set GGL_RENDER=1 to instead
	// run a single-arena live viewer against an existing run: it loads the newest checkpoint in
	// cfg.checkpointFolder and hot-swaps in newer ones as the trainer writes them, so you can watch
	// the model improve in real time without disturbing the training process. GGL_RENDER_RELOAD_SECS
	// overrides the poll interval (seconds; <= 0 pins to the checkpoint loaded at startup).
	cfg.renderMode = false;
	if (const char* r = std::getenv("GGL_RENDER"); r && r[0] && std::string(r) != "0")
		cfg.renderMode = true;
	if (const char* s = std::getenv("GGL_RENDER_RELOAD_SECS"))
		cfg.renderReloadSecs = (float)std::atof(s);
	// GGL_RENDER_TEAM_SIZE=1|2|3 picks the viewer arena's mode (default 1v1). Render mode only;
	// the training fleet's split is owned by the phase curriculum, never by an env var.
	if (cfg.renderMode) {
		g_RenderTeamSize = 1;
		if (const char* t = std::getenv("GGL_RENDER_TEAM_SIZE")) {
			int n = std::atoi(t);
			if (n < 1 || n > MAX_PLAYERS_PER_TEAM)
				RG_ERR_CLOSE("GGL_RENDER_TEAM_SIZE must be 1.." << MAX_PLAYERS_PER_TEAM << ", got \"" << t << "\"");
			g_RenderTeamSize = n;
		}
		RG_LOG("Render mode: " << g_RenderTeamSize << "v" << g_RenderTeamSize << " arena");

#ifdef GGL_VIZ_RLBOT
		// Let the viewer hand the other team to a real RLBot bot playing in OUR arena, so
		// pause/rewind/editing keep working against it. Built only with
		// -DGGL_VIZ_RLBOT=ON; the trainer links none of this.
		{
			// Relative to the build dir the viewer runs from (build-viz/), which is where
			// the rest of this file's relative paths are anchored too.
			static const std::string botRoot = std::filesystem::absolute("../rlbot-run").string();
			static GGL::VizRLBotServer rlbotServer;

			cfg.vizBotFinder = []() { return GGL::VizRLBotServer::FindBotConfigs(botRoot); };

			cfg.externalControlSource = [](
				const std::string& spec, Team team, const RLGC::GameState& state,
				const std::vector<int>& indices, std::vector<RLGC::Action>& out,
				std::vector<uint8_t>& outValid,
				LearnerConfig::ExternalControlStatus& status) -> bool {

				const std::string prefix = "rlbot:";
				std::string wantConfig;
				if (spec.rfind(prefix, 0) == 0)
					wantConfig = botRoot + "/" + spec.substr(prefix.size());

				// What is actually running, so a change of bot, side, or car count
				// relaunches, and deselecting shuts the bot down rather than leaving it
				// holding a car nobody is watching.
				static std::string liveConfig;
				static Team liveTeam = Team::ORANGE;
				static size_t liveCars = 0;

				if (wantConfig.empty()) {
					if (!liveConfig.empty()) {
						rlbotServer.StopBot();
						liveConfig.clear();
					}
					return false;
				}

				if (wantConfig != liveConfig || team != liveTeam || indices.size() != liveCars) {
					if (rlbotServer.Listen(GGL::VizRLBotServer::DEFAULT_PORT)
						&& rlbotServer.LaunchBot(wantConfig, team, (int)indices.size())) {
						liveConfig = wantConfig;
						liveTeam = team;
						liveCars = indices.size();
					} else {
						status.error = rlbotServer.LastError();
						liveConfig.clear();
						return false;
					}
				}

				rlbotServer.Poll(state, indices);
				status.running = rlbotServer.BotRunning();
				status.connected = rlbotServer.Connected();
				status.name = rlbotServer.BotName();
				const bool got = rlbotServer.GetControls(out, outValid);
				status.controlling = got;
				return got;
			};
		}
#endif
	}
	// PSD (Basin-Racing) was REMOVED 2026-07-25. It had been disabled by a pre-registered
	// verdict since 2026-07-13 and had drifted architecturally incompatible with the live net
	// (Ladder wire columns, the arena pool, the critic family). Its two genuinely useful
	// signals - effective rank and dead-unit fraction - were PROMOTED to unconditional
	// telemetry instead of deleted (Plasticity/* panels): the residual cold start was
	// justified by effective-rank decay, so the project needs to keep measuring it.
	// History: git log -- GigaLearnCPP/src/private/GigaLearnCPP/PSD

	// ===== QD LEAGUE: REMOVED WHOLESALE 2026-07-25 =====
	// The MAP-Elites opponent archive is gone. It did not do the job it existed for, and the
	// only thing about it that was ever measured was its cost (docs/LEAGUE_RECON.md: 63 defect
	// claims, 59 survived adversarial verification).
	//   * It COLLAPSED on every lineage that learned: 17o01ku8 94 members -> 3 (coverage 0.426
	//     -> 0.005), bfl8mbw4 3 members in 93.9% of blocks, tpgyf8de 129 -> 11. Not via the
	//     documented competenceFloor cull - that code is UNREACHABLE, because Cull() protects
	//     every cell elite and dedup guarantees one elite per cell. The real engine was
	//     DedupCells at each quantile rebin.
	//   * What it actually served were noisy copies of the UNTRAINED BIRTH NETWORK. All members
	//     were lineage 0 (both reseeds rejected: TryInsert needs strictly better fitness, and a
	//     fresh snapshot scores ~0 against itself while 31 incumbents sat at exactly 0), measuring
	//     0.039-0.064 relative-L2 from policy_versions/0 and 0.73-0.78 from the current main.
	//   * Cost: ~3.6% of wall clock in the evolve barrier, a serving tax, and 2.7 GB rewritten
	//     every save into an index-keyed store that was already desynced (141 .pt files for a
	//     121-member archive).
	// Replaced by: archived past selves (trainAgainstOldVersions above) + Nexto for training
	// diversity, and the permanent reference set for honest measurement. History:
	// git log -- GigaLearnCPP/src/private/GigaLearnCPP/League ; tag pre-league-strip-20260725

	// ===== STEERING: REMOVED WHOLESALE 2026-07-25 =====
	// The activation-steering research programme is finished. Its actuation went inert when the
	// optimism work superseded it, and the remainder - possession-outcome labeling, the frontier
	// reset pool, FrontierDrillState, the practice/control arena split, the census and the
	// learning-progress miner - is removed here because it CONTRADICTS the constraint set of
	// research/reports/COMPOSITION_CRITIC.md, which the trainer now implements:
	//   C1 (homogeneity)      all environment instances identical; no dedicated drill/reset
	//                         instances. The practice/control split violated this.
	//   C2 (no env design)    no banked reset states, no success-state memories that define the
	//                         objective retrospectively. FrontierPool was exactly that, and the
	//                         paper's section 4.1 criticises the design by name.
	// Keeping it would mean any future deployment measured "architecture PLUS an environment-side
	// drill curriculum" - confounding the paper's central claim. Section 6.1 already reports the
	// spawn curriculum separately as a skyline that violates C2, for the same reason.
	//
	// The reset mix below is NOT a curriculum: it is fixed, identical in every arena, and does
	// not adapt. That is what C1 asks for.
	//
	// The lessons survive in research/reports/ (STEERING.md, STEERED_PRACTICE.md, FEAR_MINE.md,
	// KNOWING_DOING.md) and the code is one `git log -- <path>` away from tag
	// pre-strip-20260725. Two of them still bind and are cited from this file: the CLIPPING
	// RATCHET (a push large enough to move the IS ratio outside the clip window makes PPO keep
	// positive-advantage gradients and discard negative ones) and CRITIC ALIASING at episode
	// boundaries (AttemptResolutionCondition, two Elo collapses - removed with the rest).

	// ===== OPTIMISM: the composition critic (research/reports/COMPOSITION_CRITIC.md) =====
	// The live stack is exactly the paper's: V_real (the critic) -> V_exp (return-level
	// expectile, measurement) -> twin composition critics V-dagger, actuated by ONE potential
	// term, Phi = +H with H = relu(min(V1,V2) - V_real). See PPOLearnerConfig::vdagEnabled /
	// vdagTau / vdagSeekBeta - the mechanism lives with the headroom critic, not here.
	//
	// REMOVED 2026-07-25 to conform to the paper: RND novelty, the quasimetric map, the
	// goal/concede banks, V_metric, gap_PK, the closure drive Phi = -(gap_KD + gap_PK), the
	// 5-column policy-head wire (policy input returns to trunk width), and the
	// impossible-control falsification family that scored gap_PK. The paper's section 4.5
	// measured the closure sign as CATASTROPHIC on a peaked field (touch 0.014/0.027 vs 0.244
	// for plain PPO), and section 6.4 rejects the quantile variant; section 5 states plainly that
	// the policy never consumes H, which is what retires the wire.
	// History: git log -- docs/LADDER.md docs/EMERGENCE.md
	if (!cfg.renderMode) {
		// V_exp: trained every iteration on the critic's own extrinsic targets through a
		// DETACHED trunk read. Publishes Gap/* - nothing injects from it.
		cfg.gapSensor.enabled = true;

		// EXTERNAL OPPONENT: NEXTO (2026-07-20, user-directed "play better bots
		// to force the aerials"). On serveFrac of iterations the whole fleet's
		// non-self team is Nexto (frozen public SSL-level RLGym bot, tick_skip 8
		// like this run; adapter + full rationale in NextoOpponent.h). Two jobs:
		// (1) exposure - contesting an opponent that lives in the air puts the
		// high-ball states our self-play never produces into the buffer; (2) the
		// Nexto/Goals For/Against panels are a FIXED external yardstick immune to
		// the pool inflation measured in H2_TRUNCATION.md. Rows excluded from
		// training like all opponent sources; eval paths untouched (Rating
		// semantics unchanged). No automatic guard (the latch was removed
		// 2026-07-25) - watch the Nexto panels. Expect to LOSE heavily at first -
		// the goal-diff SLOPE is the signal, not the level. Revert = false.
		// 6.0 (2026-11-01, user-directed): GalactusV2 + ChronosV2 from the RLBot v5 botpack joined the pool - stronger
		// bots (the 5.3/GCO lineage was beating Nexto ~10:1), GigaLearn nets loaded verbatim (GGLBotOpponent.h).
		// 2026-11-05 (user-directed): Nexto is back in the main 6.0 pool as the third bot (it plays the air constantly
		// and is a fixed yardstick). The 15% share is split between the three by a uniform pick per serve iteration
		// (5% each; total unchanged). Weights: rlbot-run/galactus_v2 and rlbot-run/chronos_v2, from each repo's
		// rlbot/ folder, and rlbot-run/nexto. The 5.3-lineage GCO (--gco-5.3) serves Nexto only; --gco (6.1) serves all four.
		// All are optional: a missing model file only drops that bot (logged).
		struct { ExternalBotKind kind; const char* path; } externalBots[] = {
			{ ExternalBotKind::GALACTUS_V2, "../rlbot-run/galactus_v2" },
			{ ExternalBotKind::CHRONOS_V2, "../rlbot-run/chronos_v2" },
			// 2026-11-14 (user-directed): Dice (V1XT1/Dice-BotPackV5), a 1v1/2v2 GigaLearn bot. It serves only the 1v1 and 2v2 arenas;
			// 3v3 arenas play as self-play on its iterations. The 15% serve share is now split four ways (3.75% each, was 5%).
			// Revert: delete this line.
			{ ExternalBotKind::DICE, "../rlbot-run/dice" },
			{ ExternalBotKind::NEXTO, "../rlbot-run/nexto/nexto-model.pt" },
		};
		for (auto& bot : externalBots) {
			if (gcoLegacyArg && bot.kind != ExternalBotKind::NEXTO) // the 5.3 GCO lineage's obs can't feed the 6.0 bots
				continue;
			std::filesystem::path file = bot.kind == ExternalBotKind::NEXTO ? std::filesystem::path(bot.path)
				: std::filesystem::path(bot.path) / "POLICY.lt";
			if (std::filesystem::exists(file))
				cfg.externalOpponent.bots.push_back({ bot.kind, bot.path,
					// 2026-11-15: Nexto stopped serving training. 2026-11-17 (user-directed): it serves again ("still useful"),
					// so the serve share is split four ways (5% each at serveFrac 0.20). Revert: `bot.kind != ExternalBotKind::NEXTO`.
					true });
			else
				RG_LOG("WARNING: external opponent " << file << " not found, playing without it");
		}
		// 2026-11-15 (user-directed): 0.15 -> 0.20, split four ways (5% each, was 3.75%). Revert: set back to 0.15f.
		cfg.externalOpponent.serveFrac = 0.20f;
		// GGL_SMOKE: serve on most iterations so a short smoke exercises the
		// adapter (obs port + action map + goal telemetry) deterministically.
		// Lives HERE, after the production assignment - the smoke block up top
		// runs first and would be clobbered. Never set on the trainer.
		if (const char* s2 = std::getenv("GGL_SMOKE"); s2 && s2[0] && std::string(s2) != "0")
			cfg.externalOpponent.serveFrac = 0.75f;

		// GAUNTLET (2026-11-05, user-directed; checklist item 8): our policy's fixed-seed deterministic kickoff games against
		// each of those bots, a trend line that does not move with the training. About 15 s every 50 iterations.
		cfg.gauntlet.enabled = true;
		cfg.gauntlet.everyIterations = 50;
		cfg.gauntlet.gamesPerBot = 96;
		cfg.gauntlet.maxGameTime = 60.f;
		cfg.gauntlet.envCreateFn = [](int) { return MakeEnv(1, false); };
		// 2026-11-16 (user-directed): 2v2 and 3v3 beside 1v1, gamesPerBot each (Dice skips 3v3: its team limit is 2)
		cfg.gauntlet.extraTeamSizes = { 2, 3 };
		cfg.gauntlet.teamEnvCreateFn = [](int teamSize) { return [teamSize](int) { return MakeEnv(teamSize, false); }; };
		// GGL_SMOKE: tiny and frequent, so a short smoke exercises the whole path
		if (const char* s3 = std::getenv("GGL_SMOKE"); s3 && s3[0] && std::string(s3) != "0") {
			cfg.gauntlet.everyIterations = 3;
			cfg.gauntlet.gamesPerBot = 8;
			cfg.gauntlet.maxGameTime = 20.f;
		}
	} else {
		// Render must build the SAME architecture as the trainer or it loads the wrong
		// shapes (the ba4f33a bug). With the wire gone the policy head is plain trunk
		// width again, so this is now only about gapSensor's own head; it stays inert
		// in render because Learn() never runs there.
		cfg.gapSensor.enabled = true; // arch parity only; Learn() never runs in render
	}

	// ===== EXPLOITER STACK (ported from RLGymBot_v3; docs/EXPLOITERS.md) =====
	// After every main-run setting above, so an exploiter run's scalings (entropy, minibatch, compute share) are
	// relative to main's live values.
	// --gco: the GCO lineage's folder before the exploiter settings, which take the exploiter source from it. Its
	// exploiters folder is the original exploiters/ (the 5.3 lineage's); main 6.0 has its own.
	std::filesystem::path mainCheckpointFolder = cfg.checkpointFolder;
	if (gcoArg) {
		cfg.checkpointFolder = !gcoForkArm.empty() ? std::filesystem::path("checkpoints_gco_fork_" + gcoForkArm) : gcoFresh4k2Arg ? std::filesystem::path("checkpoints_gco_fresh4k2") : gcoFresh4c2Arg ? std::filesystem::path("checkpoints_gco_fresh4c2") : gcoFresh4cArg ? std::filesystem::path(GCO_FRESH4C_CHECKPOINT_FOLDER) : gcoFresh4Arg ? std::filesystem::path(GCO_FRESH4_CHECKPOINT_FOLDER) : gcoFresh3Arg ? GCO_FRESH3_CHECKPOINT_FOLDER : gcoFresh2Arg ? GCO_FRESH2_CHECKPOINT_FOLDER : gcoFreshArg ? GCO_FRESH_CHECKPOINT_FOLDER : (g_GCOLegacy ? GCO_LEGACY_CHECKPOINT_FOLDER : GCO_CHECKPOINT_FOLDER);
		mainCheckpointFolder = g_GCOLegacy ? GCO_LEGACY_SOURCE_FOLDER : GCO_SOURCE_FOLDER;
	}
	if (pulsar3Arg)
		ConfigurePulsar3(cfg);
	if (const char* e = std::getenv("GGL_P2GPU"); pulsar3Arg && e && e[0] && std::string(e) != "0")
		ConfigureP2GPU(cfg);
	ConfigureExploiterSettings(cfg);
	// before anything reads the checkpoint folder (the team-phase marker below)
	if (pulsar3Arg && P2GPUTrain() && !cfg.renderMode) {
		ConfigureP2GPUTrain(cfg);
		int serving = 0;
		for (auto& b : cfg.externalOpponent.bots)
			serving += b.trainServe;
		if (serving != 4) {
			std::cout << "[CONFIG] GGL_P2GPU=train needs 4 serving bots, found " << serving << ". Not starting.\n";
			return 1;
		}
		RG_LOG("P2GPU CPU comparison run: folder " << cfg.checkpointFolder << ", wandb " << cfg.metricsRunName);
	}

	std::filesystem::path exploitersRoot = cfg.exploiterPool.exploitersFolder;
	int numSlots = (int)cfg.exploiter.slotRoles.size();
	if (exploiterSlot < 0 || exploiterSlot >= numSlots) {
		std::cout << "[EXPLOITER] There's no slot " << exploiterSlot << " (slots are 0 to " << numSlots - 1 << "). Not starting.\n";
		return 1;
	}
	// An external-target exploiter has its own role and its own ACTIVE file, so it never resumes a main/league run
	const bool externalExploiter = !exploiterTargetArg.empty();
	const std::string exploiterRole = externalExploiter ? "external" : cfg.exploiter.slotRoles[exploiterSlot];
	const std::string exploiterActiveFile = externalExploiter ? "ACTIVE_" + exploiterTargetArg + ".txt" : ActiveFileName(exploiterSlot);
	if (externalExploiter && !ExternalTargetKind(exploiterTargetArg, nullptr)) {
		std::cout << "[EXPLOITER] Unknown --exploiter-target \"" << exploiterTargetArg << "\" (galactus, chronos, dice, nexto). Not starting.\n";
		return 1;
	}
	if (finishExploiter || discardExploiter)
		return FinishExploiterCommand(exploitersRoot, exploiterNameArg, discardExploiter, cfg.exploiterPool.admitMinWinRate,
			exploiterActiveFile);
	if (exploiterRunArg && cfg.renderMode) {
		std::cout << "[CONFIG] Exploiter options can't be combined with GGL_RENDER. Not starting.\n";
		return 1;
	}
	if (cfg.renderMode || noExploiterPool)
		cfg.exploiterPool.enabled = false;
	if (noExploiterPool && !exploiterRunArg)
		RG_LOG("--no-exploiter-pool: no imported exploiters (old versions keep their full share)");

	ExploiterRun exploiterRun;
	if (exploiterRunArg) {
		if (!ExploiterFiles::ReadControl(exploitersRoot, cfg.exploiterPool.trainShare).runExploiters) {
			std::cout << "[EXPLOITER] \"runExploiters\" is false in " << (exploitersRoot / "CONTROL.json")
				<< ". Set it to true to run exploiters. Not starting.\n";
			return 1;
		}
		if (!ResolveExploiterRun(exploitersRoot, cfg.exploiter.sourceCheckpointFolder, exploiterSnapshotArg,
			exploiterNameArg, newExploiter, externalExploiter ? exploiterTargetArg : exploiterRole, exploiterActiveFile, exploiterRun))
			return 1;
		if (!LockExploiterFolder(exploiterRun.folder)) {
			std::cout << "[EXPLOITER] " << exploiterRun.name << " is already running (" << (exploiterRun.folder / "RUN.lock")
				<< " is locked). Stop that one first, or use --new-exploiter to start a separate one.\n";
			return 1;
		}
		g_ExploiterMode = true;
		g_ExploiterExternal = externalExploiter;
		cfg.exploiter.externalTarget = exploiterTargetArg;
		ConfigureExploiter(cfg, exploiterRun.snapshot, exploiterRun.name, exploiterRole);
		if (exploiterStepsArg > 0)
			cfg.exploiter.maxTimesteps = exploiterStepsArg;
		if (exploiterRole == "league")
			cfg.exploiter.leaguePool = ListLeaguePool(exploitersRoot, cfg.exploiter.sourceCheckpointFolder,
				cfg.exploiter.leagueMaxMain, cfg.exploiter.leagueMaxExploiters);
		if (!exploiterRun.resuming) {
			WriteRunInfo(exploiterRun.folder, exploiterRole, exploiterSlot, exploiterRun.snapshot);
			// External role: always starts from the latest main weights, never from an older exploiter
			for (auto& [name, checkpoint] : ListRestartCandidates(exploitersRoot, exploiterRole,
				externalExploiter ? 0 : cfg.exploiter.restartMaxCandidates)) {
				cfg.exploiter.restartCandidateNames.push_back(name);
				cfg.exploiter.restartCandidates.push_back(checkpoint);
			}
		}
		if (runTogether) {
			cfg.numGames = RS_MAX(1, (int)(cfg.numGames * cfg.exploiter.togetherGamesScale
				* (1 - cfg.exploiter.mainComputeShare) / (externalExploiter ? 1 : numSlots)));
			// One exploiter beside main (50/50): twice a slot's arenas, so a larger VRAM cap than the two-slot split's 0.16
			cfg.cudaMemoryFraction = externalExploiter ? 0.28f : cfg.exploiter.slotVramFraction; // + the goal critic
		}
	} else if (runTogether && !cfg.renderMode) {
		cfg.numGames = RS_MAX(1, (int)(cfg.numGames * cfg.exploiter.togetherGamesScale * cfg.exploiter.mainComputeShare));
		cfg.cudaMemoryFraction = cfg.exploiter.mainVramFraction;
		// The learn-pass activation peak scales with miniBatchSize; PPOLearner scales every minibatch loss by
		// batchSizeRatio, so the accumulated gradient (and so training) is the same - only memory and speed change
		cfg.ppo.miniBatchSize /= 2; // Must still divide batchSize (200k / 12.5k)
		RG_LOG("Together: main miniBatchSize " << cfg.ppo.miniBatchSize << " (halved to fit beside the exploiter slots)");
	}
	if (gcoArg && !exploiterRunArg && !cfg.renderMode) {
		if (gcoFreshArg) {
			// A TRUE fresh start: no seeding, the network is randomly initialised, its own folder
			g_GCOFresh = true;
			g_GCOFresh2 = gcoFresh2Arg;
			g_GCOFresh3 = gcoFresh3Arg;
			g_GCOForkKick = (gcoForkArm == "kick" || gcoForkArm == "kickopp" || gcoForkArm == "nexchronkick" || gcoForkArm == "kick2" || (gcoForkArm.rfind("ts2", 0) == 0 && std::filesystem::exists(cfg.checkpointFolder / "KICK_MIX"))); // kickopp = arms 2 and 3 combined (docs/GCO_POSTWALL_FORKS.md section 9)
			g_GCOMode = true;
			if (!gcoForkArm.empty()) ConfigureGCOFork(cfg, gcoForkArm); else if (gcoFresh3Arg) { ConfigureGCOFresh3(cfg); if (gcoFresh4Arg) cfg.metricsRunName = gcoFresh4k2Arg ? "gco-fresh4k2" : gcoFresh4c2Arg ? "gco-fresh4c2" : gcoFresh4cArg ? "gco-fresh4c" : "gco-fresh4"; if (gcoFresh4c2Arg || gcoFresh4k2Arg) cfg.randomSeed = 456; } else if (gcoFresh2Arg) ConfigureGCOFresh2(cfg); else ConfigureGCOFresh(cfg);
		} else {
			if (!SeedGCORun(cfg.checkpointFolder, mainCheckpointFolder, gcoFromArg))
				return 1;
			g_GCOMode = true;
			ConfigureGCO(cfg);
		}
	}
	RG_LOG("Compute: " << (runTogether ? "sharing the machine with the exploiter slots" : "alone") << ", numGames "
		<< cfg.numGames);
	if (g_ExploiterMode) {
		std::cout << "\n======================== EXPLOITER RUN ========================\n"
			<< "  Exploiter : " << exploiterRun.name << (exploiterRun.resuming
				? " (resuming at " + std::to_string(exploiterRun.resumeTimesteps) + " steps)" : std::string(" (new)")) << "\n"
			<< "  Slot      : " << exploiterSlot << " (" << exploiterRole << " exploiter)\n"
			<< "  Snapshot  : " << exploiterRun.snapshotSource << "\n"
			<< "  Opponent  : " << (exploiterRole == "external" ? "external bot " + exploiterTargetArg + ", every iteration (nothing else)"
				: exploiterRole == "league"
				? "the snapshot + " + std::to_string(cfg.exploiter.leaguePool.size()) + " league checkpoints, by loss rate"
				: std::string("the frozen snapshot")) << "\n"
			<< (exploiterRun.resuming ? "" : "  Start     : " + (cfg.exploiter.restartCandidates.empty()
				? std::string("the main snapshot (no unused " + exploiterRole + " exploiters to restart from)")
				: std::to_string(cfg.exploiter.restartCandidates.size()) + " older " + exploiterRole
					+ " exploiter(s) get evaluated first (adaptive restart)") + "\n")
			<< "  Ends at   : " << cfg.exploiter.maxTimesteps << " steps, or earlier at a "
			<< (int)std::lround(cfg.exploiter.earlyStopWinRate * 100) << "% deterministic win rate (mean over 1v1/2v2/3v3)\n"
			<< "  Stop      : tools/run_exploiter.sh --slot " << exploiterSlot << " --stop, or \"runExploiters\": false in "
			<< (exploitersRoot / "CONTROL.json").string() << "\n"
			<< "================================================================\n\n";
	}

	// Team-mode arena split, decided by the lineage-scoped phase marker (see the
	// PHASE_B_RATING_TRIGGER comment). Must be set before the Learner is built -
	// EnvCreateFunc reads these. Exploiter runs always play the PHASE B fleet: they are
	// judged across 1v1/2v2/3v3, and their checkpoint folder never carries the marker.
	//
	// RESTORED 2026-07-26. This block was deleted as collateral in 0fac55f ("Remove steering
	// wholesale"): it sat between the g_NumPracticeArenas and g_FrontierPool steering blocks
	// that commit was legitimately removing. The marker's WRITE side (the iteration callback
	// below) survived, the READ side did not, so g_PhaseB was pinned false and the trigger
	// re-fired forever - the trainer wrote the marker, exited 99, relaunched into PHASE A,
	// and repeated every ~6 minutes for 70M+ steps (five loops in one log, ts 3.695B-3.768B).
	// If the marker read ever disappears again the symptom is that exact restart loop.
	g_PhaseB = g_ExploiterMode || g_GCOMode || std::filesystem::exists(cfg.checkpointFolder / PHASE_B_MARKER);
	TEAM_SPIRIT = g_PhaseB ? 0.6f : 0.3f; // 5.0 spirit schedule (see the declaration)
	if (g_PhaseB && !g_ExploiterMode && !g_GCOMode) {
		// The marker reads "engaged at ts N, Rating/1v1 R": N is where the policy-LR ramp starts.
		std::ifstream markerIn(cfg.checkpointFolder / PHASE_B_MARKER);
		std::string markerText((std::istreambuf_iterator<char>(markerIn)), std::istreambuf_iterator<char>());
		auto at = markerText.find("ts ");
		if (at != std::string::npos)
			g_PhaseBEngageTs = std::atoll(markerText.c_str() + at + 3);
		if (g_PhaseBEngageTs < 0)
			RG_LOG("PHASE B policy-LR ramp: could not read the engage timestep from the marker; the ramp is OFF");
	}
	g_NumGames = cfg.numGames;
	// GCO's own split (GCO_FRAC_*), rounded to the nearest arena (1024 games -> 342 / 341 / 341)
	const bool gcoFleet = g_GCOMode || g_ExploiterExternal;
	// 2026-11-16 (user-directed): the external-bot exploiter trains 20/40/40 (1v1/2v2/3v3), not GCO's 1/3 each: Galactus exploiter evals
	// showed 1v1 climbing (0.39 -> 0.77) while 2v2 fell (0.34 -> 0.13) and 3v3 collapsed (0.28 -> 0.04), and the finish rule averages all modes.
	const float frac2v2 = g_GCOFresh ? 0.f : (g_ExploiterExternal ? 0.4f : (gcoFleet ? GCO_FRAC_2V2 : PHASE_B_FRAC_2V2));
	const float frac3v3 = g_GCOFresh ? 0.f : (g_ExploiterExternal ? 0.4f : (gcoFleet ? GCO_FRAC_3V3 : PHASE_B_FRAC_3V3));
	auto fnArenas = [&](int n, float frac) { return gcoFleet ? (int)std::lround(n * frac) : (int)(n * frac); };
	// Uneven arenas come off the top; 1v1 / 2v2 / 3v3 split what is left by their usual fractions
	g_NumArenasUneven = 0;
	if (g_PhaseB && pulsar3Arg && !g_ExploiterMode && !g_GCOMode && std::filesystem::exists(cfg.checkpointFolder / UNEVEN_MARKER)) {
		std::ifstream unevenIn(cfg.checkpointFolder / UNEVEN_MARKER);
		float share = UNEVEN_DEFAULT_FRAC;
		std::string word;
		if (unevenIn >> word) {
			char* end = nullptr;
			share = std::strtof(word.c_str(), &end);
			if (end == word.c_str() || *end != 0 || !(share >= 0.f && share <= 0.5f)) {
				std::cout << "[CONFIG] " << UNEVEN_MARKER << " must hold a share between 0 and 0.5, found \"" << word << "\". Not starting.\n";
				return 1;
			}
		}
		g_NumArenasUneven = UnevenArenaCount(cfg.numGames, share);
		cfg.externalOpponent.serveUnevenTeams = true; // (2026-11-26, user-directed) bots play the uneven arenas too (Dice: only 2v1, its limit is 2 a side)
	}
	const int symmetricGames = cfg.numGames - g_NumArenasUneven;
	g_NumArenas2v2 = g_PhaseB ? fnArenas(symmetricGames, frac2v2) : 0;
	g_NumArenas3v3 = g_PhaseB ? fnArenas(symmetricGames, frac3v3) : 0;
	RG_LOG("Team curriculum: PHASE " << (g_PhaseB ? "B" : "A") << " - "
		<< (symmetricGames - g_NumArenas2v2 - g_NumArenas3v3) << " 1v1 / "
		<< g_NumArenas2v2 << " 2v2 / " << g_NumArenas3v3 << " 3v3 arenas");
	if (g_NumArenasUneven > 0)
		RG_LOG("Uneven arenas: " << g_NumArenasUneven << " (2v1 / 3v1 / 3v2, " << g_NumArenasUneven / UNEVEN_SHAPES
			<< " of each with the bigger team on each colour); external bots serve them (Dice: 2v1 only)");

	// Skill tracker eval mix: same fractions over its own small fleet, team arenas trailing,
	// at least one arena per team mode in PHASE B (16 arenas -> 11 1v1 / 3 2v2 / 2 3v3).
	// This is what puts Rating/2v2 / Rating/3v3 on wandb once the phase flips; with few
	// arenas per team mode those Elos move slower per eval than Rating/1v1 - expect them to
	// take some evals to leave their initial value. Without the envCreateFn assignment
	// SkillEnvCreateFunc is orphaned and the tracker clones the TRAINING create-func over its
	// low indices, i.e. an all-1v1 eval fleet - the bug this function exists to prevent.
	g_SkillNumArenas = cfg.skillTracker.numArenas;
	// (GCO: 32 arenas -> 10 / 11 / 11)
	g_SkillArenas2v2 = (g_PhaseB && !g_GCOFresh) ? RS_MAX(1, fnArenas(g_SkillNumArenas, frac2v2)) : 0;
	g_SkillArenas3v3 = (g_PhaseB && !g_GCOFresh) ? RS_MAX(1, fnArenas(g_SkillNumArenas, frac3v3)) : 0;
	cfg.skillTracker.envCreateFn = SkillEnvCreateFunc;
	// UNEVEN RATINGS (2026-11-27, user-directed): with uneven training arenas, the rating matches also play each uneven shape, twice
	// (so each side size gets both colours), reported as Rating/1v2, Rating/1v3 and Rating/2v3 against the same old versions.
	cfg.skillTracker.extraRatingArenas = g_NumArenasUneven > 0 ? 2 * UNEVEN_SHAPES : 0;
	if (cfg.skillTracker.enabled)
		RG_LOG("Skill tracker eval fleet: "
			<< (g_SkillNumArenas - g_SkillArenas2v2 - g_SkillArenas3v3) << " 1v1 / "
			<< g_SkillArenas2v2 << " 2v2 / " << g_SkillArenas3v3 << " 3v3 arenas"
			<< (cfg.skillTracker.extraRatingArenas ? ", plus " + std::to_string(cfg.skillTracker.extraRatingArenas) + " uneven rating arenas" : std::string()));

	// GGL_CONFIG_DUMP=1 (tools/gco_health/launch_arm.py): print the effective arm configuration and exit BEFORE the Learner (and so the GPU) is touched. A launch-time check that an arm name
	// parses and wires the levers the ledger entry says it does (served bots, serve share, old versions, kickoff mix, folder).
	if (const char* cd = std::getenv("GGL_CONFIG_DUMP"); cd && cd[0] && std::string(cd) != "0") {
		std::cout << "CONFIG_DUMP {\"folder\":\"" << cfg.checkpointFolder.string() << "\",\"run\":\"" << cfg.metricsRunName << "\",\"serve_frac\":" << cfg.externalOpponent.serveFrac
			<< ",\"old_versions\":" << (cfg.trainAgainstOldVersions ? 1 : 0) << ",\"old_chance\":" << cfg.trainAgainstOldChance << ",\"kick_mix\":" << (g_GCOForkKick ? 1 : 0)
			<< ",\"seed\":" << cfg.randomSeed << ",\"num_games\":" << cfg.numGames << ",\"bots\":[";
		bool first = true;
		for (auto& b : cfg.externalOpponent.bots) {
			std::string n = std::filesystem::path(b.path).parent_path().filename().string();
			if (b.kind == ExternalBotKind::NEXTO) n = "nexto"; else if (b.kind == ExternalBotKind::GALACTUS_V2) n = "galactus"; else if (b.kind == ExternalBotKind::CHRONOS_V2) n = "chronos"; else if (b.kind == ExternalBotKind::DICE) n = "dice"; else if (b.kind == ExternalBotKind::PULSAR2) n = "pulsar2"; else if (b.kind == ExternalBotKind::RIPPLE) n = "ripple"; else if (b.kind == ExternalBotKind::FURY) n = "fury"; else if (b.kind == ExternalBotKind::MEGABYTE) n = "megabyte";
			std::cout << (first ? "" : ",") << "{\"name\":\"" << n << "\",\"serve\":" << (b.trainServe ? 1 : 0) << "}"; first = false;
		}
		std::cout << "]}" << std::endl;
		return 0;
	}

	// Make the learner with the environment creation function and the config we just made
	Learner* learner = new Learner(EnvCreateFunc, cfg, StepCallback);
	// Only now that the run has started: a start that failed never becomes the run later launches try to resume
	if (g_ExploiterMode)
		MarkExploiterActive(exploitersRoot, exploiterRun.name, exploiterActiveFile);

	// The automatic PHASE A -> PHASE B flip. Runs at the tail of every iteration; ratings
	// only appear in the report on iterations where the skill tracker actually evaluated,
	// so the streak counts consecutive EVALS, not iterations. On trigger: marker -> save ->
	// exit(99) -> wrapper relaunches this same binary, which now boots into PHASE B on the
	// checkpoint just saved. Render mode never sets the callback (no ratings there anyway).
	if (!cfg.renderMode && !g_ExploiterMode) {
		learner->iterationCallback = [](Learner* learner, Report& report) {
			report["Curriculum/Team Phase"] = g_PhaseB ? 1.0f : 0.0f;
			report["Curriculum/Phase B Streak"] = (float)g_PhaseBStreak;
			if (g_PhaseB && g_PhaseBEngageTs >= 0) {
				float scale = GGL::PolicyLRRampScale((int64_t)learner->totalTimesteps, g_PhaseBEngageTs, PHASE_B_LR_STEP_TIMESTEPS);
				if (scale != g_PhaseBLRScale) {
					RG_LOG("PHASE B policy-LR ramp: scale " << g_PhaseBLRScale << " -> " << scale << " at ts " << learner->totalTimesteps);
					learner->SetPolicyLRScale(scale);
					g_PhaseBLRScale = scale;
				}
				report["Curriculum/Policy LR Scale"] = g_PhaseBLRScale;
			}
			if (g_PhaseB || !report.Has("Rating/1v1"))
				return;
			float rating = (float)report["Rating/1v1"];
			g_PhaseBStreak = (rating >= PHASE_B_RATING_TRIGGER) ? g_PhaseBStreak + 1 : 0;
			if (g_PhaseBStreak < PHASE_B_TRIGGER_STREAK)
				return;

			auto markerPath = learner->config.checkpointFolder / PHASE_B_MARKER;
			std::filesystem::create_directories(learner->config.checkpointFolder);
			std::ofstream(markerPath) << "engaged at ts " << learner->totalTimesteps
				<< ", Rating/1v1 " << rating << "\n";
			RG_LOG("=============================================================");
			RG_LOG("TEAM CURRICULUM: PHASE B ENGAGED - Rating/1v1 held >= "
				<< PHASE_B_RATING_TRIGGER << " for " << PHASE_B_TRIGGER_STREAK
				<< " consecutive evals (now " << rating << ", ts " << learner->totalTimesteps << ")");
			RG_LOG("Wrote " << markerPath << "; saving and exiting " << PHASE_B_RESTART_EXIT_CODE
				<< " for the wrapper to relaunch into the 2v2/3v3 mix");
			RG_LOG("=============================================================");
			learner->RequestSaveAndExit(PHASE_B_RESTART_EXIT_CODE);
		};
	}

	// PHASE B policy-LR ramp: apply the scale for the checkpoint's timestep before the first iteration (after a restart or a resume).
	if (!cfg.renderMode && g_PhaseB && g_PhaseBEngageTs >= 0) {
		g_PhaseBLRScale = GGL::PolicyLRRampScale((int64_t)learner->totalTimesteps, g_PhaseBEngageTs, PHASE_B_LR_STEP_TIMESTEPS);
		RG_LOG("PHASE B policy-LR ramp: engaged at ts " << g_PhaseBEngageTs << ", now ts " << learner->totalTimesteps << ", policy LR scale " << g_PhaseBLRScale);
		learner->SetPolicyLRScale(g_PhaseBLRScale);
	}

	// Start learning!
	learner->Start();

	return EXIT_SUCCESS;
}
