#include "TestFramework.h"

#include <cmath>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

// Opponent-mix split (docs/OPPONENT_MIX_PROPOSAL_2026-12-11.md; applied in the user's variant 2026-12-12). The roll in Learner.cpp (~2406-2440)
// partitions ONE uniform roll into [external | exploiter pool | old versions | self]:
//   externalShare = serveBots.empty() ? 0 : serveFrac           (serveBots = bots with trainServe)
//   oldShare      = (1 - externalShare) * trainAgainstOldChance - poolShare
//   an external pick is a discrete draw over serveWeight; a pick is served only in the arenas its bot may play (retiredTeamSizeMask, bit n = n per
//   team); an iteration whose pick has no servable arena at all is plain self-play, and in a fleet of mixed arenas the other arenas play self.
// The roll lives inside Learner::Start's big function and cannot be called from a test, so this file mirrors it, and drift guards read the real
// sources and fail if the lines this mirror copies change or if ExampleMain's numbers move away from what this test pins.

namespace {
	struct Mix { double external, old, self; };

	struct Bot { const char* name; double weight; int retiredMask; };   // retiredMask: bit n set = not served in n-per-team arenas

	// Per-mode shares exactly as Learner.cpp computes them (no exploiter pool). perTeam = 1, 2, 3.
	Mix Shares(double serveFrac, double oldChance, const std::vector<Bot>& serving, int perTeam) {
		const double ext = serving.empty() ? 0.0 : serveFrac;
		const double old = (1.0 - ext) * oldChance;
		double total = 0.0, servable = 0.0;
		for (const Bot& b : serving) {
			total += b.weight;
			if (!((b.retiredMask >> perTeam) & 1)) servable += b.weight;
		}
		const double served = total > 0.0 ? ext * servable / total : 0.0;
		return { served, old, 1.0 - served - old };
	}

	// The real roll, many times, for one game mode.
	Mix Simulate(double serveFrac, double oldChance, const std::vector<Bot>& serving, int perTeam, int rolls, std::vector<double>* perBot = nullptr) {
		std::mt19937_64 rng(12345);
		std::uniform_real_distribution<double> U(0.0, 1.0);
		std::vector<double> w;
		for (const Bot& b : serving) w.push_back(b.weight);
		std::discrete_distribution<size_t> pick(w.begin(), w.end());
		const double ext = serving.empty() ? 0.0 : serveFrac;
		const double old = (1.0 - ext) * oldChance;
		long nExt = 0, nOld = 0, nSelf = 0;
		std::vector<long> per(serving.size(), 0);
		for (int i = 0; i < rolls; i++) {
			double roll = U(rng);
			if (roll < ext) {
				size_t bot = pick(rng);
				per[bot]++;
				if ((serving[bot].retiredMask >> perTeam) & 1) nSelf++; else nExt++;   // this mode's arenas play self when the pick cannot serve them
			} else if (roll < ext + old) nOld++;
			else nSelf++;
		}
		if (perBot) for (long p : per) perBot->push_back((double)p / rolls);
		return { (double)nExt / rolls, (double)nOld / rolls, (double)nSelf / rolls };
	}

	std::string Slurp(const std::string& path) {
		std::ifstream f(path);
		std::stringstream ss; ss << f.rdbuf();
		return ss.str();
	}
	bool Has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

	const int ALL_MODES = (1 << 1) | (1 << 2) | (1 << 3);
	const int NOT_3V3 = (1 << 1) | (1 << 2);

	// BEFORE (trainer log 2026-12-11): seven serving bots at weight 1 (Dice has trainServe false), Nexto retired in every mode.
	const std::vector<Bot> BEFORE = {
		{ "GalactusV2", 1, 0 }, { "ChronosV2", 1, 0 }, { "Nexto", 1, ALL_MODES }, { "Pulsar2", 1, 0 },
		{ "Ripple", 1, 0 }, { "Fury", 1, 0 }, { "Megabyte", 1, 0 } };
	// AFTER (user, 2026-12-12): Fury and Megabyte trainServe = false (not in the list at all), Ripple retired in 1v1 and 2v2 (RETIRED_SERVES.json),
	// Nexto serveWeight 0 (still retired everywhere).
	const std::vector<Bot> AFTER = {
		{ "GalactusV2", 1, 0 }, { "ChronosV2", 1, 0 }, { "Nexto", 0, ALL_MODES }, { "Pulsar2", 1, 0 }, { "Ripple", 1, NOT_3V3 } };
	const double AFTER_FRAC = 0.15;
	const double AFTER_CHANCE = 0.22 / 0.85;
}

TEST(OpponentMix_before_config_reads_28_16_56_nominal_and_24_16_60_effective_in_every_mode) {
	const double chance = 0.16 / 0.72;
	for (int m = 1; m <= 3; m++) {
		Mix e = Shares(0.28, chance, BEFORE, m);
		CHECK_NEAR((float)e.external, 0.24f, 1e-6f);
		CHECK_NEAR((float)e.old, 0.16f, 1e-6f);
		CHECK_NEAR((float)e.self, 0.60f, 1e-6f);
	}
}

