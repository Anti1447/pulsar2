#pragma once
#include "../Framework.h"

#include <cmath>
#include <vector>

// Tick-level wavedash detector (2026-12-06, user-directed). The decision step is 4 ticks (30 Hz); WavedashReward::Condition samples once per step,
// so a dodge that starts and lands inside one step (a last-moment dodge) is invisible to it. Measured 2026-12-06: the 30 Hz rule sees 44-55% of
// dodge landings and misses the ones that add speed (+330 to +390 uu/s hidden vs about -15 seen). EnvSet steps the probed arenas one tick at a
// time (same physics, tests/test_wavedash_tick_probe.cpp) and this watches every tick, applying the SAME rules as WavedashGainReward:
//   landing   = on the ground, previous tick a dodge in the air (WavedashReward::Condition per tick), and a dodge began since the last landing
//   reference = best energy (|v|^2 + 2 g z) over the 120 ticks (1 s) of non-dodging motion before the dodge began
//   value     = Value(reference, landing pos, landing vel, ball pos at the landing tick)
// The result is written into Player::tickDash* each step. Rewards that read it (useTick) pay hidden dashes; the 30 Hz rewards never read it.
namespace RLGC {
	namespace WavedashTickProbe {
		inline bool enabled = false; // set in main(); off for viewers and tools

		// The WavedashGainReward formula, kept here so EnvSet.h need not include the reward headers (they pull in a second `Math` namespace).
		// Energy / Value call these, so there is one copy; tests/test_wavedash_tick_probe.cpp pins the numbers.
		constexpr float FULL_GAIN = 500.f, BALL_BONUS = 0.40f, WINDOW_SECS = 1.0f, GRAVITY = 650.f;
		inline float Energy(const Vec& vel, float z) { return vel.Dot(vel) + 2 * GRAVITY * z; }
		inline float Value(float referenceEnergy, const Vec& pos, const Vec& vel, const Vec& ballPos) {
			const float expected = sqrtf(RS_MAX(0.f, referenceEnergy - 2 * GRAVITY * pos.z));
			const float speed = vel.Length();
			const float gain = RS_CLAMP((speed - expected) / FULL_GAIN, 0.f, 1.f);
			if (gain <= 0)
				return 0;
			const Vec toBall = ballPos - pos;
			const float distance = toBall.Length();
			const float aim = (distance > 1e-3f && speed > 1e-3f) ? RS_MAX(0.f, vel.Dot(toBall) / (distance * speed)) : 0.f;
			return gain * (1 + BALL_BONUS * aim);
		}

		struct Car {
			bool init = false, ground = true, flipping = false, armed = false;
			float prevEnergy = 0, reference = 0, preSpeed = 0;
			Vec prevVel;
			// ring of (tick, energy) for ticks outside a dodge
			int ticks = 0, head = 0, count = 0;
			int ringTick[128] = {};
			float ringEnergy[128] = {};
			// per-step outputs
			int landings = 0, landTick = -1;
			float gain = 0, value = 0, aim = 0;
			// mechanic probe (2026-12-06, measurement only): persistent
			bool hadReset = false;
			int lastTouch = -1000, lastResetEdge = -1000; // absolute tick indices (ticks)
			// mechanic probe: per-step outputs
			int touches = 0, bigJumpTouches = 0, resetEdges = 0, resetAfterTouch = 0, resetUsedFast = 0, dodgeStarts = 0;
			int dodgeSoonAfterTouch = 0, touchThenDodgeSameStep = 0, dodgeThenTouchSameStep = 0;
			float maxBallJump = 0;
			int stepFirstTouch = -1, stepFirstDodge = -1;
		};

		inline float Horizontal(const Vec& v) { return sqrtf(v.x * v.x + v.y * v.y); }
		inline void Clear(Car& c) { c = Car(); }
		inline void BeginStep(Car& c, const CarState& s) {
			if (!c.init) {
				c = Car();
				c.init = true;
				c.ground = s.isOnGround; c.flipping = s.isFlipping; c.prevVel = s.vel; c.prevEnergy = Energy(s.vel, s.pos.z); c.preSpeed = Horizontal(s.vel);
			}
			c.landings = 0; c.landTick = -1; c.gain = 0; c.value = 0; c.aim = 0;
			c.touches = c.bigJumpTouches = c.resetEdges = c.resetAfterTouch = c.resetUsedFast = c.dodgeStarts = 0;
			c.dodgeSoonAfterTouch = c.touchThenDodgeSameStep = c.dodgeThenTouchSameStep = 0;
			c.maxBallJump = 0; c.stepFirstTouch = c.stepFirstDodge = -1;
		}

