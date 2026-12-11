// Mechanics probe: car-control scenarios that RocketSim 0.4.0 changed (jump/flip timing, suspension, boost, pads, demos),
// run identically against whichever engine the binary links. One line per scenario so two builds' outputs diff cleanly.
// Every scenario starts on a FRESH arena; grounded cars settle for 120 idle ticks first (suspension rest).
// Build (repo root), against a build dir's libs:
//   g++ -std=gnu++20 -O2 -DRG_ROCKETSIM_V3 -IGigaLearnCPP/src/public -IGigaLearnCPP/RLGymCPP/src -IGigaLearnCPP/RLGymCPP/thread_pool \
//     -IGigaLearnCPP/libsrc/json tools/engine_probe/mech_probe.cpp -o /tmp/mech <build>/libRLGymCPP.a <build>/libRocketSimV3.a \
//     GigaLearnCPP/RLGymCPP/RocketSimV3/target/release/librocketsim_ffi.a -lpthread -ldl
#include <RLGymCPP/EnvSet/EnvSet.h>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <iostream>

using namespace RLGC;

static float HSpeed(const CarState& s) { return std::sqrt(s.vel.x * s.vel.x + s.vel.y * s.vel.y); }

// Fresh arena, one blue car at pos facing +y (yaw 90deg) with velocity vy, settled on the ground.
static Arena* Grounded(Car*& car, Vec pos, float vy = 0, float boost = 100) {
	Arena* a = Arena::Create(GameMode::SOCCAR);
	car = a->AddCar(Team::BLUE);
	BallState b = {}; b.pos = Vec(3500, 4500, 93.15f); a->ball->SetState(b); // ball parked out of the way
	CarState cs = {}; cs.pos = pos; cs.rotMat = Angle(1.5708f, 0, 0).ToRotMat(); cs.boost = boost; car->SetState(cs);
	for (int i = 0; i < 120; i++) { car->controls = CarControls(); a->Step(1); }
	if (vy != 0) { CarState s = car->GetState(); s.vel = Vec(0, vy, 0); s.boost = boost; car->SetState(s); }
	return a;
}

static void Run(Arena* a, Car* car, int ticks, const std::function<void(int, CarControls&)>& ctl, const std::function<void(int)>& obs = nullptr) {
	for (int i = 0; i < ticks; i++) {
		CarControls c; ctl(i, c); car->controls = c;
		a->Step(1);
		if (obs) obs(i);
	}
}

