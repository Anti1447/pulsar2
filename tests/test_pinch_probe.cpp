#include "TestFramework.h"
#include <RLGymCPP/Framework.h>
#include <RLGymCPP/Telemetry/WavedashTickProbe.h>

using namespace RLGC;
namespace P = WavedashTickProbe;

// Pinch probe (2026-12-06, measurement only): surface labels, heading toward the opponent net, and the pair crediting rules.
namespace {
	// Mimics EnvSet's per-tick calls for a fabricated touch. `ticks` is advanced the way Tick() does before MechTick/PinchTick.
	void FakeTouch(P::Car& c, float jump, const BallState& ball, bool blue) {
		c.ticks++;
		CarState s; s.pos = Vec(0, 0, 17);
		P::MechTick(c, s, false, true, jump, 0);
		P::PinchTick(c, true, jump, ball, blue);
	}
	void Idle(P::Car& c) { c.ticks++; }
}

TEST(PinchSurfaceLabels) {
	CHECK_EQ(P::Surface(Vec(0, 0, 93)), (int)P::SURF_GROUND);
	CHECK_EQ(P::Surface(Vec(0, 0, 800)), (int)P::SURF_AIR);
	CHECK_EQ(P::Surface(Vec(4050, 0, 600)), (int)P::SURF_SIDE_WALL);
	CHECK_EQ(P::Surface(Vec(-4050, -1000, 93)), (int)P::SURF_SIDE_WALL);
	CHECK_EQ(P::Surface(Vec(1500, 5050, 500)), (int)P::SURF_BACK_WALL);
	CHECK_EQ(P::Surface(Vec(0, 0, 1990)), (int)P::SURF_CEILING);
	CHECK_EQ(P::Surface(Vec(3700, 4800, 300)), (int)P::SURF_CORNER);
	CHECK_EQ(P::Surface(Vec(-3700, -4800, 300)), (int)P::SURF_CORNER);
}

TEST(PinchTowardOpponentNet) {
	CHECK(P::TowardOpponentNet(Vec(0, 2000, 93), Vec(0, 2500, 0), true));      // blue shooting at +y
	CHECK(!P::TowardOpponentNet(Vec(0, 2000, 93), Vec(0, 2500, 0), false));    // orange attacks -y
	CHECK(P::TowardOpponentNet(Vec(0, -2000, 93), Vec(0, -2500, 0), false));
	CHECK(!P::TowardOpponentNet(Vec(0, 2000, 93), Vec(0, -2500, 0), true));    // away
	CHECK(!P::TowardOpponentNet(Vec(0, 2000, 93), Vec(2500, 600, 0), true));   // misses the mouth wide
	CHECK(P::TowardOpponentNet(Vec(0, 2000, 93), Vec(300, 2500, 0), true));    // 3120/2500*300 = 374 off centre
}

TEST(PinchOwnCountsAndGood) {
	P::Car c; c.init = true;
	BallState ball; ball.pos = Vec(0, 3000, 93);
	ball.vel = Vec(0, 2600, 0);
	Idle(c); FakeTouch(c, 1000.f, ball, true);           // below the pinch threshold: only the 1000 tail counts
	CHECK_EQ(c.pinches, 0); CHECK_EQ(c.jump1000, 1);
	Idle(c); FakeTouch(c, 1600.f, ball, true);           // pinch on the ground, fast and toward the net: good
	CHECK_EQ(c.pinches, 1); CHECK_EQ(c.pinchSurf[P::SURF_GROUND], 1); CHECK_EQ(c.goodPinches, 1); CHECK_EQ(c.pinchTowardNet, 1);
	ball.vel = Vec(0, 1800, 0);
	Idle(c); FakeTouch(c, 2600.f, ball, true);           // pinch, toward the net but slow: not good
	CHECK_EQ(c.pinches, 2); CHECK_EQ(c.goodPinches, 1); CHECK_EQ(c.jump2500, 1);
	ball.vel = Vec(0, -2600, 0);
	Idle(c); FakeTouch(c, 1600.f, ball, true);           // fast but toward our own net: not good
	CHECK_EQ(c.pinches, 3); CHECK_EQ(c.goodPinches, 1); CHECK_NEAR(c.pinchMaxSpeed, 2600.f, 1e-3f);
}

