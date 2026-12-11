#include "TestFramework.h"

#include <RLGymCPP/Rumble/RumbleSim.h>
#include <cmath>
#include <cstdio>

// Engine-grounded checks of the Rumble power-up layer (docs/RUMBLE_SIM.md). Every scene runs on a REAL
// RocketSim v3 arena and, where it matters, against the same scene WITHOUT the item, so each check says
// "the item changed what the engine did", not just "the code ran". Numbers in Config are estimates; these
// tests check behaviour, not calibration. Run from the repo root (needs build/collision_meshes).

namespace {
	using namespace RocketSim;
	using namespace RLGC::Rumble;

	void InitOnce() {
		static bool inited = false;
		if (inited) return;
		for (const char* path : { "build/collision_meshes", "collision_meshes", "../collision_meshes" }) {
			try { RocketSim::Init(path, true); inited = true; break; } catch (...) {}
		}
	}

	struct Scene {
		Arena* arena;
		Scene(int blue, int orange) {
			InitOnce();
			arena = Arena::Create(GameMode::SOCCAR);
			for (int i = 0; i < blue; i++) arena->AddCar(Team::BLUE);
			for (int i = 0; i < orange; i++) arena->AddCar(Team::ORANGE);
		}
		~Scene() { delete arena; }
		void PlaceCar(int i, Vec pos, float yaw = 0, Vec vel = Vec()) {
			CarState s = arena->_cars[i]->GetState();
			s.pos = pos; s.vel = vel; s.angVel = Vec();
			s.rotMat = RotMat::LookAt(Vec(std::cos(yaw), std::sin(yaw), 0), Vec(0, 0, 1));
			s.isOnGround = pos.z < 30;
			arena->_cars[i]->SetState(s);
		}
		void PlaceBall(Vec pos, Vec vel = Vec()) {
			BallState b; b.pos = pos; b.vel = vel; arena->ball->SetState(b);
		}
		Vec Ball() { return arena->ball->GetState().pos; }
		Vec BallVel() { return arena->ball->GetState().vel; }
		CarState Car(int i) { return arena->_cars[i]->GetState(); }
	};

	const float PI = 3.14159265f;
	int Ticks(float s) { return (int)std::lround(s * 120); }
	Config NoSpawn() { Config c; c.firstItemDelay = 1e9f; c.itemInterval = 1e9f; return c; }
}

TEST(rumble_distribution_timer) {
	Scene s(1, 1);
	Config c; c.firstItemDelay = 10; c.itemInterval = 10;
	RumbleSim r(s.arena, c, 7);
	r.Step(Ticks(9.9f));
	CHECK(r.cars[0].held == Item::NONE);
	r.Step(Ticks(0.2f));
	CHECK(r.cars[0].held != Item::NONE);
	CHECK(r.cars[1].held != Item::NONE);
	// Held item is kept (holdTimeout 0) and no second one is stacked.
	Item first = r.cars[0].held;
	r.Step(Ticks(15));
	CHECK(r.cars[0].held == first);
}

TEST(rumble_distribution_enabled_filter) {
	Scene s(1, 0);
	Config c; c.firstItemDelay = 0.1f; c.itemInterval = 0.1f;
	c.enabled.fill(false); c.enabled[(int)Item::TORNADO] = true;
	RumbleSim r(s.arena, c, 3);
	r.Step(Ticks(0.2f));
	CHECK(r.cars[0].held == Item::TORNADO);
}

TEST(rumble_freezer_holds_ball_then_releases) {
	Scene s(1, 0);
	s.PlaceCar(0, Vec(-3000, -3000, 17));
	s.PlaceBall(Vec(0, 0, 800), Vec(500, 0, 0));
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::FREEZER);
	CHECK(r.Use(0));
	Vec p0 = s.Ball();
	r.Step(Ticks(2));
	CHECK((s.Ball() - p0).Length() < 2.f);
	r.Step(Ticks(2.5f)); // past freezerDuration 4 s
	CHECK(s.Ball().z < p0.z - 50); // falling again
}