int main() {
	for (const char* path : { "collision_meshes", "../collision_meshes", "build/collision_meshes" })
		if (std::filesystem::exists(std::filesystem::path(path) / "soccar")) { RocketSim::Init(path); break; }
	std::cout << std::fixed << std::setprecision(1);

	// 1. rest height after settling
	{ Car* car; Arena* a = Grounded(car, Vec(0, -2000, 17)); std::cout << "rest_z " << car->GetState().pos.z << std::endl; delete a; }

	// 2. jump held for H ticks from rest: peak z, tick of peak, tick of landing (onGround again)
	for (int hold : { 1, 6, 24, 120 }) {
		Car* car; Arena* a = Grounded(car, Vec(0, -2000, 17));
		float peak = 0; int peakT = -1, landT = -1; bool left = false;
		Run(a, car, 360, [&](int i, CarControls& c) { c.jump = i < hold; }, [&](int i) {
			CarState s = car->GetState();
			if (!s.isOnGround) left = true;
			if (s.pos.z > peak) { peak = s.pos.z; peakT = i; }
			if (left && s.isOnGround && landT < 0) landT = i;
		});
		std::cout << "jump_hold" << hold << " peak_z=" << peak << " peak_tick=" << peakT << " land_tick=" << landT << std::endl;
		delete a;
	}

	// 3. double jump: hold 6, release 4, second jump 1 tick (no stick): peak z and landing tick
	{
		Car* car; Arena* a = Grounded(car, Vec(0, -2000, 17));
		float peak = 0; int landT = -1; bool left = false;
		Run(a, car, 360, [&](int i, CarControls& c) { c.jump = i < 6 || i == 10; }, [&](int i) {
			CarState s = car->GetState(); if (!s.isOnGround) left = true;
			peak = std::max(peak, s.pos.z); if (left && s.isOnGround && landT < 0) landT = i;
		});
		std::cout << "double_jump peak_z=" << peak << " land_tick=" << landT << std::endl;
		delete a;
	}

	// 4. dodges from rest: hold jump 6, release 2, jump + stick 1 tick. Horizontal speed 20 ticks after the dodge, landing tick, flip flags.
	struct D { const char* n; float pitch, yaw; };
	for (D d : { D{ "front", -1, 0 }, D{ "back", 1, 0 }, D{ "side", 0, 1 }, D{ "diag", -1, 1 } }) {
		Car* car; Arena* a = Grounded(car, Vec(0, -2000, 17));
		float sp20 = 0, maxSp = 0; int landT = -1; bool left = false, flipped = false;
		Run(a, car, 360, [&](int i, CarControls& c) {
			c.jump = i < 6 || i == 8;
			if (i == 8) { c.pitch = d.pitch; c.yaw = d.yaw; }
		}, [&](int i) {
			CarState s = car->GetState(); if (!s.isOnGround) left = true;
			if (s.isFlipping) flipped = true;
			if (i == 28) sp20 = HSpeed(s);
			maxSp = std::max(maxSp, HSpeed(s));
			if (left && s.isOnGround && landT < 0) landT = i;
		});
		std::cout << "dodge_" << d.n << " hspeed@+20=" << sp20 << " max_hspeed=" << maxSp << " land_tick=" << landT << " flipped=" << flipped << std::endl;
		delete a;
	}

	// 5. throttle only / boost from rest: speed at 0.25, 0.5, 1, 2 s; boost left
	for (bool boost : { false, true }) {
		Car* car; Arena* a = Grounded(car, Vec(0, -4000, 17));
		std::cout << (boost ? "boost_from_rest" : "throttle_from_rest") << " speed@.25,.5,1,2s:";
		Run(a, car, 240, [&](int, CarControls& c) { c.throttle = 1; c.boost = boost; }, [&](int i) {
			if (i == 29 || i == 59 || i == 119 || i == 239) std::cout << " " << HSpeed(car->GetState());
		});
		std::cout << " boost_left=" << car->GetState().boost << std::endl;
		delete a;
	}

	// 6. turning at 1400 uu/s for 0.5 s, with and without handbrake: yaw change (deg) and final speed
	for (bool hb : { false, true }) {
		Car* car; Arena* a = Grounded(car, Vec(0, -3000, 17), 1400, 0);
		float yaw0 = std::atan2(car->GetState().rotMat.forward.y, car->GetState().rotMat.forward.x);
		Run(a, car, 60, [&](int, CarControls& c) { c.throttle = 1; c.steer = 1; c.handbrake = hb; });
		CarState s = car->GetState();
		float dy = (std::atan2(s.rotMat.forward.y, s.rotMat.forward.x) - yaw0) * 57.2958f;
		std::cout << (hb ? "powerslide" : "turn") << "_1400 yaw_change_deg=" << dy << " speed=" << HSpeed(s) << std::endl;
		delete a;
	}

	// 7. drop from z=500, level, no input: first ground tick, max z after first contact (bounce), tick |vz|<5 and z settled
	{
		Arena* a = Arena::Create(GameMode::SOCCAR); Car* car = a->AddCar(Team::BLUE);
		BallState b = {}; b.pos = Vec(3500, 4500, 93.15f); a->ball->SetState(b);
		CarState cs = {}; cs.pos = Vec(0, -2000, 500); cs.rotMat = Angle(1.5708f, 0, 0).ToRotMat(); cs.isOnGround = false; car->SetState(cs);
		int firstT = -1, settleT = -1; float bounce = 0;
		Run(a, car, 480, [](int, CarControls&) {}, [&](int i) {
			CarState s = car->GetState();
			if (firstT < 0 && s.isOnGround) firstT = i;
			if (firstT >= 0) { bounce = std::max(bounce, s.pos.z); if (settleT < 0 && std::fabs(s.vel.z) < 5 && i > firstT + 5) settleT = i; }
		});
		std::cout << "drop500 first_ground_tick=" << firstT << " max_z_after_contact=" << bounce << " settle_tick=" << settleT << " final_z=" << car->GetState().pos.z << std::endl;
		delete a;
	}

	// 8. wavedash sweep from 1000 uu/s: jump 6 ticks, tilt (pitch=+-1) for T ticks, dodge forward at tick F; best horizontal speed
	//    30 ticks after landing, over the sweep. Gain = best - speed of the same jump with no dodge.
	{
		auto trial = [&](float tilt, int tiltT, int flipT, bool dodge) {
			Car* car; Arena* a = Grounded(car, Vec(0, -3000, 17), 1000, 0);
			int landT = -1; bool left = false; float sp = -1;
			Run(a, car, 200, [&](int i, CarControls& c) {
				c.throttle = 1;
				c.jump = i < 6 || (dodge && i == flipT);
				if (i >= 6 && i < 6 + tiltT) c.pitch = tilt;
				if (dodge && i == flipT) c.pitch = -1;
			}, [&](int i) {
				CarState s = car->GetState(); if (!s.isOnGround) left = true;
				if (left && s.isOnGround && landT < 0) landT = i;
				if (landT >= 0 && i == landT + 30) sp = HSpeed(s);
			});
			delete a;
			return sp;
		};
		float base = trial(0, 0, 0, false), best = 0; float bt = 0; int btT = 0, bF = 0, hits = 0;
		for (float tilt : { 1.f, -1.f })
			for (int tiltT = 0; tiltT <= 10; tiltT += 2)
				for (int f = 8; f <= 60; f++) {
					float s = trial(tilt, tiltT, f, true);
					if (s > base + 100) hits++;
					if (s > best) { best = s; bt = tilt; btT = tiltT; bF = f; }
				}
		std::cout << "wavedash no_dodge_speed=" << base << " best_speed=" << best << " gain=" << best - base << " (tilt " << bt << " x" << btT
		          << " ticks, dodge tick " << bF << ") configs_gaining_100+=" << hits << "/" << 2 * 6 * 53 << std::endl;
	}

	// 9. pads: drive at 1000 uu/s across the nearest small pad and the big pad at (3072,-4096): boost gained, tick picked up
	{
		Arena* probe = Arena::Create(GameMode::SOCCAR);
		Vec small(0, 0, 0); bool found = false;
		for (BoostPad* p : probe->GetBoostPads())
			if (!p->config.isBig && (!found || std::fabs(p->config.pos.x) + std::fabs(p->config.pos.y + 2816) < std::fabs(small.x) + std::fabs(small.y + 2816))) { small = p->config.pos; found = true; }
		delete probe;
		for (int big = 0; big < 2; big++) {
			Vec pad = big ? Vec(3072, -4096, 0) : small;
			for (float off : { 0.f, 120.f, 160.f, 200.f }) { // lateral offset of the car's path from the pad centre
				Car* car; Arena* a = Grounded(car, Vec(pad.x + off, pad.y - 600, 17), 1000, 0);
				int pickT = -1;
				Run(a, car, 90, [](int, CarControls& c) { c.throttle = 1; }, [&](int i) { if (pickT < 0 && car->GetState().boost > 0.5f) pickT = i; });
				std::cout << (big ? "pad_big" : "pad_small") << " offset=" << off << " boost=" << car->GetState().boost << " pickup_tick=" << pickT << std::endl;
				delete a;
			}
		}
	}

	// 10. car-car: blue at speed S drives into a parked orange car broadside: demo flag, orange speed after
	for (float sp : { 1400.f, 2290.f }) {
		Arena* a = Arena::Create(GameMode::SOCCAR);
		Car* blue = a->AddCar(Team::BLUE); Car* orange = a->AddCar(Team::ORANGE);
		BallState b = {}; b.pos = Vec(3500, 4500, 93.15f); a->ball->SetState(b);
		CarState o = {}; o.pos = Vec(0, 0, 17); o.rotMat = Angle(0, 0, 0).ToRotMat(); orange->SetState(o);
		CarState cb = {}; cb.pos = Vec(0, -500, 17); cb.vel = Vec(0, sp, 0); cb.rotMat = Angle(1.5708f, 0, 0).ToRotMat(); cb.boost = 100; blue->SetState(cb);
		bool demo = false; float oMax = 0;
		for (int i = 0; i < 120; i++) {
			blue->controls = CarControls(); blue->controls.throttle = 1; blue->controls.boost = true; orange->controls = CarControls();
			a->Step(1);
			if (orange->GetState().isDemoed) demo = true;
			oMax = std::max(oMax, orange->GetState().vel.Length());
		}
		std::cout << "carhit_car_" << (int)sp << " demoed=" << demo << " orange_max_speed=" << oMax << std::endl;
		delete a;
	}

	// 11. kickoffs: each of the 5 1v1 layouts, throttle+boost straight at the ball: tick of first ball contact and ball speed 0.5 s later
	for (int seed = 0; seed < 5; seed++) {
		Arena* a = Arena::Create(GameMode::SOCCAR); Car* car = a->AddCar(Team::BLUE);
		a->ResetToRandomKickoff(seed);
		int hitT = -1; float ballSp = 0;
		for (int i = 0; i < 360; i++) {
			CarState s = car->GetState();
			Vec to = a->ball->GetState().pos - s.pos;
			float want = std::atan2(to.y, to.x), have = std::atan2(s.rotMat.forward.y, s.rotMat.forward.x);
			float err = std::remainder(want - have, 6.2831853f);
			car->controls = CarControls(); car->controls.throttle = 1; car->controls.boost = true; car->controls.steer = std::clamp(err * 3, -1.f, 1.f);
			a->Step(1);
			if (hitT < 0 && a->ball->GetState().vel.Length() > 5) hitT = i;
			if (hitT >= 0 && i == hitT + 60) ballSp = a->ball->GetState().vel.Length();
		}
		CarState s = car->GetState();
		std::cout << "kickoff_" << seed << " start=(" << (int)s.pos.x << ") hit_tick=" << hitT << " ball_speed@+0.5s=" << ballSp << std::endl;
		delete a;
	}
	return 0;
}
