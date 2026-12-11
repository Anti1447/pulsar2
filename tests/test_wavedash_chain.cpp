#include "TestFramework.h"
#include "RewardTestUtil.h"

#include <RLGymCPP/Rewards/WavedashChainReward.h>
#include <RLGymCPP/Telemetry/WavedashChainTelemetry.h>
#include <cmath>
#include <cstdio>
#include <tuple>
#include <vector>

using namespace RLGC;

// WavedashChainReward (draft). Fabricated tick-4 sequences for the chain rules, then a real RocketSim v3 car for what is physically
// reachable. The engine cases need build/collision_meshes (run from the repo root).

namespace {
	constexpr float DT = 4 / 120.f;

	struct Frame { Vec pos, vel; bool ground, flipping, demoed = false; };
	Frame Ground(float speed) { return { Vec(0, 0, 17), Vec(0, speed, 0), true, false }; }
	Frame Dodge(float speed) { return { Vec(0, 0, 40), Vec(0, speed, 0), false, true }; }
	void Repeat(std::vector<Frame>& v, Frame f, int n) { for (int i = 0; i < n; i++) v.push_back(f); }
	// one dash landing `steps` decision steps after the previous landing
	void Dash(std::vector<Frame>& v, float from, float to, int steps) { Repeat(v, Ground(from), steps - 2); v.push_back(Dodge(to)); v.push_back(Ground(to)); }

	std::vector<float> Play(const std::vector<Frame>& frames, float windowSecs = 0) {
		WavedashChainReward reward(WavedashChainReward::AntiFarm(), false, windowSecs);
		std::vector<Player> players;
		for (const Frame& f : frames) {
			Player p = RewardTest::MakePlayer(1, 0, Team::BLUE, f.pos);
			p.vel = f.vel; p.isOnGround = f.ground; p.isFlipping = f.flipping; p.isDemoed = f.demoed;
			players.push_back(p);
		}
		std::vector<float> out;
		for (size_t i = 0; i < players.size(); i++) {
			players[i].prev = i ? &players[i - 1] : nullptr;
			GameState s = {};
			s.deltaTime = DT;
			s.ball.pos = Vec(0, -3000, 93); // behind: no aim bonus
			s.players = { players[i] };
			if (i == 0) reward.Reset(s);
			reward.PreStep(s);
			out.push_back(reward.GetReward(s.players[0], s, false));
		}
		return out;
	}
	float Total(const std::vector<float>& v) { float t = 0; for (float x : v) t += x; return t; }
}

TEST(WavedashChain_a_single_dash_pays_nothing) {
	std::vector<Frame> f;
	Repeat(f, Ground(800), 5);
	Dash(f, 800, 1100, 6);
	Repeat(f, Ground(1100), 10);
	CHECK_NEAR(Total(Play(f)), 0.f, 0.f);
}

TEST(WavedashChain_later_links_pay_more_and_the_multiplier_caps) {
	std::vector<Frame> f;
	Repeat(f, Ground(500), 5);
	float speed = 500;
	std::vector<size_t> landings;
	for (int i = 0; i < 5; i++) { Dash(f, speed, speed + 250, 8); speed += 250; landings.push_back(f.size() - 1); }
	auto v = Play(f);
	const float expected[] = { 0.f, 0.5f, 1.0f, 1.5f, 1.5f };
	for (int i = 0; i < 5; i++) CHECK_NEAR(v[landings[i]], expected[i], 0.02f);
	CHECK_NEAR(Total(v), 4.5f, 0.05f);
}

TEST(WavedashChain_window_boundary) {
	// landing to landing: 22 steps = 0.733 s chains, 23 steps = 0.767 s does not
	for (auto [steps, paid] : { std::pair<int, bool>{ 22, true }, std::pair<int, bool>{ 23, false } }) {
		std::vector<Frame> f;
		Repeat(f, Ground(800), 5);
		Dash(f, 800, 1100, 6);
		Dash(f, 1100, 1400, steps);
		CHECK_NEAR(Total(Play(f)), paid ? 0.6f : 0.f, 0.02f);
	}
}

