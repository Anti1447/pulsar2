#pragma once
#include "Reward.h"
#include "../CommonValues.h"
#include "RewardTiming.h"
#include <atomic>
#include <cstdint>
#include <vector>

// CompletedPassReward (2026-12-09, user-approved "A"; replaces PassingSetupReward + ReceivingPassReward,
// see docs/reward_scenarios/PassingRewards_2026-12-09.md). Pays only for a pass that actually arrived:
// a car releases the ball, and a teammate who was away from it at that moment gets the NEXT touch after the
// ball has travelled far enough. Passer and receiver are paid once each. No per-step pay, no penalty.
// Team modes only (1v1 can never pay). Intended wrapper: ZeroSumReward.

namespace RLGC {

	class CompletedPassReward : public Reward {
	public:
		static constexpr float MIN_RELEASE_SPEED = 400.f;  // uu/s
		static constexpr float MIN_SPACING = 800.f;        // receiver's distance from the ball at release
		static constexpr float MIN_TRAVEL = 800.f;         // ball displacement, release -> reception
		static constexpr float WINDOW_SECS = 2.5f;
		static constexpr float TEAM_COOLDOWN_SECS = 3.f;
		static constexpr float PROGRESS_FULL = 3000.f;     // goalward uu for the full bonus
		static constexpr float BASE_PAY = 1.f, PROGRESS_PAY = 1.f;

		// completions since the last read, across all arenas (telemetry)
		inline static std::atomic<int> s_completions{ 0 };
		static int TakeCompletions() { return s_completions.exchange(0); }

	private:
		struct Pending {
			bool active = false;
			uint32_t passer = 0;
			Vec releasePos = {};
			float age = 0;
			std::vector<uint32_t> eligible; // teammates >= MIN_SPACING from the ball at release
		};
		struct Payout { uint32_t carId; float amount; };

		Pending _pending[2];
		float _cooldown[2] = {};
		std::vector<Payout> _payouts; // this step only

		static float DistToTargetGoal(Team team, const Vec& pos) {
			Vec goal = team == Team::BLUE ? CommonValues::ORANGE_GOAL_CENTER : CommonValues::BLUE_GOAL_CENTER;
			return (goal - pos).Length();
		}

	public:
		virtual void Reset(const GameState&) override {
			_pending[0] = Pending(); _pending[1] = Pending();
			_cooldown[0] = _cooldown[1] = 0;
			_payouts.clear();
		}

		virtual void PreStep(const GameState& state) override {
			float dt = StepDt(state);
			_payouts.clear();
			for (int t = 0; t < 2; t++) {
				_cooldown[t] -= dt;
				if (_pending[t].active && (_pending[t].age += dt) > WINDOW_SECS)
					_pending[t].active = false;
			}

			const Player* toucher[2] = {};
			int touchers[2] = {};
			for (const auto& p : state.players) {
				if (!p.ballTouchedStep) continue;
				int t = p.team == Team::BLUE ? 0 : 1;
				toucher[t] = &p; touchers[t]++;
			}

			// Both teams on the ball in one step: contested, nobody's pass survives or starts.
			if (touchers[0] && touchers[1]) { _pending[0].active = _pending[1].active = false; return; }

			for (int t = 0; t < 2; t++) {
				if (!touchers[t]) continue;
				_pending[1 - t].active = false; // intercepted

				// Two teammates on it at once is a double commit, not a pass.
				if (touchers[t] > 1) { _pending[t].active = false; continue; }

				const Player& p = *toucher[t];
				Pending& pend = _pending[t];
				if (pend.active && pend.passer != p.carId && _cooldown[t] <= 0) {
					bool eligible = false;
					for (uint32_t id : pend.eligible) eligible |= (id == p.carId);
					if (eligible && (state.ball.pos - pend.releasePos).Length() >= MIN_TRAVEL) {
						float progress = DistToTargetGoal(p.team, pend.releasePos) - DistToTargetGoal(p.team, state.ball.pos);
						float pay = BASE_PAY + PROGRESS_PAY * RS_CLAMP(progress / PROGRESS_FULL, 0.f, 1.f);
						_payouts.push_back({ pend.passer, pay });
						_payouts.push_back({ p.carId, pay });
						_cooldown[t] = TEAM_COOLDOWN_SECS;
						s_completions.fetch_add(1);
					}
				}

				// This touch is the new release point (a carry keeps moving it, so a carry never "travels").
				pend = Pending();
				if (state.ball.vel.Length() < MIN_RELEASE_SPEED) continue;
				for (const auto& m : state.players) {
					if (m.team != p.team || m.carId == p.carId || m.isDemoed) continue;
					if ((m.pos - state.ball.pos).Length() >= MIN_SPACING)
						pend.eligible.push_back(m.carId);
				}
				if (!pend.eligible.empty()) {
					pend.active = true; pend.passer = p.carId; pend.releasePos = state.ball.pos;
				}
			}
		}

		virtual float GetReward(const Player& player, const GameState&, bool) override {
			float r = 0;
			for (const auto& pay : _payouts)
				if (pay.carId == player.carId) r += pay.amount;
			return r;
		}
	};

} // namespace RLGC
