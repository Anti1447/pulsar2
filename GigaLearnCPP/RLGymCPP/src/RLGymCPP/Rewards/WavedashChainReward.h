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
		explicit WavedashChainReward(const AntiFarm& antiFarm) : anti(antiFarm) {}

		virtual void Reset(const GameState& initialState) override {
			gain.Reset(initialState);
			cars.clear();
		}

		virtual void PreStep(const GameState& state) override {
			gain.PreStep(state);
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
				if (WavedashReward::Condition(p))
					Land(c, p, state);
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

		void Land(Chain& c, const Player& p, const GameState& state) {
			const float value = gain.GetReward(p, state, false);
			if (value < MIN_VALUE) {
				c.links = 0;
				return;
			}
			// half a step of slack so float accumulation cannot move the boundary
			const bool chained = c.links > 0 && c.clock - c.last <= WINDOW_SECS + state.deltaTime * 0.5f;
			c.links = chained ? c.links + 1 : 1;
			c.last = c.clock;
			if (!chained)
				c.muted = anti.cooldownSecs > 0 && c.lastPaid >= 0 && c.clock - c.lastPaid < anti.cooldownSecs;
			if (c.links < 2 || c.muted)
				return;
			float pay = value * RS_MIN(c.links - 1, MAX_MULT);
			if (anti.aimFloor < 1) {
				const Vec toBall = state.ball.pos - p.pos;
				const float d = toBall.Length(), speed = p.vel.Length();
				const float aim = (d > 1e-3f && speed > 1e-3f) ? RS_MAX(0.f, p.vel.Dot(toBall) / (d * speed)) : 0.f;
				pay *= anti.aimFloor + (1 - anti.aimFloor) * aim;
			}
			if (pay <= 0)
				return;
			c.lastPaid = c.clock;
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
		WavedashGainReward gain;
		std::unordered_map<uint32_t, Chain> cars;
	};
}
