#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/ZeroSumReward.h>

#include <cmath>
#include <random>

using namespace RLGC;
using namespace RewardTest;

// ANTI-FARM audit of the possession lever (docs/POSSESSION_PROPOSAL_2026-12-11.md): BallProximityPotentialReward under ZeroSum at the weights
// under consideration (4 now, 6 / 8 proposed), at the live Pulsar3 gamma 0.99846 (30 Hz). The claim under test is that the term is an exact
// potential, so NO closed loop, hover, orbit, stack, demo or episode end can be harvested, and that the one steady income it has (the
// (1 - gamma) hold tax read from the far side) is small and bounded. Fabricated states, no engine.

namespace {
	constexpr float G = 0.99846f;   // PULSAR3_GAMMA, the learner's gaeGamma (ExampleMain: g_TrainGamma)

	struct F { Vec ball; std::vector<Vec> car; std::vector<int> demoed; };

	std::vector<GameState> Build(const std::vector<F>& frames) {
		std::vector<GameState> st;
		st.reserve(frames.size());
		for (auto& f : frames) {
			GameState gs; gs.deltaTime = STEP_DT; gs.ball.pos = f.ball;
			for (size_t k = 0; k < f.car.size(); k++) {
				gs.players.push_back(MakePlayer(1 + (uint32_t)k, (int)k, (k % 2 == 0) ? Team::BLUE : Team::ORANGE, f.car[k]));
				gs.players[k].isDemoed = k < f.demoed.size() && f.demoed[k];
			}
			st.push_back(gs);
		}
		for (size_t i = 1; i < st.size(); i++) {
			st[i].prev = &st[i - 1];
			for (size_t k = 0; k < st[i].players.size(); k++) st[i].players[k].prev = &st[i - 1].players[k];
		}
		return st;
	}

	// Per-step rewards of every player under ZeroSum(proximity, spirit) at weight w.
	std::vector<std::vector<float>> Run(const std::vector<F>& frames, float w, float spirit = 0.3f) {
		ZeroSumReward zsObj(new BallProximityPotentialReward(G), spirit);
		Reward& zs = zsObj;
		auto st = Build(frames);
		zs.Reset(st[0]);
		std::vector<std::vector<float>> out;
		for (auto& s : st) {
			zs.PreStep(s);
			auto r = zs.GetAllRewards(s, false);
			for (auto& x : r) x *= w;
			out.push_back(r);
		}
		return out;
	}

	double Disc(const std::vector<std::vector<float>>& r, int player) {
		double s = 0, g = 1;
		for (auto& row : r) { s += g * row[player]; g *= G; }
		return s;
	}

	Vec At(float d, float z = 93) { return Vec(-d, 0, z); }
}

// The identity that makes it unfarmable: discounted return of ANY path = gamma^T Psi(end) - Psi(start), with Psi = Phi_own - Phi_opp.
// Random paths, no demos: the difference must be zero to float precision, for every weight. A loop (start == end) returns -(1-gamma^T) Psi.
TEST(PossessionAF_random_paths_telescope_exactly_so_no_loop_can_be_harvested) {
	std::mt19937 rng(7);
	std::uniform_real_distribution<float> D(0.f, 9000.f);
	for (float w : { 4.f, 6.f, 8.f }) {
		for (int trial = 0; trial < 20; trial++) {
			std::vector<F> fr;
			for (int t = 0; t < 600; t++) fr.push_back(F{ Vec(0, 0, 93), { At(D(rng)), Vec(D(rng), 0, 93) }, {} });
			auto r = Run(fr, w);
			const double psi0 = (double)r.size() ? 0 : 0;
			(void)psi0;
			// Psi from the reward itself: step 0 pays 0 (no prev) so the first potential is read back from the first paid step
			BallProximityPotentialReward ref(G);
			auto st = Build(fr);
			auto phi = [&](const GameState& s, Team t) { return (double)BallProximityPotentialReward::TeamPhi(s, t); };
			const double psiStart = phi(st[0], Team::BLUE) - phi(st[0], Team::ORANGE);
			const double psiEnd = phi(st.back(), Team::BLUE) - phi(st.back(), Team::ORANGE);
			// step 0 pays nothing, so the discounted sum starts at step 1: G^0 factor on step 1
			double s = 0, g = 1;
			for (size_t i = 1; i < r.size(); i++) { s += g * r[i][0]; g *= G; }
			const double expect = w * (std::pow((double)G, (double)(r.size() - 1)) * psiEnd - psiStart);
			CHECK_NEAR((float)s, (float)expect, 0.02f * (w / 4.f));
		}
	}
}