		// Call after each tick with the car state. Returns true when this tick is a dodge landing that the reward would pay (the caller then
		// reads the ball and calls Landed()).
		inline bool Tick(Car& c, const CarState& s) {
			if (s.isDemoed) { const int keep = c.ticks; Clear(c); c.init = true; c.ticks = keep; return false; }
			const bool wasDodging = c.flipping && !c.ground;
			if (!wasDodging) {
				c.ringTick[c.head] = c.ticks; c.ringEnergy[c.head] = c.prevEnergy; c.head = (c.head + 1) & 127; if (c.count < 128) c.count++;
				if (s.isFlipping) { // a dodge begins: fix the reference before its impulse counts
					c.reference = 0;
					for (int i = 0; i < c.count; i++)
						if (c.ticks - c.ringTick[i] <= 120)
							c.reference = RS_MAX(c.reference, c.ringEnergy[i]);
					c.armed = true;
					c.preSpeed = Horizontal(c.prevVel);
				}
			}
			const bool landed = s.isOnGround && wasDodging && c.armed;
			if (landed) c.armed = false;
			c.ground = s.isOnGround; c.flipping = s.isFlipping; c.prevVel = s.vel; c.prevEnergy = Energy(s.vel, s.pos.z);
			c.ticks++;
			return landed;
		}

		inline void Landed(Car& c, const CarState& s, const Vec& ballPos, int tickInStep) {
			c.landings++;
			c.landTick = tickInStep;
			c.gain += Horizontal(s.vel) - c.preSpeed;
			c.value = Value(c.reference, s.pos, s.vel, ballPos);
			const Vec toBall = ballPos - s.pos;
			const float d = toBall.Length(), speed = s.vel.Length();
			c.aim = (d > 1e-3f && speed > 1e-3f) ? RS_MAX(0.f, s.vel.Dot(toBall) / (d * speed)) : 0.f;
		}

		// Mechanic probe (2026-12-06, user-directed, MEASUREMENT ONLY): timing-dependent mechanics seen at tick resolution, so the 30 Hz detectors
		// (FlipResetTouchReward::ResetAfterTouch, ballTouchedStep) can be compared with the truth. Call AFTER Tick() for the same tick, with this
		// tick's touch flag (car->_ballHitInfo.tickCountWhenHit == arena->tickCount - 1) and the ball's velocity change over the tick.
		//   big-jump touch : a touch tick on which the ball's velocity changed by >= BIG_JUMP uu/s (pinch candidates: one tick of squeeze)
		//   reset edge     : HasFlipReset() false -> true on this tick; "after touch" when this car touched within the last 4 ticks
		//   used fast      : a dodge begins within 8 ticks of a reset edge (a reset that a step-level sampler may never see)
		//   dodge soon after touch : a dodge begins within 8 ticks after a touch (musty / flick candidates)
		//   same-step order: both a touch and a dodge start in this step; which came first
		constexpr float BIG_JUMP = 1500.f;
		constexpr int FAST_TICKS = 8;
		// `ticks` of the car was already advanced by Tick(), so the current tick index is c.ticks - 1.
		inline void MechTick(Car& c, const CarState& s, bool dodgeStart, bool touch, float ballJump, int tickInStep) {
			const int now = c.ticks - 1;
			const bool reset = s.HasFlipReset();
			if (reset && !c.hadReset) {
				c.resetEdges++;
				c.lastResetEdge = now;
				if (now - c.lastTouch <= 4) c.resetAfterTouch++;
			}
			c.hadReset = reset;
			if (touch) {
				c.touches++;
				if (ballJump >= BIG_JUMP) c.bigJumpTouches++;
				if (ballJump > c.maxBallJump) c.maxBallJump = ballJump;
				c.lastTouch = now;
				if (c.stepFirstTouch < 0) c.stepFirstTouch = tickInStep;
			}
			if (dodgeStart) {
				c.dodgeStarts++;
				if (now - c.lastResetEdge <= FAST_TICKS) c.resetUsedFast++;
				if (now - c.lastTouch <= FAST_TICKS) c.dodgeSoonAfterTouch++;
				if (c.stepFirstDodge < 0) c.stepFirstDodge = tickInStep;
			}
			if (c.stepFirstTouch >= 0 && c.stepFirstDodge >= 0) {
				c.touchThenDodgeSameStep = c.stepFirstTouch <= c.stepFirstDodge ? 1 : 0;
				c.dodgeThenTouchSameStep = c.stepFirstTouch > c.stepFirstDodge ? 1 : 0;
			}
		}
	}
}
