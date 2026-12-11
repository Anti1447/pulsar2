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
			// pinch probe (2026-12-06, measurement only): persistent
			float lastTouchJump = 0;
			int lastTouchSurf = -1; // surface of the last touch's pinch, -1 when that touch was not a pinch
			bool lastTouchGood = false, lastTouchSqueezed = false;
			// pinch probe: per-step outputs. pinchSurf[] indexed by PinchSurface; teamPinch / squeezePinch are TAGS that overlap the surface counts
			int pinches = 0, pinchSurf[6] = {}, goodPinches = 0, pinchTowardNet = 0, teamTouches = 0, teamPinches = 0, squeezeTouches = 0, squeezePinches = 0;
			int jump1000 = 0, jump2500 = 0;
			// 4-tick team window (wider than the agreed 2) and the pinches an opponent squeezed (own pinch, once each): subtract from the totals for the non-squeeze view
			int teamTouches4 = 0, teamPinches4 = 0, sqzOwnPinches = 0, sqzOwnGood = 0, sqzOwnSurf[6] = {};
			float pinchSpeedSum = 0, pinchMaxSpeed = 0;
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
			c.pinches = c.goodPinches = c.pinchTowardNet = c.teamTouches = c.teamPinches = c.squeezeTouches = c.squeezePinches = 0;
			c.jump1000 = c.jump2500 = 0;
			c.teamTouches4 = c.teamPinches4 = c.sqzOwnPinches = c.sqzOwnGood = 0;
			for (int k = 0; k < 6; k++) c.sqzOwnSurf[k] = 0;
			for (int k = 0; k < 6; k++) c.pinchSurf[k] = 0;
			c.pinchSpeedSum = c.pinchMaxSpeed = 0;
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

		// Pinch probe (2026-12-06, user-directed, MEASUREMENT ONLY). Definitions agreed with the user:
		//   pinch        : a touch tick on which the ball's velocity changed by >= PINCH_JUMP (the same flat 1500 uu/s as the big-jump touch; the 1000 and
		//                  2500 tails are counted too so the threshold can be judged from the panels). Labelled by the surface the ball is on (all surfaces).
		//   team pinch   : a touch within PAIR_TICKS (2) ticks of a TEAMMATE's touch, with a pinch-sized jump on either tick (tag; "team touch" is the same without the jump)
		//   squeeze      : the same with an OPPONENT's touch (a 50/50), its own category (tag; "squeeze touch" without the jump)
		//   good pinch   : a pinch whose ball speed afterwards exceeds GOOD_SPEED (2200 uu/s) and whose velocity reaches the opponent goal line within GOAL_HALF_WIDTH
		enum PinchSurface { SURF_GROUND = 0, SURF_SIDE_WALL, SURF_BACK_WALL, SURF_CEILING, SURF_CORNER, SURF_AIR, SURF_N };
		constexpr float PINCH_JUMP = 1500.f, GOOD_SPEED = 2200.f, GOAL_HALF_WIDTH = 1200.f;
		constexpr int PAIR_TICKS = 2;
		inline int Surface(const Vec& p) {
			const float dx = 4096.f - fabsf(p.x), dy = 5120.f - fabsf(p.y);
			if (p.z > 2044.f - 150.f) return SURF_CEILING;
			if (fabsf(p.x) > 3000.f && fabsf(p.y) > 4000.f && dx + dy < 1000.f) return SURF_CORNER;
			if (dx < 200.f) return SURF_SIDE_WALL;
			if (dy < 200.f) return SURF_BACK_WALL;
			if (p.z < 150.f) return SURF_GROUND;
			return SURF_AIR;
		}
		// blue attacks +y, orange -y
		inline bool TowardOpponentNet(const Vec& pos, const Vec& vel, bool blue) {
			const float dir = blue ? 1.f : -1.f;
			if (vel.y * dir < 100.f) return false;
			const float t = (5120.f * dir - pos.y) / vel.y;
			return t >= 0 && fabsf(pos.x + vel.x * t) <= GOAL_HALF_WIDTH;
		}
		inline const char* SurfaceName(int k) {
			static const char* n[SURF_N] = { "Ground", "Side Wall", "Back Wall", "Ceiling", "Corner", "Air" };
			return n[k];
		}
		// Own-car part; call after MechTick for the same tick.
		inline void PinchTick(Car& c, bool touch, float ballJump, const BallState& ball, bool blue) {
			if (!touch) return;
			c.lastTouchJump = ballJump; c.lastTouchSurf = -1; c.lastTouchGood = false; c.lastTouchSqueezed = false;
			if (ballJump >= 1000.f) c.jump1000++;
			if (ballJump >= 2500.f) c.jump2500++;
			if (ballJump < PINCH_JUMP) return;
			const float speed = ball.vel.Length();
			const bool toward = TowardOpponentNet(ball.pos, ball.vel, blue);
			c.pinches++;
			c.lastTouchSurf = Surface(ball.pos);
			c.pinchSurf[c.lastTouchSurf]++;
			c.pinchSpeedSum += speed;
			if (speed > c.pinchMaxSpeed) c.pinchMaxSpeed = speed;
			if (toward) c.pinchTowardNet++;
			if (toward && speed > GOOD_SPEED) { c.goodPinches++; c.lastTouchGood = true; }
		}
		constexpr int PAIR_TICKS_WIDE = 4;
		inline void SqueezeOwn(Car& c) { // an opponent touched within the window of this car's last touch: if that touch was a pinch, count it once as squeezed
			if (c.lastTouchSurf < 0 || c.lastTouchSqueezed) return;
			c.lastTouchSqueezed = true; c.sqzOwnPinches++; c.sqzOwnSurf[c.lastTouchSurf]++;
			if (c.lastTouchGood) c.sqzOwnGood++;
		}
		// Pair part: `a` touched on this tick (after PinchTick), `b` is another car. Credits BOTH cars once for the event: the later toucher's tick is
		// the one that sees it, so the earlier toucher is credited here too. `sameTeam` selects team vs squeeze.
		inline void PinchPair(Car& a, Car& b, bool sameTeam, float ballJump) {
			const int now = a.ticks - 1;
			if (b.lastTouch >= 0 && b.lastTouch <= now && now - b.lastTouch <= PAIR_TICKS_WIDE && sameTeam) { // 4-tick team window (superset of the 2-tick one)
				const bool wide = ballJump >= PINCH_JUMP || b.lastTouchJump >= PINCH_JUMP;
				a.teamTouches4++; if (b.lastTouch != now) b.teamTouches4++;
				if (wide) { a.teamPinches4++; if (b.lastTouch != now) b.teamPinches4++; }
			}
			if (b.lastTouch < 0 || now - b.lastTouch > PAIR_TICKS || b.lastTouch > now) return;
			if (!sameTeam) { SqueezeOwn(a); if (b.lastTouch != now) SqueezeOwn(b); }
			const bool pinch = ballJump >= PINCH_JUMP || b.lastTouchJump >= PINCH_JUMP;
			const bool both = b.lastTouch != now; // a same-tick pair is seen from both cars' own passes: credit only `a` then
			if (sameTeam) { a.teamTouches++; if (both) b.teamTouches++; if (pinch) { a.teamPinches++; if (both) b.teamPinches++; } }
			else { a.squeezeTouches++; if (both) b.squeezeTouches++; if (pinch) { a.squeezePinches++; if (both) b.squeezePinches++; } }
		}
	}
}
