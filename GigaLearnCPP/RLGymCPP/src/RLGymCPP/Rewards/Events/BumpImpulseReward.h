#pragma once
#include "../Reward.h"
#include "../../Math.h"
#include "../../CommonValues.h"
#include "../RewardMath.h"
#include <cmath>
#include <unordered_map>

namespace RLGC {

	// BumpImpulseReward (2026-12-11, user-directed: "bump impulse rewards on opponents", impulse = the hit's speed change on the opponent, plus
	// tripping up a recovering opponent that is not on the ground yet). Spec + farming probe: docs/reward_scenarios/BumpImpulseReward_2026-12-11.md,
	// tests: tests/test_bump_impulse.cpp.
	//
	// Pays the BUMPER, on the step an enemy NON-DEMO bump happens (EnvSet::_BumpCallback sets eventState.bump for the bumper and .bumped for the
	// victim, enemies only). Demos are skipped: DemoReward / OffensiveDemoReward already pay them (a demo step also sets .bump).
	//
	//   impulse  = how much the hit changed the victim's velocity this step, in uu/s, MINUS what a free car changes anyway (gravity when airborne,
	//              throttle/boost: FREE_ACCEL x dt). Horizontal change always counts; the vertical change counts only when the victim is airborne
	//              both before and after (a landing or a floor/wall bounce would otherwise add its own vertical stop).
	//   value    = clamp((impulse - MIN_IMPULSE) / (FULL_IMPULSE - MIN_IMPULSE), 0, 1)          0 below MIN_IMPULSE, 1 at FULL_IMPULSE and above
	//   airborne = AIR_MULT when the victim was NOT on the ground before the hit and was below AIR_Z_MAX (a car still falling or recovering
	//              that the hit knocks off its landing); 1 otherwise. Cars high in the air are left at 1 (that is an air challenge, not a trip).
	//   pays     = value x airborne     (max AIR_MULT)
	//
	// FARM GUARDS: (1) a per-(bumper, victim) cooldown PAIR_COOLDOWN_S: a second hit on the same car inside it pays 0 (and does NOT restart the
	// clock); (2) demos and teammate hits are excluded; (3) the value is zero at or below MIN_IMPULSE (the engine's own floor, so only a harder-than-minimum hit pays; a ram at 300 uu/s reads about 0.07, at 1900 about 0.7, full only near 4000 uu/s of closing speed); (4) it is meant to
	// be wrapped in ZeroSumReward, so in mirror play the income nets ~0 and the victim pays the matching negative.
	// Not a potential: one-shot per hit, so it can be gated; never negative for the bumper.
	class BumpImpulseReward : public Reward {
	public:
		static constexpr float MIN_IMPULSE = 1150.f;     // uu/s: the engine floor (measured: a 300 uu/s ram already reads ~1210 at 30 Hz, 1134 at 15 Hz); 1100 -> 1150 on 2026-12-12 (user) so a gentle tap at 30 Hz pays 0
		static constexpr float FULL_IMPULSE = 2600.f;    // uu/s: pays full. Measured on RocketSim (tests/test_bump_impulse_engine.cpp): impulse ~ 1100 + 0.55 x ram speed
		static constexpr float FREE_ACCEL = 1700.f;      // uu/s^2: throttle (1600) / boost (991) allowance subtracted as dt x this
		static constexpr float AIR_MULT = 2.0f;
		static constexpr float AIR_Z_MAX = 900.f;        // uu: below this the airborne victim counts as "recovering"
		static constexpr float PAIR_COOLDOWN_S = 3.0f;

		struct Sample {
			bool valid = false;
			float impulse = 0, value = 0, airMult = 1, pays = 0;
			bool onCooldown = false;
		};

		void Reset(const GameState&) override { lastPaid.clear(); clock = 0.0; }
		void PreStep(const GameState& state) override { clock += state.deltaTime; }

		virtual float GetReward(const Player& player, const GameState& state, bool isFinal) override {
			Sample s = Evaluate(player, state, true);
			return s.pays;
		}

		// Everything about one bumper's hit this step. commit = true records the payment time (the reward does, the telemetry does not).
		Sample Evaluate(const Player& bumper, const GameState& state, bool commit) {
			Sample out;
			if (!bumper.eventState.bump || bumper.eventState.demo) return out;
			const Player* victim = FindVictim(bumper, state);
			if (!victim || !victim->prev) return out;
			out.valid = true;
			const float dt = RS_MAX(state.deltaTime, 1e-4f);
			const Player& before = *victim->prev;
			Vec dv = victim->vel - before.vel;
			const bool airBoth = !before.isOnGround && !victim->isOnGround;
			float hx = dv.x, hy = dv.y, vz = 0.f;
			if (airBoth) vz = dv.z - CommonValues::GRAVITY_Z * dt;   // add gravity back: -650 * dt was always there
			float mag = sqrtf(hx * hx + hy * hy + vz * vz);
			out.impulse = RS_MAX(0.f, mag - FREE_ACCEL * dt);
			out.value = RS_CLAMP((out.impulse - MIN_IMPULSE) / (FULL_IMPULSE - MIN_IMPULSE), 0.f, 1.f);
			out.airMult = (!before.isOnGround && before.pos.z < AIR_Z_MAX) ? AIR_MULT : 1.f;
			out.pays = out.value * out.airMult;
			const uint64_t key = ((uint64_t)bumper.carId << 32) | (uint64_t)victim->carId;
			auto it = lastPaid.find(key);
			if (it != lastPaid.end() && clock - it->second < PAIR_COOLDOWN_S) {
				out.onCooldown = true; out.pays = 0.f;
			} else if (commit && out.pays > 0.f) {
				lastPaid[key] = clock;
			}
			return out;
		}

		// The enemy this bumper hit: the flagged-bumped enemy nearest to it (events carry no pair), not demoed this step.
		static const Player* FindVictim(const Player& bumper, const GameState& s) {
			const Player* best = nullptr; float bestD = 1e30f;
			Vec bp = bumper.prev ? bumper.prev->pos : bumper.pos;
			for (auto& v : s.players) {
				if (v.team == bumper.team || !v.eventState.bumped || v.eventState.demoed) continue;
				float d = ((v.prev ? v.prev->pos : v.pos) - bp).Length();
				if (d < bestD) { bestD = d; best = &v; }
			}
			return best;
		}

	private:
		double clock = 0.0;
		std::unordered_map<uint64_t, double> lastPaid;
	};
}