TEST(PinchPairCrediting) {
	// teammate touches 2 ticks apart (pinch on the second): both credited once; 3 ticks apart: no pair
	P::Car a, b; a.init = b.init = true;
	BallState ball; ball.vel = Vec(0, 100, 0);
	Idle(a); Idle(b); FakeTouch(b, 1700.f, ball, true);     // b touches at tick 1
	Idle(a); Idle(b);
	FakeTouch(a, 300.f, ball, true);                        // a touches at tick 3 (two ticks later)
	P::PinchPair(a, b, true, a.lastTouchJump);
	CHECK_EQ(a.teamTouches, 1); CHECK_EQ(b.teamTouches, 1); CHECK_EQ(a.teamPinches, 1); CHECK_EQ(b.teamPinches, 1);
	P::Car c, d; c.init = d.init = true;
	Idle(c); Idle(d); FakeTouch(d, 1700.f, ball, true);
	Idle(c); Idle(d); Idle(c); Idle(d); Idle(c); Idle(d);
	FakeTouch(c, 300.f, ball, true);                        // three ticks later: too far
	P::PinchPair(c, d, true, c.lastTouchJump);
	CHECK_EQ(c.teamTouches, 0); CHECK_EQ(d.teamTouches, 0);
	// opponent 50/50 on the SAME tick: each car's own pass credits itself once
	P::Car e, f; e.init = f.init = true;
	Idle(e); Idle(f); FakeTouch(e, 200.f, ball, true); FakeTouch(f, 200.f, ball, false);
	P::PinchPair(e, f, false, e.lastTouchJump); P::PinchPair(f, e, false, f.lastTouchJump);
	CHECK_EQ(e.squeezeTouches, 1); CHECK_EQ(f.squeezeTouches, 1); CHECK_EQ(e.squeezePinches, 0);
}

// Real engine: two BLUE teammates and an orange car all drive into a ball from different sides; replays EnvSet's per-tick probe calls.
#include <vector>
namespace {
	using namespace RocketSim;
	struct Tally { int teamTouches = 0, squeezeTouches = 0, touches = 0; };
	Tally RunTrio(float blue2Delay, bool orangeToo, float offset) {
		static bool inited = false;
		if (!inited) { for (const char* p : { "build/collision_meshes", "collision_meshes" }) { try { RocketSim::Init(p); inited = true; break; } catch (...) {} } }
		Arena* a = Arena::Create(GameMode::SOCCAR);
		Car* b1 = a->AddCar(Team::BLUE); Car* b2 = a->AddCar(Team::BLUE); Car* o = orangeToo ? a->AddCar(Team::ORANGE) : nullptr;
		BallState bs = a->ball->GetState(); bs.pos = Vec(0, 0, 93); bs.vel = Vec(0, 0, 0); a->ball->SetState(bs);
		auto place = [&](Car* c, Vec p, Vec v) { CarState s = c->GetState(); s.pos = p; s.vel = v; s.rotMat = RotMat(); c->SetState(s); };
		place(b1, Vec(-1200, 0, 17), Vec(1400, 0, 0));
		place(b2, Vec(0, -1200 - blue2Delay * 1400.f / 120.f, 17), Vec(0, 1400, 0)); // perpendicular approach, `blue2Delay` ticks behind
		{ CarState s = b2->GetState(); s.rotMat = RotMat(Vec(0, 1, 0), Vec(-1, 0, 0), Vec(0, 0, 1)); b2->SetState(s); }
		if (o) place(o, Vec(1200, 0, 17), Vec(-1400, 0, 0));
		// orient: car forward is +x already for b1/b2; orange faces -x
		if (o) { CarState s = o->GetState(); s.rotMat = RotMat(Vec(-1, 0, 0), Vec(0, -1, 0), Vec(0, 0, 1)); o->SetState(s); }
		std::vector<WavedashTickProbe::Car> probe(a->_cars.size());
		{ auto it = a->_cars.begin(); for (size_t i = 0; i < probe.size(); i++, it++) P::BeginStep(probe[i], (*it)->GetState()); }
		Tally t;
		Vec ballVelBefore = a->ball->GetState().vel;
		for (int tick = 0; tick < 240; tick++) {
			for (Car* c : a->_cars) { CarControls k = {}; k.throttle = 1; c->controls = k; }
			a->Step(1);
			const BallState bn = a->ball->GetState();
			const float jump = (bn.vel - ballVelBefore).Length(); ballVelBefore = bn.vel;
			auto it = a->_cars.begin();
			for (size_t i = 0; i < probe.size(); i++, it++) {
				const CarState cs = (*it)->GetState();
				const bool wasF = probe[i].flipping;
				P::Tick(probe[i], cs);
				const bool touch = (*it)->_ballHitInfo.isValid && (*it)->_ballHitInfo.tickCountWhenHit == a->tickCount - 1;
				P::MechTick(probe[i], cs, cs.isFlipping && !wasF && !cs.isOnGround, touch, jump, tick);
				P::PinchTick(probe[i], touch, jump, bn, (*it)->team == Team::BLUE);
			}
			auto ia = a->_cars.begin();
			for (size_t i = 0; i < probe.size(); i++, ia++) {
				if (probe[i].lastTouch != probe[i].ticks - 1) continue;
				auto ib = a->_cars.begin();
				for (size_t j = 0; j < probe.size(); j++, ib++) if (j != i) P::PinchPair(probe[i], probe[j], (*ia)->team == (*ib)->team, probe[i].lastTouchJump);
			}
		}
		for (auto& p : probe) { t.teamTouches += p.teamTouches; t.squeezeTouches += p.squeezeTouches; t.touches += p.touches; }
		delete a; return t;
	}
}

