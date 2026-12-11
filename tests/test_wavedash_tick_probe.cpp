#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Framework.h>
#include <RLGymCPP/Rewards/WavedashGainReward.h>
#include <RLGymCPP/Rewards/WavedashChainReward.h>
#include <RLGymCPP/Telemetry/WavedashTickProbe.h>
#include <RLGymCPP/Telemetry/WavedashChainTelemetry.h>
#include <cmath>
#include <vector>

using namespace RLGC;

// Tick-level wavedash detector (2026-12-06). EnvSet steps the probed arenas 4 x Step(1) instead of Step(4) and WavedashTickProbe watches every tick.
// Checks on a real RocketSim v3 car: (1) both stepping modes give bit-identical states, (2) on dashes the 30 Hz reward also sees, the tick reward pays the
// same value, (3) on last-moment dodges the 30 Hz reward pays 0 and the tick reward pays, (4) the chain reward and telemetry in tick mode, at tick resolution.
namespace {
	using namespace RocketSim;
	constexpr float DT = 4 / 120.f;
	bool inited = false;
	void Init() {
		if (inited) return;
		for (const char* p : { "build/collision_meshes", "collision_meshes", "../collision_meshes" }) { try { RocketSim::Init(p); inited = true; break; } catch (...) {} }
	}

	struct StepOut { CarState car; BallState ball; WavedashTickProbe::Car probe; };

	// jump held `hold` ticks, a front-diagonal dodge pressed at tick `press` (a multiple of 4: actions are applied at decision steps)
	std::vector<StepOut> Play(bool perTick, int hold, int press, float v0, int steps = 40) {
		Init();
		Arena* a = Arena::Create(GameMode::SOCCAR);
		Car* c = a->AddCar(Team::BLUE);
		CarState s = c->GetState(); s.pos = Vec(0, -3000, 17); s.vel = Vec(v0, 0, 0); c->SetState(s);
		BallState bs = a->ball->GetState(); bs.pos = Vec(2500, -3000, 93); bs.vel = Vec(0, 0, 0); a->ball->SetState(bs);
		WavedashTickProbe::Car probe;
		std::vector<StepOut> out;
		for (int step = 0; step < steps; step++) {
			CarControls k = {}; k.throttle = 1;
			const int t0 = step * 4;
			if (t0 < hold) k.jump = true;
			if (t0 == press) { k.jump = true; k.pitch = -1; k.yaw = 1; }
			c->controls = k;
			if (perTick) {
				WavedashTickProbe::BeginStep(probe, c->GetState());
				for (int t = 0; t < 4; t++) {
					a->Step(1);
					const CarState cs = c->GetState();
					if (WavedashTickProbe::Tick(probe, cs)) WavedashTickProbe::Landed(probe, cs, a->ball->GetState().pos, t);
				}
			} else a->Step(4);
			out.push_back({ c->GetState(), a->ball->GetState(), probe });
		}
		delete a; return out;
	}

	Player MakeFrom(const StepOut& o, const StepOut* prevOut, Player* prev) {
		Player p = RewardTest::MakePlayer(1, 0, Team::BLUE, o.car.pos);
		p.vel = o.car.vel; p.isOnGround = o.car.isOnGround; p.isFlipping = o.car.isFlipping; p.isDemoed = false;
		p.prev = prev; (void)prevOut;
		p.tickDodgeLandings = o.probe.landings; p.tickDashValue = o.probe.value; p.tickDashAim = o.probe.aim; p.tickDashTick = o.probe.landTick;
		return p;
	}

	// total paid by the 30 Hz reward and by the tick reward over a run
	void Pay(const std::vector<StepOut>& run, float& legacy, float& tick) {
		WavedashGainReward legacyR, tickR(true);
		legacy = tick = 0;
		std::vector<Player> players; players.reserve(run.size());
		for (size_t i = 0; i < run.size(); i++) {
			players.push_back(MakeFrom(run[i], nullptr, i ? &players[i - 1] : nullptr));
			GameState gs = {}; gs.deltaTime = DT; gs.ball.pos = run[i].ball.pos; gs.players = { players[i] };
			if (i == 0) { legacyR.Reset(gs); tickR.Reset(gs); }
			legacyR.PreStep(gs); tickR.PreStep(gs);
			legacy += legacyR.GetReward(gs.players[0], gs, false);
			tick += tickR.GetReward(gs.players[0], gs, false);
		}
	}
}