TEST(WavedashChain_configurable_window) {
	// default (omitted or <= 0) stays 0.75 s
	CHECK_NEAR(WavedashChainReward().WindowSecs(), 0.75f, 0.f);
	CHECK_NEAR(WavedashChainReward(WavedashChainReward::AntiFarm(), true).WindowSecs(), 0.75f, 0.f);
	CHECK_NEAR(WavedashChainReward(WavedashChainReward::AntiFarm(), true, 0.f).WindowSecs(), 0.75f, 0.f);
	CHECK_NEAR(WavedashChainReward(WavedashChainReward::AntiFarm(), true, 0.6f).WindowSecs(), 0.6f, 0.f);
	// 0.6 s at 30 Hz: 18 steps = 0.600 s chains, 19 steps = 0.633 s does not; 22 steps (0.733 s) chains only under the default
	for (auto [steps, window, paid] : { std::tuple<int, float, bool>{ 18, 0.6f, true }, std::tuple<int, float, bool>{ 19, 0.6f, false },
	                                    std::tuple<int, float, bool>{ 22, 0.6f, false }, std::tuple<int, float, bool>{ 22, 0.f, true } }) {
		std::vector<Frame> f;
		Repeat(f, Ground(800), 5);
		Dash(f, 800, 1100, 6);
		Dash(f, 1100, 1400, steps);
		CHECK_NEAR(Total(Play(f, window)), paid ? 0.6f : 0.f, 0.02f);
	}
}

TEST(WavedashChain_a_weak_dash_ends_the_chain) {
	std::vector<Frame> f;
	Repeat(f, Ground(800), 5);
	Dash(f, 800, 1100, 6);
	Dash(f, 1100, 1150, 6); // +50: below MIN_VALUE
	Dash(f, 1150, 1450, 6); // a new first link
	CHECK_NEAR(Total(Play(f)), 0.f, 0.f);
	std::vector<Frame> g = f;
	Dash(g, 1450, 1750, 6);
	CHECK_NEAR(Total(Play(g)), 0.6f, 0.02f);
}

TEST(WavedashChain_brake_and_redash_loop_pays_nothing) {
	std::vector<Frame> f;
	for (int cycle = 0; cycle < 20; cycle++) {
		Repeat(f, Ground(1600), 2);
		Repeat(f, Ground(1100), 4);
		Dash(f, 1100, 1600, 3); // only back to where it was
	}
	CHECK_NEAR(Total(Play(f)), 0.f, 1e-6f);
}

TEST(WavedashChain_a_demo_clears_the_chain) {
	std::vector<Frame> f;
	Repeat(f, Ground(800), 5);
	Dash(f, 800, 1100, 6);
	Frame dead = Ground(0); dead.demoed = true;
	f.push_back(dead);
	Repeat(f, Ground(800), 2);
	Dash(f, 800, 1100, 4);
	CHECK_NEAR(Total(Play(f)), 0.f, 0.f);
}

namespace {
	struct Counts { int landed = 0, productive = 0, chained = 0, unchained = 0, pChained = 0, pUnchained = 0; };
	Counts Measure(const std::vector<Frame>& frames) {
		WavedashChainTelemetry::Arena arena;
		std::vector<Player> players; players.reserve(frames.size());
		std::vector<GameState> states(frames.size());
		for (const Frame& f : frames) {
			Player p = RewardTest::MakePlayer(1, 0, Team::BLUE, f.pos);
			p.vel = f.vel; p.isOnGround = f.ground; p.isFlipping = f.flipping; p.isDemoed = f.demoed;
			players.push_back(p);
		}
		Counts c;
		for (size_t i = 0; i < players.size(); i++) {
			players[i].prev = i ? &players[i - 1] : nullptr;
			GameState& s = states[i];
			s.deltaTime = DT; s.ball.pos = Vec(0, -3000, 93); s.players = { players[i] }; s.prev = i ? &states[i - 1] : nullptr;
			arena.Step(s);
			const auto o = arena.Get(1);
			c.landed += o.landed; c.productive += o.productive;
			c.chained += o.chained == 1; c.unchained += o.chained == 0;
			c.pChained += o.productiveChained == 1; c.pUnchained += o.productiveChained == 0;
		}
		return c;
	}
}

