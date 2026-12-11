#pragma once
// Rumble power-ups for RocketSim, as a layer ON TOP of the engine (docs/RUMBLE_SIM.md).
//
// RocketSim has no Rumble mode and no power-up code, and the vendored rocketsim crate stays an
// unmodified copy. So every power-up here is built from what the facade already exposes: car/ball
// state get/set, car controls, ball-touch info and car-car bump events. RumbleSim steps the arena ONE
// tick at a time (StepTick) and applies the effects between ticks.
//
// FIDELITY: Psyonix publishes no numbers for Rumble. Every range, strength and duration below is an
// ESTIMATE (public guides give rough durations only) and lives in Config so it can be calibrated
// against the real game later (e.g. by recording RLBot Rumble matches). Treat the mechanics as
// "Rumble-like", not a measured copy.
//
// Not wired into training: nothing in EnvSet / ExampleMain uses this. A bot would also need an
// item input in its action set and item info in its observation before it could learn to use these.

#include <RLGymCPP/Framework.h>

#include <array>
#include <cmath>
#include <functional>
#include <random>
#include <vector>

namespace RLGC {
namespace Rumble {

using namespace RocketSim;

enum class Item : uint8_t {
	NONE = 0,
	FREEZER,        // ball: freezes in place until touched or time runs out
	GRAPPLING_HOOK, // ball: pulls YOUR car to the ball
	HAYMAKER,       // ball: punches the ball away from you
	MAGNETIZER,     // self: pulls the ball toward your car for a while
	PLUNGER,        // ball: pulls the ball toward your car
	POWER_HITTER,   // self: harder ball hits, demo any car you bump
	SPIKE,          // self: the ball sticks to your car on touch
	SWAPPER,        // opponent: swap places with an opponent
	TORNADO,        // self: a spinning column at your position lifts and spins ball and cars
	BOOT,           // opponent: kicks an opponent car away
	DISRUPTOR,      // opponent: scrambles an opponent's controls for a while
	COUNT
};

inline const char* ItemName(Item it) {
	static const char* names[] = { "None", "Freezer", "GrapplingHook", "Haymaker", "Magnetizer", "Plunger",
		"PowerHitter", "Spike", "Swapper", "Tornado", "Boot", "Disruptor" };
	return names[(int)it];
}

enum class Target : uint8_t { BALL, SELF, OPPONENT };
inline Target ItemTarget(Item it) {
	switch (it) {
	case Item::FREEZER: case Item::GRAPPLING_HOOK: case Item::HAYMAKER: case Item::PLUNGER: return Target::BALL;
	case Item::SWAPPER: case Item::BOOT: case Item::DISRUPTOR: return Target::OPPONENT;
	default: return Target::SELF;
	}
}

// All values are ESTIMATES (see the header comment). Distances in uu, times in s, accelerations in uu/s^2.
struct Config {
	// Distribution
	float firstItemDelay = 10.f;   // after Reset (kickoff)
	float itemInterval = 10.f;     // after an item is used, until the next one is handed out
	float holdTimeout = 0.f;       // 0 = an unused item is kept forever
	std::array<bool, (size_t)Item::COUNT> enabled = [] { std::array<bool, (size_t)Item::COUNT> a{}; a.fill(true); a[0] = false; return a; }();

	// Freezer
	float freezerRange = 0.f;      // 0 = anywhere on the field
	float freezerDuration = 4.f;

	// Grappling hook (car pulled to ball)
	float grappleRange = 2800.f;
	float grappleAccel = 5000.f;
	float grappleMaxTime = 2.f;

	// Haymaker
	float haymakerRange = 1500.f;
	float haymakerSpeed = 3500.f;  // added to the ball along car->ball

	// Magnetizer
	float magnetDuration = 6.f;
	float magnetRadius = 1800.f;
	float magnetAccel = 2200.f;

	// Plunger (ball pulled to car)
	float plungerRange = 2200.f;
	float plungerAccel = 5000.f;
	float plungerMaxTime = 1.5f;
	float tetherReleaseDist = 300.f; // grapple/plunger let go at this centre distance

	// Power hitter
	float powerHitterDuration = 12.f;
	float powerHitterBallMult = 1.5f; // multiplies the velocity CHANGE the car gave the ball