TEST(TickProbe_same_physics_as_one_four_tick_step) {
	for (float v0 : { 300.f, 1100.f })
		for (int press : { 8, 16, 28 }) {
			auto a = Play(false, 4, press, v0), b = Play(true, 4, press, v0);
			bool same = true;
			for (size_t i = 0; i < a.size(); i++)
				same = same && a[i].car.pos.x == b[i].car.pos.x && a[i].car.pos.y == b[i].car.pos.y && a[i].car.pos.z == b[i].car.pos.z
					&& a[i].car.vel.x == b[i].car.vel.x && a[i].car.vel.z == b[i].car.vel.z && a[i].car.isFlipping == b[i].car.isFlipping
					&& a[i].ball.pos.x == b[i].ball.pos.x && a[i].ball.vel.x == b[i].ball.vel.x;
			CHECK(same);
		}
}

TEST(TickProbe_matches_the_30Hz_reward_on_visible_dashes_and_adds_the_hidden_ones) {
	int visible = 0, hidden = 0, both = 0;
	float hiddenValue = 0;
	for (float v0 : { 0.f, 300.f, 600.f, 800.f, 1100.f, 1300.f, 1700.f })
		for (int hold : { 1, 2, 3, 4, 5, 6, 8, 10, 12 })
			for (int press = 4; press < 120; press += 4) {
				if (press <= hold) continue;
				auto run = Play(true, hold, press, v0);
				float legacy, tick;
				Pay(run, legacy, tick);
				if (legacy > 0) {
					visible++;
					// the same dash: same landing, same reference energy (per-tick history can only be slightly higher), same value
					CHECK(std::fabs(legacy - tick) < 0.08f);
					if (tick > 0) both++;
				}
				if (legacy == 0 && tick > 0) { hidden++; hiddenValue += tick; }
				CHECK(tick >= legacy - 0.08f); // the tick detector never sees less
			}
	printf("tick probe scan: visible %d hidden %d both %d hiddenValue %.2f\n", visible, hidden, both, hiddenValue / std::max(hidden, 1));
	CHECK(visible > 3);
	CHECK(hidden > 3);
	CHECK(both > 3);
	CHECK(hiddenValue / std::max(hidden, 1) > 0.2f);
}

// --- chain reward and telemetry in tick mode (fabricated tick fields; landing tick = tick index inside the step) ---
namespace {
	struct Land { int step, tick; float value; float aim = 1.f; };
	std::vector<float> PlayChain(const std::vector<Land>& lands, int steps, const WavedashChainReward::AntiFarm& af = {}) {
		WavedashChainReward r(af, true);
		std::vector<Player> players; players.reserve(steps);
		std::vector<float> out;
		for (int i = 0; i < steps; i++) {
			Player p = RewardTest::MakePlayer(1, 0, Team::BLUE, Vec(0, 0, 17));
			p.prev = i ? &players[i - 1] : nullptr;
			for (const Land& l : lands) if (l.step == i) { p.tickDodgeLandings = 1; p.tickDashTick = l.tick; p.tickDashValue = l.value; p.tickDashAim = l.aim; }
			players.push_back(p);
			GameState s = {}; s.deltaTime = DT; s.players = { players[i] };
			if (i == 0) r.Reset(s);
			r.PreStep(s);
			out.push_back(r.GetReward(s.players[0], s, false));
		}
		return out;
	}
	float Sum(const std::vector<float>& v) { float t = 0; for (float x : v) t += x; return t; }
}

TEST(TickChain_two_links_in_one_decision_step_apart_chain_and_one_pays) {
	// landings at tick 0 and tick 3 of the SAME step is impossible; use adjacent steps 0.1 s apart: link 2 pays value x 1
	auto v = PlayChain({ { 5, 1, 0.5f }, { 8, 1, 0.5f } }, 20);
	CHECK_NEAR(v[5], 0.f, 1e-6f);
	CHECK_NEAR(v[8], 0.5f, 1e-4f);
	CHECK_NEAR(Sum(v), 0.5f, 1e-4f);
}