TEST(OpponentMix_after_config_reads_11p25_22_66p75_in_1v1_and_2v2_and_15_22_63_in_3v3) {
	for (int m = 1; m <= 2; m++) {
		Mix e = Shares(AFTER_FRAC, AFTER_CHANCE, AFTER, m);
		CHECK_NEAR((float)e.external, 0.1125f, 1e-6f);   // Galactus, Chronos, Pulsar2 at 3.75% each; Ripple's pick plays self here
		CHECK_NEAR((float)e.old, 0.22f, 1e-6f);
		CHECK_NEAR((float)e.self, 0.6675f, 1e-6f);
	}
	Mix e3 = Shares(AFTER_FRAC, AFTER_CHANCE, AFTER, 3);
	CHECK_NEAR((float)e3.external, 0.15f, 1e-6f);        // all four serve 3v3: 3.75% each, Ripple included
	CHECK_NEAR((float)e3.old, 0.22f, 1e-6f);
	CHECK_NEAR((float)e3.self, 0.63f, 1e-6f);
	for (int m = 1; m <= 3; m++) {
		Mix e = Shares(AFTER_FRAC, AFTER_CHANCE, AFTER, m);
		CHECK_NEAR((float)(e.external + e.old + e.self), 1.0f, 1e-6f);
	}
}

TEST(OpponentMix_nexto_weight_zero_removes_the_dead_slot_so_each_live_bot_gets_serveFrac_over_four) {
	CHECK_NEAR((float)(AFTER_FRAC / 4.0), 0.0375f, 1e-6f);
	// With Nexto still at weight 1 the same serveFrac would give each live bot only 3% and the 3v3 external share 12%.
	std::vector<Bot> nextoOn = AFTER; nextoOn[2].weight = 1;
	Mix e3 = Shares(AFTER_FRAC, AFTER_CHANCE, nextoOn, 3);
	CHECK_NEAR((float)e3.external, 0.12f, 1e-6f);
}

TEST(OpponentMix_simulated_roll_matches_the_formula_before_and_after) {
	std::vector<double> per;
	Mix s = Simulate(0.28, 0.16 / 0.72, BEFORE, 1, 600000, &per);
	CHECK(std::fabs(s.external - 0.24) < 0.004);
	CHECK(std::fabs(s.old - 0.16) < 0.004);
	CHECK(std::fabs(s.self - 0.60) < 0.004);
	for (double p : per) CHECK(std::fabs(p - 0.04) < 0.003);

	for (int m = 1; m <= 3; m++) {
		per.clear();
		Mix t = Simulate(AFTER_FRAC, AFTER_CHANCE, AFTER, m, 600000, &per);
		CHECK(std::fabs(t.external - (m == 3 ? 0.15 : 0.1125)) < 0.004);
		CHECK(std::fabs(t.old - 0.22) < 0.004);
		CHECK(std::fabs(t.self - (m == 3 ? 0.63 : 0.6675)) < 0.004);
		CHECK(std::fabs(per[2]) < 1e-9);                       // Nexto is never picked
		for (size_t i = 0; i < per.size(); i++) if (i != 2) CHECK(std::fabs(per[i] - 0.0375) < 0.003);
	}
}

TEST(OpponentMix_exploiter_pool_share_comes_out_of_the_old_version_share_so_non_self_exposure_is_unchanged) {
	// Learner.cpp: oldShare = max(0, (1 - ext) * chance - poolShare)
	const double ext = AFTER_FRAC, pool = 0.05;
	double old = (1 - ext) * AFTER_CHANCE - pool;
	CHECK_NEAR((float)(ext + pool + old), (float)(ext + (1 - ext) * AFTER_CHANCE), 1e-6f);
}

// Drift guards: this test is only as good as the lines it copies.
TEST(OpponentMix_drift_guard_learner_roll_still_has_the_formula_this_test_mirrors) {
	const std::string src = Slurp("GigaLearnCPP/src/public/GigaLearnCPP/Learner.cpp");
	CHECK(!src.empty());
	CHECK(Has(src, "float externalShare = serveBots.empty() ? 0.f : config.externalOpponent.serveFrac;"));
	CHECK(Has(src, "RS_MAX(0.f, (1 - externalShare) * config.trainAgainstOldChance - poolShare)"));
	CHECK(Has(src, "if (config.externalOpponent.bots[b].trainServe)"));
	CHECK(Has(src, "std::discrete_distribution<size_t> pickBot(serveWeights.begin(), serveWeights.end());"));
	CHECK(Has(src, "retired from this game mode (ExternalBotSpec::retiredTeamSizeMask)"));
}

TEST(OpponentMix_drift_guard_examplemain_and_retired_file_hold_the_applied_numbers) {
	const std::string src = Slurp("src/ExampleMain.cpp");
	CHECK(!src.empty());
	// If one of these fails the config moved: update AFTER / AFTER_FRAC / AFTER_CHANCE above and docs/OPPONENT_MIX_PROPOSAL_2026-12-11.md.
	CHECK(Has(src, "cfg.externalOpponent.serveFrac = 0.15f;"));
	CHECK(Has(src, "cfg.trainAgainstOldChance = 0.22f / 0.85f;"));
	CHECK(Has(src, "if (b.kind == ExternalBotKind::FURY || b.kind == ExternalBotKind::MEGABYTE)\n\t\t\tb.trainServe = false;"));
	CHECK(Has(src, "if (b.kind == ExternalBotKind::NEXTO)\n\t\t\tb.serveWeight = 0.f;"));
	CHECK(Has(src, "if (b.kind == ExternalBotKind::DICE)\n\t\t\tb.trainServe = false;"));
	const std::string retired = Slurp("RETIRED_SERVES.json");
	CHECK(Has(retired, "\"Nexto\": [1, 2, 3]"));
	CHECK(Has(retired, "\"Ripple\": [1, 2]"));
}