TEST(WavedashChainTelemetry_counts_dashes_and_the_share_that_chain) {
	std::vector<Frame> f;
	Repeat(f, Ground(800), 5);
	Dash(f, 800, 1100, 6);   // A: followed by B in time
	Dash(f, 1100, 1400, 10); // B: followed by C, a weak dash: chains as a wavedash, not as a productive one
	Dash(f, 1400, 1420, 10); // C: weak, nothing follows in time
	Dash(f, 1420, 1720, 40); // D: nothing follows
	Repeat(f, Ground(1720), 40);
	const Counts c = Measure(f);
	CHECK_EQ(c.landed, 4);
	CHECK_EQ(c.productive, 3);
	CHECK_EQ(c.chained, 2);    // A, B
	CHECK_EQ(c.unchained, 2);  // C, D
	CHECK_EQ(c.pChained, 1);   // A
	CHECK_EQ(c.pUnchained, 2); // B, D
}

TEST(WavedashChainTelemetry_window_boundary_and_demo) {
	for (auto [steps, chains] : { std::pair<int, int>{ 22, 1 }, std::pair<int, int>{ 23, 0 } }) {
		std::vector<Frame> f;
		Repeat(f, Ground(800), 5);
		Dash(f, 800, 1100, 6);
		Dash(f, 1100, 1400, steps);
		CHECK_EQ(Measure(f).chained, chains);
	}
	std::vector<Frame> f;
	Repeat(f, Ground(800), 5);
	Dash(f, 800, 1100, 6);
	Frame dead = Ground(0); dead.demoed = true;
	f.push_back(dead);
	const Counts c = Measure(f);
	CHECK_EQ(c.unchained, 1);
	CHECK_EQ(c.chained, 0);
}

namespace {
	// The farm loop: from 600 uu/s, four quick dashes up to 2000, brake, wait out the 1 s reference, repeat
	std::vector<Frame> FarmLoop(int cycles) {
		std::vector<Frame> f;
		for (int i = 0; i < cycles; i++) {
			Repeat(f, Ground(600), 35);
			float speed = 600;
			for (int d = 0; d < 4; d++) { Dash(f, speed, speed + 350, 7); speed += 350; }
		}
		return f;
	}
	// total pay for a frame list. ballAhead: the car drives at the ball; touchAt: frames on which it touches it
	float Pay(const WavedashChainReward::AntiFarm& anti, const std::vector<Frame>& frames, bool ballAhead, std::vector<size_t> touchAt = {}) {
		WavedashChainReward reward(anti);
		std::vector<Player> players; players.reserve(frames.size());
		for (const Frame& f : frames) {
			Player p = RewardTest::MakePlayer(1, 0, Team::BLUE, f.pos);
			p.vel = f.vel; p.isOnGround = f.ground; p.isFlipping = f.flipping; p.isDemoed = f.demoed;
			players.push_back(p);
		}
		for (size_t t : touchAt) players[t].ballTouchedStep = true;
		float total = 0;
		for (size_t i = 0; i < players.size(); i++) {
			players[i].prev = i ? &players[i - 1] : nullptr;
			GameState s = {};
			s.deltaTime = DT; s.ball.pos = Vec(0, ballAhead ? 8000.f : -8000.f, 17); s.players = { players[i] };
			if (i == 0) reward.Reset(s);
			reward.PreStep(s);
			total += reward.GetReward(s.players[0], s, false);
		}
		return total;
	}
	using Anti = WavedashChainReward::AntiFarm;
	Anti Cooldown(float secs) { Anti a; a.cooldownSecs = secs; return a; }
	Anti Aim(float floor) { Anti a; a.aimFloor = floor; return a; }
	Anti Touch(float secs) { Anti a; a.touchWindowSecs = secs; return a; }
	Anti Budget(float units, float refill) { Anti a; a.budget = units; a.refillPerSec = refill; return a; }
}