	// Spike
	float spikeDuration = 12.f;
	float spikeHoldDist = 150.f;      // ball centre kept this far from the car centre, along the touch direction

	// Swapper
	float swapperRange = 3000.f;

	// Tornado
	float tornadoDuration = 5.f;
	float tornadoRadius = 700.f;
	float tornadoHeight = 1800.f;
	float tornadoLiftAccel = 1400.f;  // on top of gravity (650), so objects rise
	float tornadoSpinAccel = 1600.f;  // tangential

	// Boot
	float bootRange = 2000.f;
	float bootHorizSpeed = 1500.f;
	float bootUpSpeed = 1100.f;

	// Disruptor
	float disruptorRange = 2500.f;
	float disruptorDuration = 6.f;

	float demoRespawnTime = RLConst::DEMO_RESPAWN_TIME;
};

struct CarRumbleState {
	Item held = Item::NONE;
	float nextItemTimer = 0;  // counts down while nothing is held
	float heldTime = 0;

	// Active effects ON this car's side (what it used)
	Item active = Item::NONE; // the item currently running (for timed items)
	float activeTimer = 0;
	int targetCar = -1;       // opponent index for disruptor (stored on the victim instead, see below)
	Vec tornadoPos;

	// Effects applied TO this car by others
	float disruptedTimer = 0;

	// Spike bookkeeping
	bool ballStuck = false;
	Vec stuckLocalDir;        // ball direction in car-local frame at the moment it stuck
	uint64_t lastHitTick = 0;
};

class RumbleSim {
public:
	Arena* arena;
	Config cfg;
	std::vector<CarRumbleState> cars;

	// Ball-wide effects
	float freezeTimer = 0;
	Vec freezePos;

	RumbleSim(Arena* arena, Config cfg = Config(), uint64_t seed = 0) : arena(arena), cfg(cfg), rng(seed) {
		// Chain the arena's bump callback (EnvSet owns the slot; we forward to it).
		prevBump.func = arena->_bumpCallback.func;
		prevBump.userInfo = arena->_bumpCallback.userInfo;
		arena->SetCarBumpCallback(&RumbleSim::OnBumpStatic, this);
		Reset();
	}

	~RumbleSim() {
		arena->_bumpCallback.func = prevBump.func;
		arena->_bumpCallback.userInfo = prevBump.userInfo;
	}

	void Reset() {
		cars.assign(arena->_cars.size(), CarRumbleState());
		for (size_t i = 0; i < cars.size(); i++) {
			cars[i].nextItemTimer = cfg.firstItemDelay;
			cars[i].lastHitTick = arena->_cars[i]->GetState().ballHitInfo.tickCountWhenHit;
		}
		freezeTimer = 0;
	}

	// Testing / scripted use: hand a car a specific item now.
	void Give(int carIdx, Item it) { cars[carIdx].held = it; cars[carIdx].heldTime = 0; }

	// Index of the target the item would hit right now (-2 = ball, -3 = self, >= 0 = car), or -1 = no valid target.
	int FindTarget(int carIdx, Item it) const {
		Car* car = arena->_cars[carIdx];
		CarState cs = car->GetState();
		if (cs.isDemoed) return -1;
		switch (ItemTarget(it)) {
		case Target::SELF: return -3;
		case Target::BALL: {
			float range = it == Item::FREEZER ? cfg.freezerRange : it == Item::GRAPPLING_HOOK ? cfg.grappleRange
				: it == Item::HAYMAKER ? cfg.haymakerRange : cfg.plungerRange;
			if (range <= 0) return -2;
			return (arena->ball->GetState().pos - cs.pos).Length() <= range ? -2 : -1;
		}
		case Target::OPPONENT: {
			float range = it == Item::SWAPPER ? cfg.swapperRange : it == Item::BOOT ? cfg.bootRange : cfg.disruptorRange;
			int best = -1; float bestD = range;
			for (size_t j = 0; j < arena->_cars.size(); j++) {
				Car* o = arena->_cars[j];
				if (o->team == car->team) continue;
				CarState os = o->GetState();
				if (os.isDemoed) continue;
				float d = (os.pos - cs.pos).Length();
				if (d <= bestD) { bestD = d; best = (int)j; }
			}
			return best;
		}
		}
		return -1;
	}

