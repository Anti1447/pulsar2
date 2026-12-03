#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/CommonRewards.h>

#include <cmath>
#include <vector>

using namespace RLGC;
using namespace RewardTest;

// CarEnergyPotentialReward boostScale (2026-11-29, user-directed 1.5 in Pulsar3). Scenario: docs/reward_scenarios/CarEnergyBoostScale_2026-11-29.md.
namespace {
	Player MakeCar(float speed, float z, float boost) { Player p = MakePlayer(1, 0, Team::BLUE, Vec(0, 0, z)); p.vel = Vec(speed, 0, 0); p.boost = boost; return p; }
	float Pay(float scale, const Player& before, const Player& after, float gamma = 1.f, bool goal = false) {
		GameState a, b; a.players = { before }; b.players = { after }; b.prev = &a; b.players[0].prev = &a.players[0]; b.goalScored = goal;
		CarEnergyPotentialReward r(gamma, scale);
		return r.GetReward(b.players[0], b, false);
	}
}

TEST(CarEnergyBoost_default_is_unchanged_and_scale_only_touches_boost) {
	Player p = MakeCar(1200, 500, 40);
	CHECK_NEAR(CarEnergyPotentialReward::Phi(p), CarEnergyPotentialReward::Phi(p, 1.f), 1e-7f);
	Player empty = MakeCar(1200, 500, 0);
	CHECK_NEAR(CarEnergyPotentialReward::Phi(empty, 1.5f), CarEnergyPotentialReward::Phi(empty, 1.f), 1e-6f);
	const float bePart = CarEnergyPotentialReward::Phi(p) - CarEnergyPotentialReward::Phi(empty);
	CHECK_NEAR(CarEnergyPotentialReward::Phi(p, 1.5f) - CarEnergyPotentialReward::Phi(empty, 1.5f), 1.5f * bePart, 1e-6f);
	CHECK_NEAR(CarEnergyPotentialReward::Phi(MakeCar(0, 17, 100), 1.5f), 1.5f, 1e-4f);
}

TEST(CarEnergyBoost_pickup_pays_and_spending_costs_half_again_more) {
	const float up1 = Pay(1.f, MakeCar(1000, 17, 20), MakeCar(1000, 17, 32)), up15 = Pay(1.5f, MakeCar(1000, 17, 20), MakeCar(1000, 17, 32));
	CHECK(up1 > 0); CHECK_NEAR(up15, 1.5f * up1, 1e-6f);
	// one boost of acceleration at 20 boost: pays at 1000 uu/s only weakly, loses at 1.5x; still pays at 2000 uu/s... (break-even about 1070 -> 1610)
	CHECK(Pay(1.f, MakeCar(1300, 17, 20), MakeCar(1329.75f, 17, 19)) > 0);
	CHECK(Pay(1.5f, MakeCar(1300, 17, 20), MakeCar(1329.75f, 17, 19)) < 0);
	CHECK(Pay(1.5f, MakeCar(1800, 17, 20), MakeCar(1829.75f, 17, 19)) > 0);
}

TEST(CarEnergyBoost_still_telescopes_so_cycling_boost_earns_nothing) {
	// collect 12, spend it, collect it again, return to the start: the discounted sum equals gamma^T Phi(end) - Phi(start)
	const float g = 0.99846f;
	std::vector<Player> path = { MakeCar(900, 17, 20), MakeCar(900, 17, 32), MakeCar(1300, 17, 20), MakeCar(900, 17, 20), MakeCar(900, 17, 32), MakeCar(900, 17, 20) };
	double total = 0, disc = 1;
	for (size_t i = 1; i < path.size(); i++) { total += disc * Pay(1.5f, path[i - 1], path[i], g); disc *= g; }
	CHECK_NEAR(total, disc * CarEnergyPotentialReward::Phi(path.back(), 1.5f) - CarEnergyPotentialReward::Phi(path.front(), 1.5f), 1e-5);
	// goal step: Phi(s') = 0
	CHECK_NEAR(Pay(1.5f, path[0], path[1], g, true), -CarEnergyPotentialReward::Phi(path[0], 1.5f), 1e-6f);
}
