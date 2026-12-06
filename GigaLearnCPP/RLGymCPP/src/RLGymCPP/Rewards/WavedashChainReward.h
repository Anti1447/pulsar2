#pragma once
#include "CommonRewards.h"
#include "WavedashGainReward.h"

#include <unordered_map>

namespace RLGC {
	// DRAFT, NOT REGISTERED (2026-12-05, user-requested: "if we can do multiple productive wavedashes per second we want to reward that").
	// docs/reward_scenarios/WavedashChainReward_2026-12-05.md
	//
	// A LINK is a productive wavedash: a dodge landing whose WavedashGainReward value (speed above the best energy of the 1 s before
	// the dodge, +40% when towards the ball) is at least MIN_VALUE. Links no more than WINDOW_SECS apart form a chain.
	//     first link                : pays 0 (a single dash is not what this rewards)
	//     link n >= 2 of the chain  : pays value * min(n - 1, MAX_MULT)
	// A dodge landing below MIN_VALUE, a gap longer than the window, a demo or a new episode ends the chain.
	// Every link has to beat the speed of the link before it (it is inside the 1 s reference), so brake-and-redash inside a chain pays
	// nothing, and the 2300 uu/s limit ends a chain by itself.
	// WINDOW_SECS 0.75: a plain flat-floor wavedash repeated from a settled car takes about 0.94 s and therefore never chains.
	class WavedashChainReward : public Reward {
	public:
		static constexpr float MIN_VALUE = 0.2f;    // 100 uu/s of gain (WavedashGainReward::FULL_GAIN 500)
		static constexpr float WINDOW_SECS = 0.75f; // landing to landing
		static constexpr int MAX_MULT = 3;          // link 4 and later pay 3x

		// Anti-farming DRAFTS (2026-12-05, user-requested). All off by default; none is chosen yet.
		struct AntiFarm {
			float cooldownSecs = 0;    // a new chain pays nothing if it starts within this long after the car's last paid link
			float aimFloor = 1;        // pay x (aimFloor + (1 - aimFloor) * max(0, cos(velocity, car -> ball))); 1 = off
			float touchWindowSecs = 0; // > 0: pay is held and released only if the car touches the ball within this long of its last link
			float budget = 0;          // > 0: each car can bank at most this many units of pay ...
			float refillPerSec = 0;    // ... and gets them back at this rate
		};

		WavedashChainReward() = default;
		explicit WavedashChainReward(const AntiFarm& antiFarm, bool useTick = false) : anti(antiFarm), useTick(useTick) {}
		// useTick (2026-12-06): links come from the per-tick detector (Player::tickDash*, Telemetry/WavedashTickProbe.h), so a dodge that begins and
		// lands inside one decision step counts, and the 0.75 s window is measured landing tick to landing tick. Legacy mode samples once per step.

		virtual void Reset(const GameState& initialState) override {
			if (!useTick) gain.Reset(initialState);
			cars.clear();
		}

		virtual void PreStep(const GameState& state) override {
			if (!useTick) gain.PreStep(state);
			for (const Player& p : state.players) {
				Chain& c = cars[p.carId];
				if (p.isDemoed || !p.prev) {
					c = Chain();
					continue;
				}
				c.clock += state.deltaTime;
				c.pay = 0;
				if (anti.budget > 0)
					c.spent = RS_MAX(0.f, c.spent - anti.refillPerSec * state.deltaTime);
				if (useTick) {
					if (p.tickDodgeLandings > 0 && p.tickDashTick >= 0) {
						// exact landing time: the step's start plus the landing tick (ticks are 1/120 s)
						const float t = c.clock - state.deltaTime + (p.tickDashTick + 1) / 120.f;
						Land(c, p, state, p.tickDashValue, p.tickDashAim, t, 0.5f / 120.f);
					}
				} else if (WavedashReward::Condition(p)) {
					Land(c, p, state, gain.GetReward(p, state, false), AimOf(p, state), c.clock, state.deltaTime * 0.5f);
				}
				if (anti.touchWindowSecs > 0 && c.held > 0) {
					if (c.clock - c.last > anti.touchWindowSecs + state.deltaTime * 0.5f) {
						c.held = 0;
					} else if (p.ballTouchedStep) {
						c.pay = c.held;
						c.held = 0;
					}
				}
			}
		}

		virtual float GetReward(const Player& player, const GameState& state, bool isFinal) override {
			auto it = cars.find(player.carId);
			return it == cars.end() ? 0.f : it->second.pay;
		}

		// links in the car's current chain (0 = none), for tests and telemetry
		int Links(uint32_t carId) const {
			auto it = cars.find(carId);
			return it == cars.end() ? 0 : it->second.links;
		}

	private:
		struct Chain {
			float clock = 0, last = 0, pay = 0;
			float lastPaid = -1, held = 0, spent = 0; // anti-farm state
			bool muted = false;
			int links = 0;
		};

		static float AimOf(const Player& p, const GameState& state) {
			const Vec toBall = state.ball.pos - p.pos;
			const float d = toBall.Length(), speed = p.vel.Length();
			return (d > 1e-3f && speed > 1e-3f) ? RS_MAX(0.f, p.vel.Dot(toBall) / (d * speed)) : 0.f;
		}

		// time = landing time on the car's clock; slack = rounding allowance on the window
		void Land(Chain& c, const Player& p, const GameState& state, float value, float aimCos, float time, float slack) {
			if (value < MIN_VALUE) {
				c.links = 0;
				return;
			}
			// slack so float accumulation cannot move the boundary
			const bool chained = c.links > 0 && time - c.last <= WINDOW_SECS + slack;
			c.links = chained ? c.links + 1 : 1;
			c.last = time;
			if (!chained)
				c.muted = anti.cooldownSecs > 0 && c.lastPaid >= 0 && time - c.lastPaid < anti.cooldownSecs;
			if (c.links < 2 || c.muted)
				return;
			float pay = value * RS_MIN(c.links - 1, MAX_MULT);
			if (anti.aimFloor < 1)
				pay *= anti.aimFloor + (1 - anti.aimFloor) * aimCos;
			if (pay <= 0)
				return;
			c.lastPaid = time;
			if (anti.budget > 0) {
				pay = RS_MIN(pay, RS_MAX(0.f, anti.budget - c.spent));
				c.spent += pay;
			}
			if (anti.touchWindowSecs > 0)
				c.held += pay;
			else
				c.pay = pay;
		}

		AntiFarm anti;
		bool useTick = false;
		WavedashGainReward gain;
		std::unordered_map<uint32_t, Chain> cars;
	};
}
