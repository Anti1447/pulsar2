#pragma once
#include "../Rewards/WavedashChainReward.h"

#include <unordered_map>

// Wavedash rate and chain share (2026-12-05, user-directed). Measurement only; one tracker per arena, Step() on EVERY state of that arena.
//   wavedash   = a dodge landing (WavedashReward::Condition)
//   productive = a wavedash whose WavedashGainReward value is at least WavedashChainReward::MIN_VALUE (what a chain link needs)
//   chain      = a wavedash followed by the next one within WavedashChainReward::WINDOW_SECS (landing to landing). For the productive
//                share the next landing must also be productive; a weak dodge landing in between ends it, as in the reward.
// Each wavedash is resolved once: 1 when the follow-up lands, 0 when the window runs out or the car is demolished. A wavedash still
// open when the episode ends is dropped.
namespace RLGC {
	namespace WavedashChainTelemetry {
		struct Out {
			bool landed = false, productive = false;
			int chained = -1, productiveChained = -1; // -1 = nothing resolved this step, else 0 / 1 for an earlier wavedash
		};

		class Arena {
		public:
			void Step(const GameState& state) {
				if (!state.prev) {
					gain.Reset(state);
					cars.clear();
				}
				gain.PreStep(state);
				for (const Player& p : state.players) {
					Car& c = cars[p.carId];
					c.out = Out();
					if (p.isDemoed) {
						if (c.open >= 0) c.out.chained = 0;
						if (c.openProductive >= 0) c.out.productiveChained = 0;
						c.open = c.openProductive = -1;
						continue;
					}
					if (!p.prev)
						continue;
					c.clock += state.deltaTime;
					const float limit = WavedashChainReward::WINDOW_SECS + state.deltaTime * 0.5f;
					const bool landed = WavedashReward::Condition(p);
					const bool productive = landed && gain.GetReward(p, state, false) >= WavedashChainReward::MIN_VALUE;
					Resolve(c.open, c.out.chained, c.clock, limit, landed, true);
					Resolve(c.openProductive, c.out.productiveChained, c.clock, limit, landed, productive);
					c.out.landed = landed;
					c.out.productive = productive;
					if (landed) c.open = c.clock;
					if (productive) c.openProductive = c.clock;
				}
			}

			Out Get(uint32_t carId) const {
				auto it = cars.find(carId);
				return it == cars.end() ? Out() : it->second.out;
			}

		private:
			static void Resolve(float& open, int& result, float clock, float limit, bool landed, bool counts) {
				if (open < 0)
					return;
				const bool late = clock - open > limit;
				if (!late && !landed)
					return;
				result = !late && counts;
				open = -1;
			}
			struct Car {
				float clock = 0, open = -1, openProductive = -1;
				Out out;
			};
			WavedashGainReward gain;
			std::unordered_map<uint32_t, Car> cars;
		};

		// 2026-12-06: the same measurements from the per-tick detector (Player::tickDash*), so a dodge that begins and lands inside one step counts
		// and the window is exact. Call once per state of the arena, like Arena::Step.
		class TickArena {
		public:
			// windowSecs (2026-12-08, user-requested): the chain window this tracker measures with; <= 0 or omitted = WavedashChainReward::WINDOW_SECS.
			// Run one tracker at the default for comparability and one at the reward's configured window to see what the reward actually chains.
			explicit TickArena(float windowSecs = WavedashChainReward::WINDOW_SECS) : windowSecs(windowSecs > 0 ? windowSecs : WavedashChainReward::WINDOW_SECS) {}
			float WindowSecs() const { return windowSecs; }

			void Step(const GameState& state) {
				if (!state.prev)
					cars.clear();
				for (const Player& p : state.players) {
					Car& c = cars[p.carId];
					c.out = Out();
					if (p.isDemoed) {
						if (c.open >= 0) c.out.chained = 0;
						if (c.openProductive >= 0) c.out.productiveChained = 0;
						c.open = c.openProductive = -1;
						continue;
					}
					if (!p.prev)
						continue;
					c.clock += state.deltaTime;
					const float limit = windowSecs + 0.5f / 120.f;
					const bool landed = p.tickDodgeLandings > 0 && p.tickDashTick >= 0;
					const float t = landed ? c.clock - state.deltaTime + (p.tickDashTick + 1) / 120.f : c.clock;
					const bool productive = landed && p.tickDashValue >= WavedashChainReward::MIN_VALUE;
					Resolve(c.open, c.out.chained, t, limit, landed, true);
					Resolve(c.openProductive, c.out.productiveChained, t, limit, landed, productive);
					c.out.landed = landed;
					c.out.productive = productive;
					if (landed) c.open = t;
					if (productive) c.openProductive = t;
				}
			}

			Out Get(uint32_t carId) const {
				auto it = cars.find(carId);
				return it == cars.end() ? Out() : it->second.out;
			}

		private:
			static void Resolve(float& open, int& result, float t, float limit, bool landed, bool counts) {
				if (open < 0)
					return;
				const bool late = t - open > limit;
				if (!late && !landed)
					return;
				result = !late && counts;
				open = -1;
			}
			struct Car {
				float clock = 0, open = -1, openProductive = -1;
				Out out;
			};
			float windowSecs = WavedashChainReward::WINDOW_SECS;
			std::unordered_map<uint32_t, Car> cars;
		};
	}
}
