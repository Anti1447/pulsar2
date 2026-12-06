#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Telemetry/BoostFlowTelemetry.h>

using namespace RLGC;
using namespace RewardTest;
namespace BF = RLGC::BoostFlowTelemetry;

namespace {
	constexpr float DT30 = 4.0f / 120.0f; // 1800 steps per minute

	BF::Flow Run(float before, float after, bool demoedBefore = false, bool demoedNow = false) {
		Player p = MakePlayer(1, 0, Team::BLUE, Vec(0, 0, 17)), q = p;
		p.boost = before; p.isDemoed = demoedBefore;
		q.boost = after; q.isDemoed = demoedNow; q.prev = &p;
		return BF::Step(q, DT30);
	}
}

TEST(BoostFlow_small_pad_counts_as_collected) {
	const BF::Flow f = Run(20, 32);
	CHECK(f.valid);
	CHECK_NEAR(f.collectedPerMin, 12.f * 1800.f, 1e-1f);
	CHECK_NEAR(f.usedPerMin, 0.f, 1e-6f);
}

TEST(BoostFlow_boosting_counts_as_used) {
	const BF::Flow f = Run(50, 49);
	CHECK_NEAR(f.usedPerMin, 1800.f, 1e-1f);
	CHECK_NEAR(f.collectedPerMin, 0.f, 1e-6f);
}

TEST(BoostFlow_demo_and_first_step_are_skipped) {
	CHECK(!Run(0, 33, true, false).valid); // respawn
	CHECK(!Run(40, 40, false, true).valid);
	Player p = MakePlayer(1, 0, Team::BLUE, Vec(0, 0, 17));
	CHECK(!BF::Step(p, DT30).valid);
}
