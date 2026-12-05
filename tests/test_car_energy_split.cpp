#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/CommonRewards.h>
#include <RLGymCPP/Rewards/ZeroSumReward.h>

#include <random>
#include <vector>

using namespace RLGC;
using namespace RewardTest;

// Car energy split (2026-12-04, docs/CAR_ENERGY_TRIM.md): motion at weight 20 plus BoostPotentialReward at weight 30 must equal the former
// CarEnergyPotentialReward(gamma, 1.5, linear) at weight 20, including the ZeroSum wrapper, goal steps and demos.
namespace {
	constexpr float G = 0.99846f;
}

TEST(CarEnergySplit_potentials_hold_only_their_own_part) {
	Player p = MakePlayer(1, 0, Team::BLUE, Vec(0, 0, 517)); p.vel = Vec(1150, 0, 0); p.boost = 40;
	CHECK_NEAR(CarEnergyPotentialReward::Phi(p, 0.f, true), 0.25f + 650.f * 500.f / (0.5f * 2300.f * 2300.f), 1e-5f);
	CHECK_NEAR(CarEnergyPotentialReward::Phi(p, 1.f, true, 0.f), 0.4f, 1e-6f);
	BoostPotentialReward b(G);
	CHECK_EQ(b.motionScale, 0.f);
	CHECK(b.linearBoost);
}

TEST(CarEnergySplit_sum_equals_the_former_single_term_on_random_2v2_steps) {
	std::mt19937 rng(7);
	auto u = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
	for (int trial = 0; trial < 500; trial++) {
		GameState a, b;
		for (int i = 0; i < 4; i++) {
			Player p = MakePlayer(i + 1, i, i < 2 ? Team::BLUE : Team::ORANGE, Vec(u(-3000, 3000), u(-4000, 4000), u(17, 1800)));
			p.vel = Vec(u(-2000, 2000), u(-2000, 2000), u(-800, 800)); p.boost = u(0, 100);
			a.players.push_back(p);
			p.vel = Vec(u(-2000, 2000), u(-2000, 2000), u(-800, 800)); p.boost = u(0, 100); p.pos.z = u(17, 1800);
			p.isDemoed = trial % 7 == 0 && i == 1;
			b.players.push_back(p);
		}
		b.prev = &a; b.goalScored = trial % 5 == 0;
		for (int i = 0; i < 4; i++) b.players[i].prev = &a.players[i];
		ZeroSumReward oldR(new CarEnergyPotentialReward(G, 1.5f, true), 0.2f);
		ZeroSumReward motion(new CarEnergyPotentialReward(G, 0.f, true), 0.2f);
		ZeroSumReward boost(new BoostPotentialReward(G, true), 0.2f);
		Reward &ro = oldR, &rm = motion, &rb = boost;
		const auto o = ro.GetAllRewards(b, false), m = rm.GetAllRewards(b, false), f = rb.GetAllRewards(b, false);
		for (int i = 0; i < 4; i++) CHECK_NEAR(20.f * m[i] + 30.f * f[i], 20.f * o[i], 2e-4f);
	}
}
