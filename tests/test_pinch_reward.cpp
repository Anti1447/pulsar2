#include "TestFramework.h"
#include "RewardTestUtil.h"
#include <RLGymCPP/Rewards/PinchReward.h>

using namespace RLGC;
using namespace RewardTest;
namespace P = WavedashTickProbe;

// PinchReward draft (2026-12-06). Fabricated step states: the reward reads the per-step tick* fields the probe fills.
namespace {
	struct Fix {
		bool prev;
		Fix() : prev(P::enabled) { P::enabled = true; }
		~Fix() { P::enabled = prev; }
	};
	// A blue car whose step contained one pinch on `surf`, ball after at pos/vel.
	Player Pinched(int surf, float speed, bool net, Vec ballPos, Vec ballVel, uint32_t id = 1) {
		Player p = MakePlayer(id, 0, Team::BLUE, Vec(0, 1000, 17));
		p.tickPinches = 1; p.tickPinchSurf[surf] = 1; p.tickPinchMaxSpeed = speed; p.tickPinchTowardNet = net ? 1 : 0;
		p.ballTouchedStep = true;
		return p;
	}
	GameState State(Vec bp, Vec bv) { GameState g; g.ball.pos = bp; g.ball.vel = bv; g.deltaTime = STEP_DT; return g; }
	float Pay(PinchReward& r, const Player& p, GameState g) { g.players = { p }; r.PreStep(g); return r.GetReward(g.players[0], g, false); }
}

TEST(PinchRewardTiersAndSpeed) {
	Fix f; GroundPinchReward r; GameState g0 = State(Vec(0, 0, 93), Vec()); r.Reset(g0);
	Vec at(0, 3000, 93);
	// net tier at the fast threshold: base 1 x 1.0
	CHECK_NEAR(Pay(r, Pinched(P::SURF_GROUND, 2500, true, at, Vec(0, 2500, 0)), State(at, Vec(0, 2500, 0))), 1.f, 1e-4f);
	// slower (1250 -> clamp 0.5), cooldown first
	for (int k = 0; k < 20; k++) { GameState e = State(at, Vec()); e.players = { MakePlayer(1, 0, Team::BLUE, Vec()) }; r.PreStep(e); }
	CHECK_NEAR(Pay(r, Pinched(P::SURF_GROUND, 1750, true, at, Vec(0, 1750, 0)), State(at, Vec(0, 1750, 0))), 0.7f, 1e-4f);
	for (int k = 0; k < 20; k++) { GameState e = State(at, Vec()); e.players = { MakePlayer(1, 0, Team::BLUE, Vec()) }; r.PreStep(e); }
	// faster than 2500 pays more (3750 -> 1.5)
	CHECK_NEAR(Pay(r, Pinched(P::SURF_GROUND, 3750, true, at, Vec(0, 3750, 0)), State(at, Vec(0, 3750, 0))), 1.5f, 1e-4f);
	for (int k = 0; k < 20; k++) { GameState e = State(at, Vec()); e.players = { MakePlayer(1, 0, Team::BLUE, Vec()) }; r.PreStep(e); }
	// upfield but wide of the net: side tier 0.25
	CHECK_NEAR(Pay(r, Pinched(P::SURF_GROUND, 2500, false, at, Vec(2000, 1500, 0)), State(at, Vec(2000, 1500, 0))), 0.25f, 1e-4f);
	for (int k = 0; k < 20; k++) { GameState e = State(at, Vec()); e.players = { MakePlayer(1, 0, Team::BLUE, Vec()) }; r.PreStep(e); }
	// toward own side / sideways: nothing
	CHECK_NEAR(Pay(r, Pinched(P::SURF_GROUND, 2800, false, at, Vec(0, -2800, 0)), State(at, Vec(0, -2800, 0))), 0.f, 1e-6f);
	for (int k = 0; k < 20; k++) { GameState e = State(at, Vec()); e.players = { MakePlayer(1, 0, Team::BLUE, Vec()) }; r.PreStep(e); }
	CHECK_NEAR(Pay(r, Pinched(P::SURF_GROUND, 2800, false, at, Vec(2800, 100, 0)), State(at, Vec(2800, 100, 0))), 0.f, 1e-6f);
}