	bool CanUse(int carIdx) const { return cars[carIdx].held != Item::NONE && FindTarget(carIdx, cars[carIdx].held) != -1; }

	// Use the held item. Returns false (item kept) when there is no valid target.
	bool Use(int carIdx) {
		CarRumbleState& rs = cars[carIdx];
		Item it = rs.held;
		if (it == Item::NONE) return false;
		int tgt = FindTarget(carIdx, it);
		if (tgt == -1) return false;

		Car* car = arena->_cars[carIdx];
		CarState cs = car->GetState();
		BallState bs = arena->ball->GetState();

		switch (it) {
		case Item::FREEZER:
			freezeTimer = cfg.freezerDuration; freezePos = bs.pos; break;
		case Item::GRAPPLING_HOOK:
			StartTimed(rs, it, cfg.grappleMaxTime); break;
		case Item::PLUNGER:
			StartTimed(rs, it, cfg.plungerMaxTime); break;
		case Item::HAYMAKER: {
			Vec dir = (bs.pos - cs.pos).Normalized();
			bs.vel = bs.vel + dir * cfg.haymakerSpeed;
			ClampBall(bs);
			freezeTimer = 0;
			arena->ball->SetState(bs);
			break;
		}
		case Item::MAGNETIZER:
			StartTimed(rs, it, cfg.magnetDuration); break;
		case Item::POWER_HITTER:
			StartTimed(rs, it, cfg.powerHitterDuration); break;
		case Item::SPIKE:
			StartTimed(rs, it, cfg.spikeDuration); rs.ballStuck = false; break;
		case Item::SWAPPER: {
			Car* o = arena->_cars[tgt];
			CarState os = o->GetState();
			CarState a = cs, b = os;
			std::swap(a.pos, b.pos); std::swap(a.vel, b.vel); std::swap(a.rotMat, b.rotMat); std::swap(a.angVel, b.angVel);
			car->SetState(a); o->SetState(b);
			ReleaseSpike(carIdx); ReleaseSpike(tgt);
			break;
		}
		case Item::TORNADO:
			StartTimed(rs, it, cfg.tornadoDuration); rs.tornadoPos = cs.pos; break;
		case Item::BOOT: {
			Car* o = arena->_cars[tgt];
			CarState os = o->GetState();
			Vec away = os.pos - cs.pos; away.z = 0;
			away = away.Length() > 1 ? away.Normalized() : Vec(0, car->team == Team::BLUE ? 1.f : -1.f, 0);
			os.vel = os.vel + away * cfg.bootHorizSpeed + Vec(0, 0, cfg.bootUpSpeed);
			os.isOnGround = false;
			o->SetState(os);
			ReleaseSpike(tgt);
			break;
		}
		case Item::DISRUPTOR:
			cars[tgt].disruptedTimer = cfg.disruptorDuration; break;
		default: break;
		}

		rs.held = Item::NONE;
		rs.heldTime = 0;
		rs.nextItemTimer = cfg.itemInterval;
		return true;
	}