// A hover or orbit near the ball while the opponent does the same pays only the hold tax of the potential DIFFERENCE, which is zero when
// the two are equally close, and a few units over a whole minute when one is much closer.
TEST(PossessionAF_hover_orbit_and_ball_hugging_pay_nothing_when_equally_close) {
	std::vector<F> fr;
	for (int t = 0; t < 1800; t++) {
		const float a = 0.05f * t;
		fr.push_back(F{ Vec(0, 0, 93), { Vec(600 * cosf(a), 600 * sinf(a), 17), Vec(-600 * cosf(a), -600 * sinf(a), 17) }, {} });
	}
	for (float w : { 6.f, 8.f }) {
		double sum = 0;
		for (size_t i = 1; i < 1800; i++) sum += Run(fr, w)[i][0];
		CHECK(std::fabs(sum) < 0.5);
	}
}

// The ONE steady income: being FAR from the ball while the opponent is ON it pays (1 - gamma) x (Phi_opp - Phi_own) x w per step (the discounted
// form of the potential offset). Bound it for a 60 s game (1800 steps at 30 Hz): it must stay a small share of the 150 goal, and per step a
// small multiple of TimeCost (0.01 x stepScale 0.5 = 0.005).
TEST(PossessionAF_parking_far_while_the_opponent_holds_the_ball_is_a_bounded_income) {
	std::vector<F> fr;
	for (int t = 0; t < 1801; t++) fr.push_back(F{ Vec(0, 0, 93), { At(10000), Vec(0, 0, 17) }, {} });
	for (float w : { 4.f, 6.f, 8.f }) {
		auto r = Run(fr, w);
		const float perStep = r[100][0];
		double sum = 0; for (size_t i = 1; i < r.size(); i++) sum += r[i][0];
		std::printf("  parked-far income at w=%g: %.4f per step, %.1f per 60 s (%.0f%% of a goal)\n", w, perStep, sum, 100.0 * sum / 150.0);
		CHECK(perStep > 0.f);                       // it exists: say so
		CHECK(perStep <= 0.0017f * w);              // (1 - gamma) x 1.066 x w
		CHECK(sum <= 0.0017 * w * 1800 + 1e-3);     // 60 s
		CHECK(sum <= 0.17 * 150.0);                 // never above 17% of a goal even at w = 8
	}
}

// The symmetric tax: sitting ON the ball while the opponent is far costs the same amount (so contesting is never paid by the leak).
TEST(PossessionAF_being_on_the_ball_while_the_opponent_is_far_pays_the_mirror_tax) {
	std::vector<F> a, b;
	for (int t = 0; t < 10; t++) {
		a.push_back(F{ Vec(0, 0, 93), { At(10000), Vec(0, 0, 17) }, {} });
		b.push_back(F{ Vec(0, 0, 93), { Vec(0, 0, 17), At(10000) }, {} });
	}
	CHECK_NEAR(Run(a, 8.f)[5][0], -Run(b, 8.f)[5][0], 1e-6f);
	CHECK(Run(b, 8.f)[5][0] < 0.f);
}

// Contesting is paid by the potential, not by the leak: closing from 3000 to 500 while the opponent holds at 500 pays +w x (phi(500) - phi(3000)) x ... >> the hold income
TEST(PossessionAF_closing_the_gap_pays_far_more_than_the_parking_income_per_step) {
	std::vector<F> close, park;
	for (int t = 0; t < 30; t++) {
		close.push_back(F{ Vec(0, 0, 93), { At(3000 - 2500.f * t / 29.f), Vec(0, 500, 93) }, {} });
		park.push_back(F{ Vec(0, 0, 93), { At(3000), Vec(0, 500, 93) }, {} });
	}
	double c = 0, p = 0;
	for (size_t i = 1; i < 30; i++) { c += Run(close, 8.f)[i][0]; p += Run(park, 8.f)[i][0]; }
	CHECK(c > 10.0 * std::fabs(p));
	CHECK(c > 0.0);
}