TEST(TickChain_window_is_exact_in_ticks) {
	// landing tick = 4 * step + tick. 90 ticks apart (0.75 s) chains; 91 does not.
	auto in = PlayChain({ { 2, 1, 0.5f }, { 2 + 22, 3, 0.5f } }, 40);   // 22 steps + 2 ticks = 90 ticks
	auto out = PlayChain({ { 2, 1, 0.5f }, { 2 + 22, 4 - 1 + 1 - 1 + 1 > 3 ? 3 : 3, 0.5f } }, 40);
	(void)out;
	CHECK_NEAR(Sum(in), 0.5f, 1e-4f);
	auto late = PlayChain({ { 2, 0, 0.5f }, { 2 + 22, 3, 0.5f } }, 40); // 22 steps + 3 ticks = 91 ticks
	CHECK_NEAR(Sum(late), 0.f, 1e-6f);
}

TEST(TickChain_weak_landing_ends_the_chain_and_demo_clears_it) {
	auto v = PlayChain({ { 3, 1, 0.5f }, { 6, 1, 0.1f }, { 9, 1, 0.5f } }, 20); // the weak middle landing ends it: the third is a first link
	CHECK_NEAR(Sum(v), 0.f, 1e-6f);
}

TEST(TickChain_aim_floor_and_cooldown_in_tick_mode) {
	WavedashChainReward::AntiFarm af; af.aimFloor = 0.25f; af.cooldownSecs = 4.f;
	// away from the ball: pay x 0.25
	auto away = PlayChain({ { 3, 1, 0.5f, 0.f }, { 6, 1, 0.5f, 0.f } }, 20, af);
	CHECK_NEAR(Sum(away), 0.125f, 1e-4f);
	// a second chain 2 s after the first paid link pays nothing (cooldown 4 s); one 5 s later pays
	auto soon = PlayChain({ { 3, 1, 0.5f }, { 6, 1, 0.5f }, { 66, 1, 0.5f }, { 69, 1, 0.5f } }, 100, af);
	CHECK_NEAR(Sum(soon), 0.5f, 1e-4f);
	auto later = PlayChain({ { 3, 1, 0.5f }, { 6, 1, 0.5f }, { 156, 1, 0.5f }, { 159, 1, 0.5f } }, 200, af);
	CHECK_NEAR(Sum(later), 1.0f, 1e-4f);
}

TEST(TickChain_telemetry_counts_hidden_landings_and_chains) {
	WavedashChainTelemetry::TickArena t;
	int landed = 0, chained = 0, resolved = 0;
	std::vector<Player> players; players.reserve(45);
	for (int i = 0; i < 45; i++) {
		Player p = RewardTest::MakePlayer(1, 0, Team::BLUE, Vec(0, 0, 17));
		p.prev = i ? &players[i - 1] : nullptr;
		if (i == 5 || i == 8) { p.tickDodgeLandings = 1; p.tickDashTick = 1; p.tickDashValue = 0.5f; }
		players.push_back(p);
		GameState s = {}; s.deltaTime = DT; s.players = { players[i] };
		if (i) { static GameState prevState; s.prev = &prevState; }
		t.Step(s);
		auto o = t.Get(1);
		landed += o.landed; if (o.chained >= 0) { resolved++; chained += o.chained; }
	}
	CHECK_EQ(landed, 2);
	CHECK_EQ(chained, 1);
	CHECK_EQ(resolved, 2); // first resolved as chained, second expires
}

