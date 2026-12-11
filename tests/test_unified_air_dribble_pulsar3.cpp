#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/UnifiedAirDribbleReward.h>

#include <cmath>
#include <cstdio>
#include <filesystem>

using namespace RLGC;

// UnifiedAirDribbleReward at Pulsar3's step rate (tickSkip 4 = 30 Hz) before it joins BuildRewardsPulsar3 at weight 4
// (docs/reward_scenarios/UnifiedAirDribble_2026-12-08.md). A scripted carry: every step the ball is placed on a straight line at the
// chosen velocity with car 0 200 uu below it (roof side, no physical contact) and a touch is stamped, so each step is a roof-side
// touch with exact geometry. gs.ballPred is a ballistic stand-in path (RewardTestUtil::BallPath). Values are RAW (weight 1).

namespace {
	void InitP3() {
		static bool done = false;
		if (done) return;
		for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
			if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path, true); break; }
		done = true;
	}

	struct Carry {
		Arena* arena;
		std::vector<Car*> cars;
		UnifiedAirDribbleReward rew;
		GameState gs, prevGs;
		std::vector<BallState> path;
		int tickSkip;
		bool usePred = true;
		Vec ballPos;

		bool wheels = false; // car upside down under the ball: the ball is on the wheel side (flip-reset pose)
		bool touch = true;   // false: a step with no touch stamped (warm-up, so the ball already moves before the first touch)

		Carry(int tickSkip, Vec start, int orange = 0, UnifiedAirDribbleReward::Config cfg = {}) : rew(cfg), tickSkip(tickSkip), ballPos(start) {
			InitP3();
			arena = Arena::Create(GameMode::SOCCAR);
			cars.push_back(arena->AddCar(Team::BLUE));
			for (int i = 0; i < orange; i++) cars.push_back(arena->AddCar(Team::ORANGE));
			Place(Vec(0, 0, 0));
			gs = GameState(arena);
			rew.Reset(gs);
		}
		~Carry() { delete arena; }

		void Place(Vec vel) {
			BallState bs; bs.pos = ballPos; bs.vel = vel;
			arena->ball->SetState(bs);
			CarState cs = {};
			cs.pos = ballPos - Vec(0, 0, 200); cs.vel = vel; cs.isOnGround = false; cs.boost = 60;
			if (wheels) cs.rotMat = RotMat::LookAt(Vec(0, 1, 0), Vec(0, 0, -1));
			cars[0]->SetState(cs);
			for (size_t i = 1; i < cars.size(); i++) { CarState o = {}; o.pos = Vec(3000, 4000, 17); cars[i]->SetState(o); }
		}

		// One step with the ball moving at `vel`; car 0 touches, plus any extra touchers. Returns car 0's raw reward.
		float Step(Vec vel, std::vector<int> extra = {}) {
			Place(vel);
			arena->Step(tickSkip);
			ballPos = ballPos + vel * (tickSkip / 120.f); // keep the scripted line (undo gravity drift)
			if (touch) {
				cars[0]->_ballHitInfo.isValid = true;
				cars[0]->_ballHitInfo.tickCountWhenHit = arena->tickCount - 1;
			}
			for (int c : extra) { cars[c]->_ballHitInfo.isValid = true; cars[c]->_ballHitInfo.tickCountWhenHit = arena->tickCount - 1; }
			prevGs = gs;
			gs.UpdateFromArena(arena, std::vector<Action>(cars.size()), &prevGs);
			if (usePred) { path = RewardTest::BallPath(gs.ball.pos, gs.ball.vel); gs.ballPred = &path; }
			else gs.ballPred = nullptr;
			rew.PreStep(gs);
			return ((Reward&)rew).GetReward(gs.players[0], gs, false);
		}
	};

	float RunFor(Carry& c, Vec vel, float seconds, float* firstStep = nullptr) {
		int steps = (int)std::lround(seconds * 120.f / c.tickSkip);
		float total = 0;
		for (int i = 0; i < steps; i++) { float r = c.Step(vel); if (i == 1 && firstStep) *firstStep = r; total += r; }
		return total;
	}
}

TEST(UADP3_carry_toward_goal_pays_and_the_rate_matches_15Hz) {
	Carry c30(4, Vec(0, -2000, 600)), c15(8, Vec(0, -2000, 600));
	float s30 = 0, s15 = 0;
	float t30 = RunFor(c30, Vec(0, 1500, 0), 1.f, &s30);
	float t15 = RunFor(c15, Vec(0, 1500, 0), 1.f, &s15);
	std::printf("    carry 1500 uu/s toward goal, 1 s continuous contact: 30 Hz %.2f raw (2nd step %.3f) | 15 Hz %.2f raw (2nd step %.3f)\n", t30, s30, t15, s15);
	CHECK(t30 > 5.f);
	CHECK(std::fabs(t30 - t15) < 0.35f * t15); // continuous contact: per-second pay about the same at both rates
	CHECK(s30 < 0.75f * s15);                  // but one touch pays about half at 30 Hz (half the progress per step)
}