	// One physics tick with all power-up effects. Use this INSTEAD of arena->Step(1).
	void StepTick() {
		const float dt = arena->tickTime;
		const size_t n = arena->_cars.size();
		if (cars.size() != n) Reset();

		// --- before the tick: controls overrides and forces ---
		std::vector<CarControls> savedControls(n);
		for (size_t i = 0; i < n; i++) {
			savedControls[i] = arena->_cars[i]->controls;
			if (cars[i].disruptedTimer > 0) {
				// Disruptor: the victim boosts uncontrollably with scrambled steering.
				CarControls& c = arena->_cars[i]->controls;
				c.boost = true;
				c.throttle = 1;
				c.steer = std::uniform_real_distribution<float>(-1, 1)(rng);
				c.yaw = c.steer;
			}
		}

		BallState bs = arena->ball->GetState();
		bool ballChanged = false;
		std::vector<CarState> st(n);
		for (size_t i = 0; i < n; i++) st[i] = arena->_cars[i]->GetState();
		std::vector<bool> carChanged(n, false);

		for (size_t i = 0; i < n; i++) {
			CarRumbleState& rs = cars[i];
			if (rs.active == Item::NONE || st[i].isDemoed) continue;
			Vec toBall = bs.pos - st[i].pos;
			float dist = toBall.Length();
			Vec dir = dist > 1 ? toBall / dist : Vec(0, 0, 1);

			switch (rs.active) {
			case Item::GRAPPLING_HOOK:
				if (dist < cfg.tetherReleaseDist) { EndTimed(rs); break; }
				st[i].vel = st[i].vel + dir * (cfg.grappleAccel * dt); ClampCar(st[i]); carChanged[i] = true;
				break;
			case Item::PLUNGER:
				if (dist < cfg.tetherReleaseDist) { EndTimed(rs); break; }
				bs.vel = bs.vel - dir * (cfg.plungerAccel * dt); ballChanged = true;
				break;
			case Item::MAGNETIZER:
				if (dist < cfg.magnetRadius) { bs.vel = bs.vel - dir * (cfg.magnetAccel * dt); ballChanged = true; }
				break;
			case Item::SPIKE:
				if (rs.ballStuck) {
					// Ball rides on the car: kept at a fixed car-local direction, moving with the car.
					Vec worldDir = st[i].rotMat.forward * rs.stuckLocalDir.x + st[i].rotMat.right * rs.stuckLocalDir.y + st[i].rotMat.up * rs.stuckLocalDir.z;
					bs.pos = st[i].pos + worldDir * cfg.spikeHoldDist;
					bs.vel = st[i].vel;
					bs.angVel = Vec();
					ballChanged = true;
				}
				break;
			case Item::TORNADO: {
				auto applyTornado = [&](Vec& pos, Vec& vel) -> bool {
					Vec rel = pos - rs.tornadoPos;
					float h = std::sqrt(rel.x * rel.x + rel.y * rel.y);
					if (h > cfg.tornadoRadius || rel.z < -50 || rel.z > cfg.tornadoHeight) return false;
					Vec tangent = h > 1 ? Vec(-rel.y / h, rel.x / h, 0) : Vec(1, 0, 0);
					vel = vel + tangent * (cfg.tornadoSpinAccel * dt) + Vec(0, 0, cfg.tornadoLiftAccel * dt);
					return true;
				};
				if (applyTornado(bs.pos, bs.vel)) ballChanged = true;
				for (size_t j = 0; j < n; j++) {
					if (st[j].isDemoed) continue;
					if (applyTornado(st[j].pos, st[j].vel)) { st[j].isOnGround = false; ClampCar(st[j]); carChanged[j] = true; }
				}
				break;
			}
			default: break;
			}
		}

		if (freezeTimer > 0) {
			bs.pos = freezePos; bs.vel = Vec(); bs.angVel = Vec();
			ballChanged = true;
		}

		if (ballChanged) { ClampBall(bs); arena->ball->SetState(bs); }
		for (size_t i = 0; i < n; i++) if (carChanged[i]) arena->_cars[i]->SetState(st[i]);

		BallState ballBefore = arena->ball->GetState();
		pendingBumps.clear();

		// --- the tick ---
		arena->Step(1);

		for (size_t i = 0; i < n; i++) arena->_cars[i]->controls = savedControls[i];

		// --- after the tick: touches, bumps, timers ---
		BallState ballAfter = arena->ball->GetState();
		bool ballTouched = false;
		for (size_t i = 0; i < n; i++) {
			CarState cs = arena->_cars[i]->GetState();
			uint64_t hitTick = cs.ballHitInfo.tickCountWhenHit;
			bool touched = cs.ballHitInfo.isValid && hitTick != cars[i].lastHitTick;
			cars[i].lastHitTick = hitTick;
			if (!touched) continue;
			ballTouched = true;
			CarRumbleState& rs = cars[i];

			if (rs.active == Item::POWER_HITTER) {
				Vec dv = ballAfter.vel - ballBefore.vel;
				ballAfter.vel = ballBefore.vel + dv * cfg.powerHitterBallMult;
				ClampBall(ballAfter);
				arena->ball->SetState(ballAfter);
			}
			if (rs.active == Item::SPIKE && !rs.ballStuck) {
				// Steal the ball from anyone else who had it spiked.
				for (size_t j = 0; j < n; j++) if (j != i) ReleaseSpike((int)j);
				Vec d = (ballAfter.pos - cs.pos).Normalized();
				rs.stuckLocalDir = cs.rotMat.Dot(d);
				rs.ballStuck = true;
			}
			// Touching the ball ends tethers that were pulling toward it.
			if (rs.active == Item::GRAPPLING_HOOK || rs.active == Item::PLUNGER) EndTimed(rs);
		}
		if (ballTouched) freezeTimer = 0;

		for (auto& b : pendingBumps) {
			int bumper = b.first, victim = b.second;
			if (cars[bumper].active == Item::POWER_HITTER) Demo(victim);
			ReleaseSpike(victim); // getting bumped knocks a spiked ball loose
		}

		for (size_t i = 0; i < n; i++) {
			CarRumbleState& rs = cars[i];
			CarState cs = arena->_cars[i]->GetState();
			if (cs.isDemoed) {
				// A demo ends your running item and any disruption on you.
				if (rs.active != Item::NONE) EndTimed(rs);
				rs.disruptedTimer = 0;
			}
			if (rs.disruptedTimer > 0) rs.disruptedTimer = std::max(0.f, rs.disruptedTimer - dt);
			if (rs.active != Item::NONE) {
				rs.activeTimer -= dt;
				if (rs.activeTimer <= 0) EndTimed(rs);
			}
			if (rs.held == Item::NONE && rs.active == Item::NONE) {
				rs.nextItemTimer -= dt;
				if (rs.nextItemTimer <= 0) { rs.held = RandomItem(); rs.heldTime = 0; }
			} else if (rs.held != Item::NONE) {
				rs.heldTime += dt;
				if (cfg.holdTimeout > 0 && rs.heldTime >= cfg.holdTimeout) { rs.held = Item::NONE; rs.nextItemTimer = cfg.itemInterval; }
			}
		}
		if (freezeTimer > 0) freezeTimer = std::max(0.f, freezeTimer - dt);
	}