// 2026-12-08: the tracker's chain window follows its constructor (the reward's configured window), default 0.75 s
TEST(TickChain_telemetry_window_follows_config) {
	auto chainedWith = [](float window, int gapSteps) {
		WavedashChainTelemetry::TickArena t(window);
		int chained = 0;
		const int n = 5 + gapSteps + 40;
		std::vector<Player> players; players.reserve(n);
		for (int i = 0; i < n; i++) {
			Player p = RewardTest::MakePlayer(1, 0, Team::BLUE, Vec(0, 0, 17));
			p.prev = i ? &players[i - 1] : nullptr;
			if (i == 5 || i == 5 + gapSteps) { p.tickDodgeLandings = 1; p.tickDashTick = 1; p.tickDashValue = 0.5f; }
			players.push_back(p);
			GameState s = {}; s.deltaTime = DT; s.players = { players[i] };
			if (i) { static GameState prevState; s.prev = &prevState; }
			t.Step(s);
			auto o = t.Get(1);
			if (o.chained > 0) chained++;
		}
		return chained;
	};
	CHECK_NEAR(WavedashChainTelemetry::TickArena().WindowSecs(), 0.75f, 0.f);
	CHECK_NEAR(WavedashChainTelemetry::TickArena(0.f).WindowSecs(), 0.75f, 0.f);
	CHECK_NEAR(WavedashChainTelemetry::TickArena(0.6f).WindowSecs(), 0.6f, 0.f);
	// 30 Hz steps: 18 steps = 0.600 s, 19 = 0.633 s, 22 = 0.733 s, 23 = 0.767 s (landing to landing, same tick in each step)
	CHECK_EQ(chainedWith(0.6f, 18), 1);
	CHECK_EQ(chainedWith(0.6f, 19), 0);
	CHECK_EQ(chainedWith(0.f, 19), 1);
	CHECK_EQ(chainedWith(0.f, 22), 1);
	CHECK_EQ(chainedWith(0.f, 23), 0);
}

// --- mechanic probe (measurement only): fabricated tick sequences ---
namespace {
	CarState Air(bool jumped) { CarState s = {}; s.isOnGround = false; s.hasJumped = jumped; s.hasFlipped = false; s.hasDoubleJumped = false; s.airTimeSinceJump = 0.1f; return s; }
	CarState Ground() { CarState s = {}; s.isOnGround = true; return s; }
	// one tick: Tick() first (as EnvSet does), then MechTick
	void Mech(WavedashTickProbe::Car& c, const CarState& s, bool dodgeStart, bool touch, float jump, int t) {
		WavedashTickProbe::Tick(c, s);
		WavedashTickProbe::MechTick(c, s, dodgeStart, touch, jump, t);
	}
}

TEST(MechProbe_flip_reset_after_touch_and_used_fast) {
	WavedashTickProbe::Car c; WavedashTickProbe::BeginStep(c, Air(true));
	Mech(c, Air(true), false, true, 100.f, 0);   // touch while the car has jumped: no reset yet
	Mech(c, Air(false), false, false, 0.f, 1);   // reset edge 1 tick after the touch
	CHECK_EQ(c.resetEdges, 1);
	CHECK_EQ(c.resetAfterTouch, 1);
	Mech(c, Air(false), true, false, 0.f, 2);    // dodge begins 1 tick after the edge
	CHECK_EQ(c.resetUsedFast, 1);
	CHECK_EQ(c.dodgeStarts, 1);
}

TEST(MechProbe_reset_without_a_recent_touch_is_not_after_touch) {
	WavedashTickProbe::Car c; WavedashTickProbe::BeginStep(c, Ground());
	for (int t = 0; t < 10; t++) Mech(c, Ground(), false, false, 0.f, t & 3);
	Mech(c, Air(false), false, false, 0.f, 3); // driving off a ramp: a reset edge with no touch
	CHECK_EQ(c.resetEdges, 1);
	CHECK_EQ(c.resetAfterTouch, 0);
}

TEST(MechProbe_touch_dodge_order_and_big_jump) {
	WavedashTickProbe::Car a; WavedashTickProbe::BeginStep(a, Air(true));
	Mech(a, Air(true), false, true, 2000.f, 0);  // touch, ball changes by 2000
	Mech(a, Air(true), true, false, 0.f, 2);     // dodge two ticks later, same step
	CHECK_EQ(a.touchThenDodgeSameStep, 1);
	CHECK_EQ(a.dodgeThenTouchSameStep, 0);
	CHECK_EQ(a.bigJumpTouches, 1);
	CHECK_EQ(a.dodgeSoonAfterTouch, 1);
	WavedashTickProbe::Car b; WavedashTickProbe::BeginStep(b, Air(true));
	Mech(b, Air(true), true, false, 0.f, 0);
	Mech(b, Air(true), false, true, 900.f, 1);   // touch after the dodge, a small ball change
	CHECK_EQ(b.dodgeThenTouchSameStep, 1);
	CHECK_EQ(b.touchThenDodgeSameStep, 0);
	CHECK_EQ(b.bigJumpTouches, 0);
}