TEST(UADP3_carry_away_from_goal_pays_nothing) {
	Carry c(4, Vec(0, 2000, 600));
	float t = RunFor(c, Vec(0, -1500, 0), 1.f);
	std::printf("    carry away from goal 1 s: %.3f raw\n", t);
	CHECK(t < 0.01f);
}

TEST(UADP3_straight_up_juggle_pays_nothing) {
	Carry c(4, Vec(0, 0, 500));
	float t = 0;
	for (int k = 0; k < 4; k++) { t += RunFor(c, Vec(0, 0, 400), 0.5f); t += RunFor(c, Vec(0, 0, -400), 0.5f); }
	std::printf("    vertical juggle 4 s: %.3f raw\n", t);
	CHECK(t < 0.05f);
}

TEST(UADP3_back_and_forth_carry_is_capped_per_sequence) {
	Carry c(4, Vec(0, -1000, 600));
	float t = 0;
	for (int k = 0; k < 8; k++) { t += RunFor(c, Vec(0, 1500, 0), 0.6f); t += RunFor(c, Vec(0, -1500, 0), 0.6f); }
	std::printf("    back-and-forth 9.6 s in one sequence: %.2f raw (x4 = %.0f)\n", t, t * 4);
	CHECK(t <= 65.f + 2.f + 3.5f); // per-sequence cap + travel bonus + cap-bypass bonus
}

TEST(UADP3_long_carry_stops_paying_after_65_touches) {
	Carry c(4, Vec(0, -3500, 600));
	float first = RunFor(c, Vec(0, 1200, 0), 2.2f); // 66 steps
	float after = RunFor(c, Vec(0, 1200, 0), 1.0f);
	std::printf("    long carry: first 2.2 s %.2f raw, next 1 s %.3f raw\n", first, after);
	CHECK(after < 0.01f + 2.f + 3.5f); // only a resolution release can still pay
}

TEST(UADP3_opponent_touch_ends_the_sequence) {
	Carry c(4, Vec(0, -2000, 600), 1);
	RunFor(c, Vec(0, 1500, 0), 0.5f);
	CHECK(c.rew.HasActiveSequence(c.gs.players[0].carId));
	float released = c.Step(Vec(0, 1500, 0), { 1 });   // opponent touches: flagged in PreStep, resolved in the same GetReward
	CHECK(!c.rew.HasActiveSequence(c.gs.players[0].carId));
	float opening = c.Step(Vec(0, 1500, 0));            // a fresh sequence: its opening touch pays nothing
	CHECK(c.rew.HasActiveSequence(c.gs.players[0].carId));
	CHECK(opening == 0.f);
	std::printf("    opponent touch: released %.3f raw on the steal step; the next touch pays %.3f\n", released, opening);
}

TEST(UADP3_no_ball_prediction_still_works) {
	Carry c(4, Vec(0, -2000, 600));
	c.usePred = false;
	float t = RunFor(c, Vec(0, 1500, 0), 1.f);
	std::printf("    carry 1 s without ball prediction: %.2f raw\n", t);
	CHECK(t > 3.f);
}

// ---- Wheel-side touches (Config, user-directed 2026-12-08: opening x2, inside a run x3) ----
namespace {
	UnifiedAirDribbleReward::Config WheelCfg() { UnifiedAirDribbleReward::Config c; c.wheelOpenMul = 2.f; c.wheelTouchMul = 3.f; return c; }
	std::vector<float> Seq(Carry& c, const std::vector<bool>& wheelSteps, Vec vel) {
		std::vector<float> out;
		for (bool w : wheelSteps) { c.wheels = w; out.push_back(c.Step(vel)); }
		return out;
	}
}

TEST(UADP3_wheels_default_config_still_ignores_wheel_touches) {
	Carry c(4, Vec(0, -2000, 600));
	auto r = Seq(c, { true, true, true, true }, Vec(0, 1500, 0));
	float t = r[0] + r[1] + r[2] + r[3];
	CHECK(t == 0.f);
	CHECK(!c.rew.HasActiveSequence(c.gs.players[0].carId));
}