TEST(rumble_freezer_released_by_touch) {
	Scene s(1, 0);
	s.PlaceBall(Vec(0, 0, 93));
	s.PlaceCar(0, Vec(0, -800, 17), PI / 2);
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::FREEZER);
	CHECK(r.Use(0));
	s.arena->_cars[0]->controls.throttle = 1; s.arena->_cars[0]->controls.boost = true;
	r.Step(Ticks(1.5f));
	CHECK(r.freezeTimer == 0.f);
	CHECK(s.BallVel().Length() > 500);
}

TEST(rumble_grapple_pulls_car_to_ball) {
	float dItem, dNone;
	for (int withItem = 0; withItem < 2; withItem++) {
		Scene s(1, 0);
		s.PlaceBall(Vec(0, 0, 93));
		s.PlaceCar(0, Vec(0, -2500, 17), PI / 2);
		RumbleSim r(s.arena, NoSpawn());
		if (withItem) { r.Give(0, Item::GRAPPLING_HOOK); CHECK(r.Use(0)); }
		r.Step(Ticks(0.6f));
		(withItem ? dItem : dNone) = (s.Ball() - s.Car(0).pos).Length();
	}
	std::printf("    grapple: dist after 0.6 s %.0f (no item %.0f)\n", dItem, dNone);
	CHECK(dItem < dNone - 500);
}

TEST(rumble_grapple_out_of_range_keeps_item) {
	Scene s(1, 0);
	s.PlaceBall(Vec(0, 4000, 93));
	s.PlaceCar(0, Vec(0, -2500, 17));
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::GRAPPLING_HOOK);
	CHECK(!r.Use(0));
	CHECK(r.cars[0].held == Item::GRAPPLING_HOOK);
}

TEST(rumble_plunger_pulls_ball_to_car) {
	Scene s(1, 0);
	s.PlaceBall(Vec(0, 0, 93));
	s.PlaceCar(0, Vec(0, -1800, 17), PI / 2);
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::PLUNGER);
	CHECK(r.Use(0));
	r.Step(Ticks(0.5f));
	std::printf("    plunger: ball y after 0.5 s %.0f, vy %.0f\n", s.Ball().y, s.BallVel().y);
	CHECK(s.Ball().y < -300);
	CHECK(s.BallVel().y < -1000);
}

TEST(rumble_haymaker_punches_ball_away) {
	Scene s(1, 0);
	s.PlaceBall(Vec(0, 0, 93));
	s.PlaceCar(0, Vec(0, -1000, 17), PI / 2);
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::HAYMAKER);
	CHECK(r.Use(0));
	Vec v = s.BallVel();
	CHECK(v.y > 3000);
	CHECK(r.cars[0].held == Item::NONE);
}

TEST(rumble_magnetizer_attracts_ball_in_radius) {
	float yItem, yNone;
	for (int withItem = 0; withItem < 2; withItem++) {
		Scene s(1, 0);
		s.PlaceBall(Vec(0, 0, 93));
		s.PlaceCar(0, Vec(0, -1200, 17), PI / 2);
		RumbleSim r(s.arena, NoSpawn());
		if (withItem) { r.Give(0, Item::MAGNETIZER); CHECK(r.Use(0)); }
		r.Step(Ticks(0.8f));
		(withItem ? yItem : yNone) = s.Ball().y;
	}
	std::printf("    magnetizer: ball y after 0.8 s %.0f (no item %.0f)\n", yItem, yNone);
	CHECK(yItem < yNone - 200);
}

