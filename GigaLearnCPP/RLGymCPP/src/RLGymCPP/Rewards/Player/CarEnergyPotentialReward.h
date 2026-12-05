#pragma once
#include "../Reward.h"
#include "../RewardTrace.h"
#include "../../Math.h"

namespace RLGC {

	// TEMPO CREDIT (2026-07-16, user-directed "energy reward"): the player's total
	// MECHANICAL energy as an exact PBRS potential — Phi ~ (0.5|v|^2 + g*z), r =
	// gamma*Phi(s') - Phi(s). The farmability the raw form invites is removed by
	// construction, not by tuning: telescoping makes every energy-pump loop worth
	// exactly zero (speed up / flip about / slow down nets 0), the ZeroSum wrapper
	// kills co-farming, and gamma MUST match the learner's gaeGamma (stack rule).
	// What it buys is INSTANT, LOCAL credit for momentum decisions: a flip that dies
	// in place prices negative within a step instead of diffusing across the horizon
	// (the measured wavedash-class SNR starvation, MECHANICS.md). PE is included so
	// KE->PE conversion (jumping, climbing) is energy-neutral — this term must never
	// tax aerials. Ball energy is deliberately absent: TouchAccel IS the ball-energy
	// reward. STORED BOOST is in the sum since 2026-07-19 (see Phi): fuel is energy,
	// so the potential is indifferent between holding and spending it — the dump-
	// into-ground-speed incentive the boost-free form created is gone.
	class CarEnergyPotentialReward : public Reward {
	public:
		float gamma;
		// boostScale (2026-11-29): weight of stored boost inside the potential (1 = full tank worth supersonic KE). Above 1 makes holding and
		// collecting boost worth more and spending it cost more; Phi is still a function of state, so the term stays exact PBRS.
		float boostScale;
		// linearBoost (2026-12-02, user-directed after the flip audit docs/reward_scenarios/CarEnergyPotential_FlipAudit_2026-12-01.md): the stored-boost
		// energy is boost/100 instead of the concave sqrt curve. The sqrt curve made the last boost points 8x dearer than the first (3.2 against 0.39 weighted
		// at scale 2.0), so boosting when low was a net loss while a dodge was free energy. Linear prices every point the same (boostScale x 0.35 weighted at
		// weight 35). Still a function of state, so still exact PBRS. Default false: every earlier test and run keeps the sqrt curve.
		bool linearBoost;
		// motionScale (2026-12-04): weight of KE + PE inside the potential. 1 = the original term; 0 leaves stored boost only (BoostPotentialReward below).
		float motionScale;
		// No default for gamma: it MUST match the learner's gaeGamma (stack rule)
		explicit CarEnergyPotentialReward(float gamma, float boostScale = 1.f, bool linearBoost = false, float motionScale = 1.f)
			: gamma(gamma), boostScale(boostScale), linearBoost(linearBoost), motionScale(motionScale) {}

		static float Phi(const Player& p, float boostScale = 1.f, bool linearBoost = false, float motionScale = 1.f) {
			constexpr float KE_NORM = 0.5f * 2300.f * 2300.f; // KE at supersonic ~ 1.0
			float ke = 0.5f * p.vel.LengthSq();
			float pe = 650.f * RS_MAX(0.f, p.pos.z - 17.f);   // g = 650 uu/s^2
			// STORED BOOST IS ENERGY (2026-07-19, measured fix): without this term the
			// potential valued fuel at zero, so dumping boost into ground speed was free
			// energy gain and holding it was worthless - and the 29.3B aerial census
			// caught the consequence: mean boost at aerial opportunities collapsed
			// 54 -> 18 while takeoff ATTEMPTS rose 8x (the bot wants to go up, arrives
			// empty). SQRT-shaped (RLGym-PPO guide's scarcity curve, adopted same day):
			// the marginal value of fuel is highest near empty - exactly where the
			// census caught the failure - and cheap near full, so the term defends a
			// working reserve without paying for hoarding, and small pads become
			// automatically worth detouring for when low. Full tank = 1.0 = supersonic
			// KE. Still exact PBRS: ANY Phi telescopes - unfarmable; pad pickups are
			// real player actions (the demo-respawn tank stays guarded in GetReward).
			// Pickup credit intentionally overlaps GuardedPickupBoost - this term adds
			// the SPEND side of the ledger, which a pickup reward cannot express.
			// Softened near empty: (sqrt(0.01b + 0.01) - 0.1) / 0.905 keeps 0 at empty and 1.0 at full
			// (0.905 = sqrt(1.01) - 0.1) but caps the slope at empty, so draining the last 2 boost costs
			// ~0.087 per step instead of 0.148 under plain sqrt(0.01b)
			float be = (linearBoost ? p.boost * 0.01f : (sqrtf(0.01f * p.boost + 0.01f) - 0.1f) / 0.905f) * KE_NORM; // boost 0-100 -> 0..KE_NORM, concave (sqrt) or linear
			return (motionScale * (ke + pe) + boostScale * be) / KE_NORM;
		}

		virtual float GetReward(const Player& player, const GameState& state, bool isFinal) override {
			if (!state.prev || !player.prev) {
				if (trace) trace->Gate(player.carId, "has_prev", false, "first step of the episode");
				return 0;
			}
			// Demo/respawn teleports are not the player's action
			if (player.isDemoed || player.isDemoed != player.prev->isDemoed) {
				if (trace) trace->Gate(player.carId, "not_demo_transition", false, "demoed, or demo state changed (teleport is not the player's action)");
				return 0;
			}
			// Terminal: on a goal step Phi(s') = 0, so the episode leaves no energy bonus behind.
			// Truncations still bootstrap, so they keep the full gamma * Phi(s').
			float phiNext = state.goalScored ? 0.f : Phi(player, boostScale, linearBoost, motionScale);
			if (trace) {
				trace->Gate(player.carId, "has_prev", true);
				trace->Gate(player.carId, "not_demo_transition", true);
				trace->Gate(player.carId, "not_goal_step", !state.goalScored, state.goalScored ? "Phi(s') = 0 on the goal step" : "");
				trace->Component(player.carId, "phi_prev", Phi(*player.prev, boostScale, linearBoost, motionScale));
				trace->Component(player.carId, "phi_next", phiNext);
				trace->Component(player.carId, "gamma", gamma);
				trace->Point(player.carId, TraceRole::Phi, player.pos);
			}
			return gamma * phiNext - Phi(*player.prev, boostScale, linearBoost, motionScale);
		}
	};

	// The stored-boost half of the car energy, split out (2026-12-04, user-directed, docs/CAR_ENERGY_TRIM.md) so motion and fuel carry separate weights and
	// separate reward-share panels. Phi = boost / 100 (linear) or the softened sqrt curve; same demo and goal-step guards, still exact PBRS.
	// CarEnergyPotentialReward(gamma, 0, linear) at weight w plus this at weight w x s equals the old CarEnergyPotentialReward(gamma, s, linear) at weight w.
	class BoostPotentialReward : public CarEnergyPotentialReward {
	public:
		explicit BoostPotentialReward(float gamma, bool linearBoost = true) : CarEnergyPotentialReward(gamma, 1.f, linearBoost, 0.f) {}
	};

}