TEST(PinchRewardSurfaceSplitAndOrange) {
	Fix f; GroundPinchReward g; WallPinchReward w; GameState g0 = State(Vec(), Vec()); g.Reset(g0); w.Reset(g0);
	Vec wallPos(3500, 4000, 600);
	Player wp = Pinched(P::SURF_SIDE_WALL, 2500, true, wallPos, Vec(-3000, 1200, 0));
	CHECK_NEAR(Pay(g, wp, State(wallPos, Vec(-3000, 1200, 0))), 0.f, 1e-6f); // ground reward ignores wall pinches
	CHECK(Pay(w, wp, State(wallPos, Vec(-3000, 1200, 0))) > 0.99f);
	// orange attacks -y: same shot mirrored pays, the blue-direction ball does not
	Vec at(0, -3000, 93);
	Player o = Pinched(P::SURF_GROUND, 2500, true, at, Vec(0, -2500, 0)); o.team = Team::ORANGE;
	GroundPinchReward g2; g2.Reset(g0);
	CHECK_NEAR(Pay(g2, o, State(at, Vec(0, -2500, 0))), 1.f, 1e-4f);
}

TEST(PinchRewardSqueezeCooldownAndProbeOff) {
	GroundPinchReward r; GameState g0 = State(Vec(), Vec()); r.Reset(g0);
	Vec at(0, 3000, 93);
	Player p = Pinched(P::SURF_GROUND, 2500, true, at, Vec(0, 2500, 0));
	P::enabled = false;
	CHECK_NEAR(Pay(r, p, State(at, Vec(0, 2500, 0))), 0.f, 1e-6f); // probe off: never pays
	Fix f;
	Player sq = p; sq.tickSqzOwnSurf[P::SURF_GROUND] = 1; // an opponent squeezed it
	CHECK_NEAR(Pay(r, sq, State(at, Vec(0, 2500, 0))), 0.f, 1e-6f);
	CHECK_NEAR(Pay(r, p, State(at, Vec(0, 2500, 0))), 1.f, 1e-4f);
	CHECK_NEAR(Pay(r, p, State(at, Vec(0, 2500, 0))), 0.f, 1e-6f); // next step: cooldown
}

TEST(PinchRewardGoalBonus) {
	Fix f; GroundPinchReward r; GameState g0 = State(Vec(), Vec()); r.Reset(g0);
	Vec at(0, 3000, 93);
	CHECK_NEAR(Pay(r, Pinched(P::SURF_GROUND, 2500, true, at, Vec(0, 2500, 0)), State(at, Vec(0, 2500, 0))), 1.f, 1e-4f);
	// goal 20 steps later by this car, no other touch: + 4 x 1.0
	for (int k = 0; k < 19; k++) { GameState e = State(at, Vec()); e.players = { MakePlayer(1, 0, Team::BLUE, Vec()) }; r.PreStep(e); }
	Player sc = MakePlayer(1, 0, Team::BLUE, Vec()); sc.eventState.goal = true;
	GameState gs = State(Vec(0, 5200, 93), Vec(0, 2500, 0)); gs.goalScored = true;
	CHECK_NEAR(Pay(r, sc, gs), 4.f, 1e-4f);
	// counterfactual: an opponent touch in between clears the claim
	GroundPinchReward r2; r2.Reset(g0);
	Pay(r2, Pinched(P::SURF_GROUND, 2500, true, at, Vec(0, 2500, 0)), State(at, Vec(0, 2500, 0)));
	{ GameState e = State(at, Vec()); Player me = MakePlayer(1, 0, Team::BLUE, Vec()); Player op = MakePlayer(2, 1, Team::ORANGE, Vec()); op.ballTouchedStep = true; e.players = { me, op }; r2.PreStep(e); r2.GetReward(e.players[0], e, false); }
	CHECK_NEAR(Pay(r2, sc, gs), 0.f, 1e-6f);
	// counterfactual: goal outside the window
	GroundPinchReward r3; r3.Reset(g0);
	Pay(r3, Pinched(P::SURF_GROUND, 2500, true, at, Vec(0, 2500, 0)), State(at, Vec(0, 2500, 0)));
	for (int k = 0; k < 70; k++) { GameState e = State(at, Vec()); e.players = { MakePlayer(1, 0, Team::BLUE, Vec()) }; r3.PreStep(e); }
	CHECK_NEAR(Pay(r3, sc, gs), 0.f, 1e-6f);
}