TEST(rumble_power_hitter_hits_harder) {
	float sItem, sNone;
	for (int withItem = 0; withItem < 2; withItem++) {
		Scene s(1, 0);
		s.PlaceBall(Vec(0, 0, 93));
		s.PlaceCar(0, Vec(0, -1000, 17), PI / 2, Vec(0, 1200, 0));
		RumbleSim r(s.arena, NoSpawn());
		if (withItem) { r.Give(0, Item::POWER_HITTER); CHECK(r.Use(0)); }
		s.arena->_cars[0]->controls.throttle = 1;
		r.Step(Ticks(1.2f));
		(withItem ? sItem : sNone) = s.BallVel().Length();
	}
	std::printf("    power hitter: ball speed %.0f (no item %.0f)\n", sItem, sNone);
	CHECK(sItem > sNone * 1.25f);
}

TEST(rumble_power_hitter_demos_on_bump) {
	bool demoItem = false, demoNone = false;
	for (int withItem = 0; withItem < 2; withItem++) {
		Scene s(1, 1);
		s.PlaceBall(Vec(3000, 3000, 93));
		s.PlaceCar(0, Vec(0, -1000, 17), PI / 2, Vec(0, 1200, 0));
		s.PlaceCar(1, Vec(0, -300, 17), 0);
		RumbleSim r(s.arena, NoSpawn());
		if (withItem) { r.Give(0, Item::POWER_HITTER); CHECK(r.Use(0)); }
		s.arena->_cars[0]->controls.throttle = 1;
		bool demoed = false;
		for (int t = 0; t < Ticks(1.5f); t++) { r.StepTick(); demoed |= s.Car(1).isDemoed; }
		(withItem ? demoItem : demoNone) = demoed;
	}
	CHECK(demoItem);
	CHECK(!demoNone);
}

TEST(rumble_spike_carries_ball) {
	Scene s(1, 0);
	s.PlaceBall(Vec(0, 0, 93));
	s.PlaceCar(0, Vec(0, -800, 17), PI / 2, Vec(0, 800, 0));
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::SPIKE);
	CHECK(r.Use(0));
	s.arena->_cars[0]->controls.throttle = 1;
	r.Step(Ticks(1.5f));
	CHECK(r.cars[0].ballStuck);
	// Turn hard for 2 s: the ball must stay on the car.
	s.arena->_cars[0]->controls.steer = 1;
	float maxD = 0;
	for (int t = 0; t < Ticks(2); t++) { r.StepTick(); maxD = std::max(maxD, (s.Ball() - s.Car(0).pos).Length()); }
	std::printf("    spike: max ball-car distance while turning %.0f\n", maxD);
	CHECK(maxD < 250);
	// Runs out after spikeDuration (12 s): the ball is free again.
	r.Step(Ticks(11));
	CHECK(!r.cars[0].ballStuck);
	CHECK(r.cars[0].active == Item::NONE);
}

TEST(rumble_swapper_swaps_with_opponent_not_teammate) {
	Scene s(2, 1);
	s.PlaceBall(Vec(3000, 3000, 93));
	s.PlaceCar(0, Vec(0, -1000, 17));
	s.PlaceCar(1, Vec(200, -1000, 17));   // teammate, closest
	s.PlaceCar(2, Vec(0, 500, 17));       // opponent
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::SWAPPER);
	CHECK(r.Use(0));
	CHECK(std::fabs(s.Car(0).pos.y - 500) < 5);
	CHECK(std::fabs(s.Car(2).pos.y + 1000) < 5);
	CHECK(std::fabs(s.Car(1).pos.x - 200) < 5);
}

TEST(rumble_swapper_needs_opponent_in_range) {
	Scene s(1, 1);
	s.PlaceCar(0, Vec(0, -4000, 17));
	s.PlaceCar(1, Vec(0, 4000, 17));
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::SWAPPER);
	CHECK(!r.Use(0));
}

TEST(rumble_tornado_lifts_ball) {
	Scene s(1, 0);
	s.PlaceBall(Vec(0, 0, 93));
	s.PlaceCar(0, Vec(0, -300, 17), PI / 2);
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::TORNADO);
	CHECK(r.Use(0));
	float maxZ = 0;
	for (int t = 0; t < Ticks(3); t++) { r.StepTick(); maxZ = std::max(maxZ, s.Ball().z); }
	std::printf("    tornado: ball max height %.0f\n", maxZ);
	CHECK(maxZ > 400);
}