TEST(PinchPairRealEngineTeammates) {
	int teamSeen = 0, runs = 0;
	for (float d : { -3.f, -2.f, -1.f, 0.f, 1.f, 2.f, 3.f }) { // teammate arrives d ticks after the first, side by side
		const Tally t = RunTrio(d, false, 0.f);
		runs++; if (t.teamTouches > 0) teamSeen++;
		printf("  teammate delay %.0f ticks: touches %d teamTouches(sum of both cars) %d\n", d, t.touches, t.teamTouches);
	}
	CHECK(teamSeen >= 2); // near-simultaneous teammate touches must be seen by the pair logic
	const Tally s = RunTrio(0.f, true, 400.f); // blue pair far apart, orange head-on at y=0
	printf("  orange head-on: touches %d squeezeTouches %d\n", s.touches, s.squeezeTouches);
	CHECK(s.squeezeTouches >= 1);
}

TEST(PinchSqueezeSplitAndWideTeamWindow) {
	BallState ball; ball.pos = Vec(0, 3000, 93); ball.vel = Vec(0, 2600, 0);
	// opponent touches 2 ticks after a good ground pinch: the pinch is squeezed, once, even if the opponent touches again
	P::Car a, o; a.init = o.init = true;
	Idle(a); Idle(o); FakeTouch(a, 1700.f, ball, true);
	Idle(a); Idle(o); Idle(a); Idle(o);
	FakeTouch(o, 300.f, ball, false);
	P::PinchPair(o, a, false, o.lastTouchJump);
	CHECK_EQ(a.pinches, 1); CHECK_EQ(a.sqzOwnPinches, 1); CHECK_EQ(a.sqzOwnGood, 1); CHECK_EQ(a.sqzOwnSurf[P::SURF_GROUND], 1); CHECK_EQ(o.sqzOwnPinches, 0);
	Idle(a); Idle(o); FakeTouch(o, 300.f, ball, false); P::PinchPair(o, a, false, o.lastTouchJump); // a's touch is 3 ticks old: no second credit
	CHECK_EQ(a.sqzOwnPinches, 1);
	// teammates 4 ticks apart: seen by the 4-tick window, not by the 2-tick one
	P::Car b, c; b.init = c.init = true;
	Idle(b); Idle(c); FakeTouch(b, 1700.f, ball, true);
	for (int i = 0; i < 4; i++) { Idle(b); Idle(c); }
	FakeTouch(c, 300.f, ball, true);
	P::PinchPair(c, b, true, c.lastTouchJump);
	CHECK_EQ(c.teamTouches, 0); CHECK_EQ(c.teamTouches4, 1); CHECK_EQ(b.teamTouches4, 1); CHECK_EQ(c.teamPinches4, 1);
}
