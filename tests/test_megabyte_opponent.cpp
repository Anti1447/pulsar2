#include "TestFramework.h"
#include "RewardTestUtil.h"
#include "../GigaLearnCPP/src/private/GigaLearnCPP/MegabyteOpponent.h"

#include <filesystem>

using namespace GGL;
using namespace RLGC;

// Megabyte port (2026-12-06): table size, mask rules, observation width and slot handling. The model load itself checks every layer shape
// against the shipped POLICY.lt / SHARED_HEAD.lt (233 inputs, 90 outputs), so a wrong width fails here.
TEST(MegabyteLoadsAndShapes) {
	if (!std::filesystem::exists("rlbot-run/megabyte/POLICY.lt")) return;
	MegabyteOpponent m("rlbot-run/megabyte", torch::kCPU);
	CHECK_EQ((int)m.Table().size(), 90);
	CHECK_EQ(m.name, std::string("Megabyte"));

	GameState gs;
	gs.players.push_back(RewardTest::MakePlayer(1, 0, Team::BLUE, Vec(0, -2000, 17)));
	gs.players.push_back(RewardTest::MakePlayer(2, 1, Team::ORANGE, Vec(0, 2000, 17)));
	std::vector<float> o;
	MegabyteOpponent::BuildObs(gs.players[0], gs, o, 1);
	CHECK_EQ((int)o.size(), 233);                    // 53 header + 30 x (self + 2 mates + 3 opponents)
	// 1v1: no teammates, one opponent: the counts sit at 51, 52
	CHECK_NEAR(o[51], 0.f, 1e-6f);
	CHECK_NEAR(o[52], 1.f / 3.f, 1e-6f);
	// a 3v3 state keeps the same width
	GameState g3;
	for (int i = 0; i < 3; i++) {
		g3.players.push_back(RewardTest::MakePlayer(10 + i, i, Team::BLUE, Vec(300.f * i, -1500, 17)));
		g3.players.push_back(RewardTest::MakePlayer(20 + i, 3 + i, Team::ORANGE, Vec(300.f * i, 1500, 17)));
	}
	MegabyteOpponent::BuildObs(g3.players[0], g3, o, 2);
	CHECK_EQ((int)o.size(), 233);
	CHECK_NEAR(o[51], 1.f, 1e-6f);
	CHECK_NEAR(o[52], 1.f, 1e-6f);
	// more than 3 a side keeps the closest cars and the width
	GameState g4 = g3;
	g4.players.push_back(RewardTest::MakePlayer(30, 6, Team::BLUE, Vec(0, -4000, 17)));
	MegabyteOpponent::BuildObs(g4.players[0], g4, o, 3);
	CHECK_EQ((int)o.size(), 233);
}

TEST(MegabyteMasks) {
	if (!std::filesystem::exists("rlbot-run/megabyte/POLICY.lt")) return;
	MegabyteOpponent m("rlbot-run/megabyte", torch::kCPU);
	auto count = [](const std::vector<uint8_t>& v) { int n = 0; for (auto x : v) n += x != 0; return n; };
	Player ground = RewardTest::MakePlayer(1, 0, Team::BLUE, Vec(0, 0, 17));
	ground.boost = 50;
	const auto g = m.Mask(ground);
	for (int i = 0; i < 24; i++) CHECK_EQ((int)g[i], 1); // the 24 ground rows
	CHECK_EQ(count(g), 24 + 18);                      // plus the 18 jump rows: a fresh car on the ground still has its jump
	Player noBoost = ground; noBoost.boost = 0;
	const auto nb = m.Mask(noBoost);
	CHECK(count(nb) < count(g));                      // boost rows drop (jump+boost rows come back with the jump, as in ByteAction: boost is masked first, jump re-enabled after)
	for (size_t i = 0; i < nb.size(); i++) if (m.Table()[i][6] != 0 && m.Table()[i][5] == 0) CHECK_EQ((int)nb[i], 0);
}