// Demolitions: the step a team car changes demo state pays zero for that team, so a demo cannot be turned into a jump of potential. Over a
// demo cycle (victim demoed 3 s, then respawns) the VICTIM's total stays tiny, and the DEMOER gains nothing from the missing team.
TEST(PossessionAF_demo_cycles_do_not_pay_either_side) {
	std::vector<F> fr;
	for (int t = 0; t < 200; t++) {
		const bool demoed = t >= 50 && t < 140;   // 3 s
		fr.push_back(F{ Vec(0, 0, 93), { At(400), Vec(300, 0, 17) }, { 0, demoed ? 1 : 0 } });
	}
	auto r = Run(fr, 8.f);
	double demoer = 0, victim = 0;
	for (size_t i = 1; i < r.size(); i++) { demoer += r[i][0]; victim += r[i][1]; }
	std::printf("  demo cycle (3 s): demoer %.3f victim %.3f raw weight 8\n", demoer, victim);
	CHECK(std::fabs(demoer) < 1.5);
	CHECK(std::fabs(victim) < 1.5);
	CHECK(std::fabs(r[50][1]) < 0.1f);   // the flip step: the victim's own change is skipped, so only the (tiny) demoer share remains
}

// An episode cannot be ended profitably: the largest possible payout of the potential from start to an end state is w x (Psi_end - Psi_start)
// <= w x 2.16, and Phi never exceeds 1.08 in any mode, so a NoTouch end at the best geometry is worth at most 17.3 at w = 8 (11.5% of a goal).
TEST(PossessionAF_the_potential_never_exceeds_1p08_in_any_mode_so_an_episode_end_is_capped) {
	std::mt19937 rng(11);
	std::uniform_real_distribution<float> D(0.f, 12000.f);
	for (int team = 1; team <= 3; team++) {
		float best = 0, worst = 1e9f;
		for (int trial = 0; trial < 20000; trial++) {
			std::vector<F> fr(1);
			fr[0].ball = Vec(0, 0, 93);
			for (int k = 0; k < team; k++) { fr[0].car.push_back(Vec(D(rng) * (k ? 1.f : 0.2f), D(rng) * 0.3f, 17)); fr[0].car.push_back(Vec(5000, 0, 17)); }
			auto st = Build(fr);
			const float p = BallProximityPotentialReward::TeamPhi(st[0], Team::BLUE);
			best = std::max(best, p); worst = std::min(worst, p);
		}
		CHECK(best <= 1.08f + 1e-4f);
		CHECK(worst >= 0.f);
	}
	CHECK(8.f * 2.16f <= 0.116f * 150.f);
}

// 3v3: a free rider (parked far) is paid exactly what the striker is paid, so there is nothing to gain by letting a teammate do the chasing
// beyond what the team potential already gives everyone; and stacking two cars on the ball is worth LESS than spacing them.
TEST(PossessionAF_team_value_is_shared_and_stacking_is_not_better_than_spacing) {
	Vec O(0, 0, 93);
	std::vector<F> fr;
	for (int t = 0; t < 4; t++)
		fr.push_back(F{ O, { At(3000 - 500.f * t), Vec(4000, 0, 17), Vec(-4500, 3000, 17), Vec(4000, 3000, 17), Vec(-5500, -3000, 17), Vec(4000, -3000, 17) }, {} });
	auto r = Run(fr, 8.f, 0.6f);
	CHECK_NEAR(r[2][0], r[2][2], 1e-6f);    // striker and free rider (blue) read the same value
	CHECK_NEAR(r[2][0], r[2][4], 1e-6f);
	auto phi = [&](float d1, float d2) {
		std::vector<F> f(1); f[0].ball = O;
		f[0].car = { At(d1), Vec(5000, 0, 17), At(d2), Vec(5000, 1000, 17), At(9000), Vec(5000, 2000, 17) };
		auto st = Build(f);
		return BallProximityPotentialReward::TeamPhi(st[0], Team::BLUE);
	};
	CHECK(phi(0, 2500) > phi(0, 0));        // spaced second car beats a stacked one
}