	void Step(int ticks) { for (int t = 0; t < ticks; t++) StepTick(); }

private:
	std::mt19937_64 rng;
	struct { CarBumpEventFn func; void* userInfo; } prevBump{};
	std::vector<std::pair<int, int>> pendingBumps;

	static void OnBumpStatic(Arena* a, Car* bumper, Car* victim, bool isDemo, void* user) {
		RumbleSim* self = (RumbleSim*)user;
		if (!isDemo) self->pendingBumps.push_back({ (int)bumper->_idx, (int)victim->_idx });
		if (self->prevBump.func) self->prevBump.func(a, bumper, victim, isDemo, self->prevBump.userInfo);
	}

	void StartTimed(CarRumbleState& rs, Item it, float t) { rs.active = it; rs.activeTimer = t; }
	void EndTimed(CarRumbleState& rs) {
		rs.active = Item::NONE; rs.activeTimer = 0; rs.ballStuck = false;
	}
	void ReleaseSpike(int idx) {
		if (idx < 0 || idx >= (int)cars.size()) return;
		CarRumbleState& rs = cars[idx];
		if (rs.active == Item::SPIKE && rs.ballStuck) EndTimed(rs);
	}
	void Demo(int idx) {
		Car* c = arena->_cars[idx];
		CarState s = c->GetState();
		if (s.isDemoed) return;
		s.isDemoed = true;
		s.demoRespawnTimer = cfg.demoRespawnTime;
		c->SetState(s);
	}
	Item RandomItem() {
		std::vector<Item> pool;
		for (int i = 1; i < (int)Item::COUNT; i++) if (cfg.enabled[i]) pool.push_back((Item)i);
		if (pool.empty()) return Item::NONE;
		return pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
	}
	static void ClampBall(BallState& b) {
		float s = b.vel.Length();
		if (s > RLConst::BALL_MAX_SPEED) b.vel = b.vel * (RLConst::BALL_MAX_SPEED / s);
	}
	static void ClampCar(CarState& c) {
		float s = c.vel.Length();
		if (s > RLConst::CAR_MAX_SPEED) c.vel = c.vel * (RLConst::CAR_MAX_SPEED / s);
	}
};

} // namespace Rumble
} // namespace RLGC