TEST(WavedashChain_antifarm_rates_on_the_scripted_farm_loop) {
	const std::vector<Frame> loop = FarmLoop(30);
	const float secs = loop.size() * DT;
	Anti combo = Aim(0.25f); combo.cooldownSecs = 4;
	struct Row { const char* name; Anti anti; };
	for (const Row& r : { Row{ "none", Anti() }, Row{ "cooldown 4 s", Cooldown(4) }, Row{ "cooldown 8 s", Cooldown(8) }, Row{ "aim floor 0.25", Aim(0.25f) },
			Row{ "aim floor 0", Aim(0) }, Row{ "touch within 2 s", Touch(2) }, Row{ "budget 6, 0.5/s", Budget(6, 0.5f) }, Row{ "aim 0.25 + cooldown 4", combo } })
		printf("  farm %-24s away from ball %.2f units/s | at ball, never touching %.2f units/s\n", r.name, Pay(r.anti, loop, false) / secs, Pay(r.anti, loop, true) / secs);
	const float base = Pay(Anti(), loop, false);
	CHECK(base / secs > 1.5f);
	CHECK(Pay(Cooldown(4), loop, false) < base * 0.55f);
	CHECK(Pay(Cooldown(8), loop, false) < base * 0.30f);
	CHECK_NEAR(Pay(Aim(0), loop, false), 0.f, 0.f);
	CHECK(Pay(Aim(0.25f), loop, false) < base * 0.3f);
	CHECK_NEAR(Pay(Touch(2), loop, true), 0.f, 0.f);
	CHECK(Pay(Budget(6, 0.5f), loop, false) <= 6 + 0.5f * secs + 0.01f);
}

TEST(WavedashChain_antifarm_what_a_useful_chain_keeps) {
	// one chain at the ball, touching it right after the last link
	const std::vector<Frame> base = FarmLoop(1);
	std::vector<Frame> f = base;
	Repeat(f, Ground(2000), 10);
	const std::vector<size_t> touch = { base.size() + 5 };
	const float full = Pay(Anti(), f, true, touch);
	CHECK(full > 3.f);
	CHECK_NEAR(Pay(Cooldown(8), f, true, touch), full, 1e-5f);
	CHECK_NEAR(Pay(Aim(0), f, true, touch), full, 0.01f);
	CHECK_NEAR(Pay(Touch(2), f, true, touch), full, 1e-5f);
	CHECK_NEAR(Pay(Touch(2), f, true), 0.f, 0.f);
}

TEST(WavedashChain_antifarm_touch_window_expires) {
	const std::vector<Frame> base = FarmLoop(1);
	std::vector<Frame> f = base;
	Repeat(f, Ground(2000), 80);
	CHECK(Pay(Touch(2), f, true, { base.size() + 55 }) > 3.f); // 1.87 s after the last link
	CHECK_NEAR(Pay(Touch(2), f, true, { base.size() + 65 }), 0.f, 0.f); // 2.2 s
}

namespace {
	using namespace RocketSim;

	struct Periodic { bool wall; float v0; int period, dodgeAt, pitch, roll, dodgePitch, dodgeYaw; bool boost; int tiltTicks = 1000; };
	struct Result { float paid = 0; int payments = 0, links = 0; float startSpeed = 0, topSpeed = 0, gainPaid = 0; };

