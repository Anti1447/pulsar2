#include "TestFramework.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/Util/CriticMix.h"

using namespace GGL;

// Util/CriticMix.h: the short goal critic's share of the policy advantage (2026-11-28).
TEST(CriticMix_off_is_untouched) {
	torch::manual_seed(1);
	auto main = torch::randn({ 1000 }), mixed = main + 0.1f * torch::randn({ 1000 }), s = torch::randn({ 1000 });
	CHECK(torch::equal(MixShortGoalCritic(mixed, main, s, 1.f, 0.84f, 0.f), mixed));
	CHECK(torch::equal(MixShortGoalCritic(mixed, main, torch::zeros({ 1000 }), 1.f, 0.84f, 0.161f), mixed));
	CHECK(torch::equal(MixShortGoalCritic(mixed, main, s, 0.f, 0.84f, 0.161f), mixed));
}

TEST(CriticMix_sizes_main_short_and_other_terms) {
	torch::manual_seed(2);
	const int n = 200000;
	auto main = 0.3f * torch::randn({ n }) + 0.05f;
	auto other = 0.07f * torch::randn({ n });              // seek + long goal blend
	auto s = 5.f * torch::randn({ n }) - 2.f;              // any scale and offset
	auto mixed = main + other;
	float eff = 0;
	auto out = MixShortGoalCritic(mixed, main, s, 0.3f, 0.84f, 0.161f, &eff);
	CHECK_NEAR(eff * s.std().item<float>(), 0.161f * 0.3f, 1e-5f);
	CHECK_NEAR(out.mean().item<float>(), mixed.mean().item<float>(), 1e-5f);           // the mean does not move
	auto expect = 0.84f * (main - main.mean()) + main.mean() + other + eff * (s - s.mean());
	CHECK((out - expect).abs().max().item<float>() < 1e-5f);
	// the nominal shares: 0.84 / 0.161 / 0.25 / 0.04
	CHECK_NEAR(0.161f / (0.84f + 0.161f + 0.25f + 0.04f), 0.125f, 0.0005f);
}

TEST(CriticMix_follows_the_short_advantage) {
	torch::manual_seed(3);
	auto main = torch::randn({ 50000 }), s = torch::randn({ 50000 });
	auto out = MixShortGoalCritic(main, main, s, 1.f, 0.84f, 0.161f);
	auto delta = out - main;
	auto corr = [](torch::Tensor a, torch::Tensor b) { a = a - a.mean(); b = b - b.mean(); return ((a * b).mean() / (a.std(false) * b.std(false))).item<float>(); };
	CHECK_NEAR(corr(delta, s), 0.707f, 0.02f);        // half the change is the new signal, half the turned-down main (0.161 vs 0.16)
	CHECK_NEAR(corr(delta, main), -0.705f, 0.02f);
}