TEST(UADP3_wheel_opening_pays_2x_a_normal_touch) {
	// Normal: roof opening (0), roof touch = first PAID touch (entry bonus). Wheel: the wheel opening IS the first paid touch, x2.
	Carry roof(4, Vec(0, -2000, 600), 0, WheelCfg()), wheel(4, Vec(0, -2000, 600), 0, WheelCfg());
	// One untouched warm-up step each, so neither first touch takes the "rough first touch" x0.7 (ball 0 -> 1500 uu/s in one step).
	roof.touch = wheel.touch = false; roof.Step(Vec(0, 1500, 0)); wheel.Step(Vec(0, 1500, 0)); roof.touch = wheel.touch = true;
	auto rr = Seq(roof, { false, false }, Vec(0, 1500, 0));
	auto rw = Seq(wheel, { true }, Vec(0, 1500, 0));
	std::printf("    first paid touch: roof run %.3f (opening %.3f) | wheel opening %.3f (ratio %.2f)\n", rr[1], rr[0], rw[0], rw[0] / rr[1]);
	CHECK(rr[0] == 0.f);
	CHECK(rw[0] > 1.8f * rr[1] && rw[0] < 2.2f * rr[1]);
}

TEST(UADP3_wheel_touch_inside_a_run_pays_3x) {
	Carry roof(4, Vec(0, -2000, 600), 0, WheelCfg()), mixed(4, Vec(0, -2000, 600), 0, WheelCfg());
	auto a = Seq(roof, { false, false, false, false, false }, Vec(0, 1500, 0));
	auto b = Seq(mixed, { false, false, false, false, true }, Vec(0, 1500, 0));
	std::printf("    5th touch: roof %.3f | wheel %.3f (ratio %.2f)\n", a[4], b[4], b[4] / a[4]);
	CHECK(b[4] > 2.7f * a[4] && b[4] < 3.3f * a[4]);
	CHECK(std::fabs(a[3] - b[3]) < 1e-5f); // identical up to the wheel touch
}

TEST(UADP3_lone_wheel_pop_pays_only_its_opening) {
	Carry c(4, Vec(0, -2000, 600), 0, WheelCfg());
	c.wheels = true;
	float open = c.Step(Vec(0, 1500, 0));
	// The ball drops away (car lands): the run ends; a one-touch run releases no travel bonus.
	float after = 0;
	CarState cs = c.cars[0]->GetState();
	for (int i = 0; i < 10; i++) {
		BallState bs; bs.pos = Vec(0, 0, 93); c.arena->ball->SetState(bs);
		CarState g = {}; g.pos = Vec(0, -2500, 17); c.cars[0]->SetState(g);
		c.arena->Step(4);
		c.prevGs = c.gs; c.gs.UpdateFromArena(c.arena, std::vector<Action>(1), &c.prevGs); c.gs.ballPred = nullptr;
		c.rew.PreStep(c.gs);
		after += ((Reward&)c.rew).GetReward(c.gs.players[0], c.gs, false);
	}
	std::printf("    lone wheel pop: opening %.3f raw (x4 = %.1f), afterwards %.3f\n", open, open * 4, after);
	CHECK(open > 0.f);
	CHECK(after == 0.f);
	CHECK(!c.rew.HasActiveSequence(c.gs.players[0].carId));
}

TEST(UADP3_all_wheel_carry_still_capped) {
	Carry c(4, Vec(0, -3500, 600), 0, WheelCfg());
	c.wheels = true;
	float t = RunFor(c, Vec(0, 1200, 0), 4.f);
	std::printf("    4 s all-wheel carry: %.2f raw (x4 = %.0f)\n", t, t * 4);
	CHECK(t <= 65.f + 13.5f + 2.f + 3.5f); // cap + at most one x3 touch overshoot (4.5 x 3) + release bonuses
}

// ---- 2026-12-10 user-directed: wheel touches doubled to opening x4, inside a run x6 ----
TEST(UADP3_doubled_wheel_pay_is_twice_the_old_and_roof_is_unchanged) {
	UnifiedAirDribbleReward::Config now; now.wheelOpenMul = 4.f; now.wheelTouchMul = 6.f;
	for (bool opening : { true, false }) {
		Carry a(4, Vec(0, -2000, 600), 0, WheelCfg()), b(4, Vec(0, -2000, 600), 0, now);
		const std::vector<bool> steps = opening ? std::vector<bool>{ true } : std::vector<bool>{ false, false, false, false, true };
		if (opening) { a.touch = b.touch = false; a.Step(Vec(0, 1500, 0)); b.Step(Vec(0, 1500, 0)); a.touch = b.touch = true; }
		auto x = Seq(a, steps, Vec(0, 1500, 0));
		auto y = Seq(b, steps, Vec(0, 1500, 0));
		std::printf("    %s wheel touch: old %.3f, new %.3f raw (x5 weight = %.1f)\n", opening ? "opening" : "5th", x.back(), y.back(), y.back() * 5);
		CHECK(x.back() > 0.f);
		CHECK_NEAR(y.back(), 2 * x.back(), 0.02f);
		for (size_t i = 0; i + 1 < x.size(); i++) CHECK_NEAR(x[i], y[i], 1e-5f);
	}
}