TEST(rumble_boot_launches_opponent) {
	Scene s(1, 1);
	s.PlaceCar(0, Vec(0, -1000, 17));
	s.PlaceCar(1, Vec(0, 0, 17));
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::BOOT);
	CHECK(r.Use(0));
	float maxZ = 0;
	for (int t = 0; t < Ticks(1); t++) { r.StepTick(); maxZ = std::max(maxZ, s.Car(1).pos.z); }
	std::printf("    boot: victim max height %.0f, y %.0f\n", maxZ, s.Car(1).pos.y);
	CHECK(maxZ > 300);
	CHECK(s.Car(1).pos.y > 300);
}

TEST(rumble_disruptor_scrambles_opponent) {
	float boostItem, boostNone;
	for (int withItem = 0; withItem < 2; withItem++) {
		Scene s(1, 1);
		s.PlaceBall(Vec(3000, 3000, 93));
		s.PlaceCar(0, Vec(-2000, -1000, 17));
		s.PlaceCar(1, Vec(-2000, 0, 17));
		RumbleSim r(s.arena, NoSpawn());
		CarState v = s.Car(1); v.boost = 100; s.arena->_cars[1]->SetState(v);
		if (withItem) { r.Give(0, Item::DISRUPTOR); CHECK(r.Use(0)); }
		r.Step(Ticks(1));
		(withItem ? boostItem : boostNone) = s.Car(1).boost;
		// The victim's own (idle) controls come back after each tick.
		CHECK(!s.arena->_cars[1]->controls.boost);
	}
	std::printf("    disruptor: victim boost after 1 s %.0f (no item %.0f)\n", boostItem, boostNone);
	CHECK(boostItem < boostNone - 20);
}

TEST(rumble_bump_callback_still_forwarded) {
	Scene s(1, 1);
	int calls = 0;
	s.arena->SetCarBumpCallback([](Arena*, RocketSim::Car*, RocketSim::Car*, bool, void* u) { (*(int*)u)++; }, &calls);
	s.PlaceBall(Vec(3000, 3000, 93));
	s.PlaceCar(0, Vec(0, -1000, 17), PI / 2, Vec(0, 1200, 0));
	s.PlaceCar(1, Vec(0, -300, 17), 0);
	{
		RumbleSim r(s.arena, NoSpawn());
		s.arena->_cars[0]->controls.throttle = 1;
		r.Step(Ticks(1.5f));
	}
	CHECK(calls > 0);
	CHECK(s.arena->_bumpCallback.userInfo == &calls); // restored when RumbleSim goes away
}

TEST(rumble_power_hitter_demo_respawns) {
	Scene s(1, 1);
	s.PlaceBall(Vec(3000, 3000, 93));
	s.PlaceCar(0, Vec(0, -1000, 17), PI / 2, Vec(0, 1200, 0));
	s.PlaceCar(1, Vec(0, -300, 17), 0);
	RumbleSim r(s.arena, NoSpawn());
	r.Give(0, Item::POWER_HITTER); CHECK(r.Use(0));
	s.arena->_cars[0]->controls.throttle = 1;
	int demoTick = -1;
	for (int t = 0; t < Ticks(6); t++) {
		r.StepTick();
		if (demoTick < 0 && s.Car(1).isDemoed) demoTick = t;
	}
	CHECK(demoTick >= 0);
	CarState v = s.Car(1);
	std::printf("    demo at %.2f s; 6 s later: demoed %d, pos (%.0f, %.0f, %.0f)\n", demoTick / 120.f, (int)v.isDemoed, v.pos.x, v.pos.y, v.pos.z);
	CHECK(!v.isDemoed);
	CHECK(std::fabs(v.pos.y) > 3000); // back at a spawn point
}
