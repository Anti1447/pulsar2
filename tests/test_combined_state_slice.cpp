// Per-slice telemetry (2026-12-07): CombinedState remembers which child it picked at the last reset, and names it.
#include "TestFramework.h"
#include <RLGymCPP/StateSetters/CombinedState.h>

namespace {
	struct CountingSetter : RLGC::StateSetter {
		int calls = 0;
		void ResetArena(Arena*) override { calls++; }
	};
}

TEST(CombinedStateRemembersChoice) {
	auto* a = new CountingSetter(); auto* b = new CountingSetter(); auto* c = new CountingSetter();
	RLGC::CombinedState mix({ { a, 1.f }, { b, 0.f }, { c, 1.f } });
	CHECK_EQ(mix.lastChoice, -1);
	CHECK_EQ(mix.NumChoices(), 3);
	int seen[3] = {};
	for (int i = 0; i < 2000; i++) {
		mix.ResetArena(nullptr);
		CHECK(mix.lastChoice >= 0 && mix.lastChoice < 3);
		seen[mix.lastChoice]++;
	}
	// The remembered choice is the child that actually ran.
	CHECK_EQ(seen[0], a->calls);
	CHECK_EQ(seen[1], b->calls);
	CHECK_EQ(seen[2], c->calls);
	CHECK_EQ(seen[1], 0); // weight 0 never chosen
	CHECK(seen[0] > 800 && seen[2] > 800); // ~1000 each
}

TEST(CombinedStateNames) {
	auto* a = new CountingSetter(); auto* b = new CountingSetter();
	RLGC::CombinedState mix({ { a, 1.f }, { b, 1.f } });
	CHECK(mix.ChoiceName(0) == "Slice0");
	mix.WithNames({ "Kickoff" });
	CHECK(mix.ChoiceName(0) == "Kickoff");
	CHECK(mix.ChoiceName(1) == "Slice1"); // missing name falls back
}