TEST(UADP3_doubled_all_wheel_carry_still_capped) {
	UnifiedAirDribbleReward::Config now; now.wheelOpenMul = 4.f; now.wheelTouchMul = 6.f;
	Carry c(4, Vec(0, -3500, 600), 0, now);
	c.wheels = true;
	float t = RunFor(c, Vec(0, 1200, 0), 4.f);
	std::printf("    4 s all-wheel carry: %.2f raw (x5 = %.0f)\n", t, t * 5);
	CHECK(t <= 65.f + 27.f + 2.f + 3.5f); // cap + at most one x6 touch overshoot (4.5 x 6) + release bonuses
}

// ---- 2026-12-10 user-directed: only REAL flip resets pay double. Real physics: the car (jumped, upside down) rises into the ball ----
namespace {
	struct ResetRun { float total = 0; int onBallSteps = 0, edges = 0, touches = 0; std::vector<float> pays; };
	ResetRun FlipResetRun(float resetMul, bool jumped, float rise, bool print = false) {
		InitP3();
		UnifiedAirDribbleReward::Config cfg; cfg.wheelOpenMul = 2.f; cfg.wheelTouchMul = 3.f; cfg.resetMul = resetMul;
		UnifiedAirDribbleReward rew(cfg);
		Arena* arena = Arena::Create(GameMode::SOCCAR);
		Car* car = arena->AddCar(Team::BLUE);
		BallState bs; bs.pos = Vec(0, -2000, 900); bs.vel = Vec(0, 700, 100); arena->ball->SetState(bs);
		CarState cs = {}; cs.pos = bs.pos - Vec(0, 0, 150); cs.vel = bs.vel + Vec(0, 0, rise); cs.isOnGround = false; cs.boost = 60;
		cs.hasJumped = jumped; cs.rotMat = RotMat::LookAt(Vec(0, 1, 0), Vec(0, 0, -1)); car->SetState(cs);
		GameState gs(arena), prev;
		rew.Reset(gs);
		ResetRun r;
		for (int i = 0; i < 30; i++) {
			arena->Step(4);
			prev = gs;
			gs.UpdateFromArena(arena, std::vector<Action>(1), &prev);
			gs.ballPred = nullptr;
			rew.PreStep(gs);
			const Player& p = gs.players[0];
			const float pay = ((Reward&)rew).GetReward(p, gs, false);
			const bool edge = p.prev && p.HasFlipReset() && !p.prev->HasFlipReset();
			r.total += pay; r.pays.push_back(pay); r.edges += edge; r.onBallSteps += p.isOnGround; r.touches += p.ballTouchedStep;
			if (print && i < 14) std::printf("      step %2d onGround %d touch %d flipReset %d carZ %.0f pay %.3f\n", i, (int)p.isOnGround, (int)p.ballTouchedStep, (int)p.HasFlipReset(), p.pos.z, pay);
		}
		delete arena;
		return r;
	}
}

TEST(UADP3_real_reset_doubles_the_wheel_pay_on_the_engine) {
	const ResetRun off = FlipResetRun(1.f, true, 250.f, true), on = FlipResetRun(2.f, true, 250.f, true);
	std::printf("    real reset: off %.3f raw, on %.3f raw | touches %d, steps on ball %d, reset edges %d\n", off.total, on.total, on.touches, on.onBallSteps, on.edges);
	CHECK(on.edges >= 1);
	CHECK(on.total > 0.f);
	CHECK_NEAR(on.total, 2 * off.total, 0.02f);
}

TEST(UADP3_real_reset_counters) {
	auto& c = UnifiedAirDribbleReward::Counts(1); // the engine run has one car: team-size index 0
	c.resets = 0; c.paid = 0; c.extraMilli = 0;
	const ResetRun on = FlipResetRun(2.f, true, 250.f);
	CHECK_EQ((int)c.resets, 1);
	CHECK_EQ((int)c.paid, 1);
	CHECK_NEAR(c.extraMilli / 1000.f, on.total / 2, 0.02f);
	c.resets = 0; c.paid = 0;
	FlipResetRun(2.f, false, 250.f);
	CHECK_EQ((int)c.resets, 0);
}

TEST(UADP3_no_new_reset_no_extra) {
	// never jumped: the car already has its flip, so the same contact hands it nothing
	const ResetRun on = FlipResetRun(2.f, false, 250.f), off = FlipResetRun(1.f, false, 250.f);
	std::printf("    no new reset: off %.3f raw, on %.3f raw, edges %d\n", off.total, on.total, on.edges);
	CHECK_NEAR(on.total, off.total, 1e-5f);
	CHECK(off.total > 0.f);
}