	// Repeats one input pattern (jump 4 ticks, tilt, dodge) on a real car and scores it at tickSkip 4
	Result Drive(const Periodic& p, float seconds = 4.f) {
		static bool inited = false;
		if (!inited) {
			for (const char* path : { "build/collision_meshes", "collision_meshes", "../collision_meshes" }) {
				try { RocketSim::Init(path); inited = true; break; } catch (...) {}
			}
		}
		Arena* arena = Arena::Create(GameMode::SOCCAR);
		Car* car = arena->AddCar(Team::BLUE);
		CarState s = car->GetState(); s.boost = 100;
		if (p.wall) {
			s.pos = Vec(4096 - 17, -3500, 600); s.vel = Vec(0, p.v0, 0);
			s.rotMat.forward = Vec(0, 1, 0); s.rotMat.up = Vec(-1, 0, 0); s.rotMat.right = Vec(0, 0, -1);
		} else {
			s.pos = Vec(2500, -4500, 17); s.vel = Vec(0, p.v0, 0); s.rotMat = Angle(1.5707963f, 0, 0).ToRotMat();
		}
		car->SetState(s);
		for (int t = 0; t < 8; t++) { CarControls c = {}; c.throttle = 1; car->controls = c; arena->Step(1); }

		const int total = (int)(seconds * 120);
		std::vector<Player> history; history.reserve(total / 4 + 2);
		auto snapshot = [&]() {
			Player q = {};
			static_cast<CarState&>(q) = car->GetState();
			q.carId = 1; q.index = 0; q.team = Team::BLUE;
			q.prev = history.empty() ? nullptr : &history.back();
			history.push_back(q);
		};
		snapshot();
		WavedashChainReward chain;
		WavedashGainReward single;
		GameState gs = {}; gs.deltaTime = DT; gs.ball.pos = Vec(0, 0, 93);
		gs.players = { history.back() };
		chain.Reset(gs); single.Reset(gs);

		Result r; r.startSpeed = car->GetState().vel.Length();
		for (int t = 0; t < total; t++) {
			const int k = t % p.period;
			CarControls c = {}; c.throttle = 1;
			if (k < 4) c.jump = true;
			if (k >= 4 && k < RS_MIN(p.dodgeAt, 4 + p.tiltTicks)) { c.pitch = (float)p.pitch; c.roll = (float)p.roll; c.boost = p.boost; }
			if (k >= p.dodgeAt && k < p.dodgeAt + 4) { c.jump = true; c.pitch = (float)p.dodgePitch; c.yaw = (float)p.dodgeYaw; }
			car->controls = c;
			arena->Step(1);
			if (t % 4 != 3) continue;
			snapshot();
			gs.players = { history.back() };
			chain.PreStep(gs); single.PreStep(gs);
			const float pay = chain.GetReward(gs.players[0], gs, false);
			r.gainPaid += single.GetReward(gs.players[0], gs, false);
			if (pay > 0) { r.paid += pay; r.payments++; }
			r.links = RS_MAX(r.links, chain.Links(1));
			r.topSpeed = RS_MAX(r.topSpeed, car->GetState().vel.Length());
		}
		delete arena;
		return r;
	}
}

TEST(WavedashChain_engine_wall_chain_is_reachable_and_paid) {
	Result r = Drive({ true, 500, 20, 8, 0, -1, -1, -1, true });
	printf("  wall: links %d paid %.2f in %d payments, speed %.0f -> %.0f\n", r.links, r.paid, r.payments, r.startSpeed, r.topSpeed);
	CHECK(r.links >= 3);
	CHECK(r.payments >= 2);
	CHECK(r.paid > 1.5f);
	CHECK(r.topSpeed > r.startSpeed + 1000.f);
	CHECK(r.paid < 12.f); // the speed limit ends it: it cannot keep paying for 4 s of the same input
}

TEST(WavedashChain_engine_floor_chain_is_reachable) {
	Result r = Drive({ false, 500, 32, 16, 1, 0, -1, -1, false });
	printf("  floor: links %d paid %.2f in %d payments, speed %.0f -> %.0f\n", r.links, r.paid, r.payments, r.startSpeed, r.topSpeed);
	CHECK(r.links >= 3);
	CHECK(r.payments >= 2);
}

TEST(WavedashChain_engine_ordinary_spaced_dashes_do_not_chain) {
	// one floor wavedash every 1.2 s (jump, short boost, late dodge), over several timings: WavedashGain pays some, the chain reward none
	float bestSingle = 0;
	for (int dodgeAt : { 100, 104, 108, 112 })
		for (int yaw : { -1, 0, 1 })
			for (float v0 : { 500.f, 1000.f }) {
				Result r = Drive({ false, v0, 144, dodgeAt, 0, 0, -1, yaw, true, 24 });
				bestSingle = RS_MAX(bestSingle, r.gainPaid);
				CHECK_NEAR(r.paid, 0.f, 0.f);
			}
	printf("  spaced: best WavedashGain total %.2f\n", bestSingle);
	CHECK(bestSingle > 0.5f);
}
