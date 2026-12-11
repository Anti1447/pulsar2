#pragma once
#include "Reward.h"
#include "../Gamestates/GameState.h"
#include "../Telemetry/WavedashTickProbe.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace RLGC {

// ============================================================================
// PINCH REWARD  (DRAFT, NOT REGISTERED; 2026-12-06, user-requested)
// Two flavours of one class: GroundPinchReward (ball on the ground when pinched) and WallPinchReward (side wall, back wall, corner, ceiling).
//
// A pinch is the tick-level event of Telemetry/WavedashTickProbe.h: a touch tick where the ball's speed changes by >= PINCH_JUMP (1500 uu/s). The
// surface is read from the BALL position at that tick (Surface()). This reward reads the per-step Player::tick* fields, so it only works while
// WavedashTickProbe::enabled (the trainer); without the probe every term is 0 (never a false payment).
//
// Value of one pinch (priority order requested by the user):
//   tier  = 1.0   the ball is heading to the opponent net (inside the goal mouth +- 1200 uu at the goal line; WavedashTickProbe::TowardOpponentNet)
//         = 0.25  the ball only heads toward the opponent's side (post-pinch ball velocity along the attack axis >= sideSpeed, default 500 uu/s)
//         = 0     otherwise (sideways, backward, at your own net)
//   speed = clamp(ball speed after the pinch / 2500, 0.5, 1.5)    (2500 uu/s is a FAST pinch: factor 1.0, and the factor keeps growing past it)
//   goal  = a goal scored by this player's pinch (see below) pays goalBonus x speed on top, ONLY when the pinch was the net tier
// reward = base x tier x speed  (+ goalBonus x speed on the goal)
// Defaults: base 1, goalBonus 4, so a fast pinch at the net pays 1, scoring from it 5, a fast pinch upfield 0.25. At weight W the unit is W.
//
// Goal credit: the scorer is whoever the pinch was credited to, provided it was the LAST touch of the ball by anyone (another car's touch clears
// it), the goal falls within goalWindowSteps (default 2 s) of the pinch, and the engine credits the goal to that car (eventState.goal).
//
// Anti-farm:
//   - squeezed pinches (an opponent touched within 2 ticks, i.e. a 50/50) pay nothing: that is the 50/50's own category, not a shot
//   - cooldown: a car is paid at most once per cooldownSteps (default 15 steps = 0.5 s at 30 Hz); a real pinch needs a fresh jump + a ball arriving
//   - own-net and sideways pinches pay 0, so there is no income from pinching the ball around
//   - a pinch the ball takes toward the net pays only when it is the OPPONENT net; teams are read from player.team (blue attacks +y)
//   - team pinches (a teammate touched within 2 ticks) are paid to each toucher; that is a rare event (see telemetry) and both did contribute
// Wrapping: individual one-sided positive term. Register it as ZeroSumReward(new GroundPinchReward(), TEAM_SPIRIT) so the stack stays zero-sum,
// like the other one-sided shot terms. Not enabled; see docs/reward_scenarios/PinchReward_2026-12-06.md for the trace and pre-registration.
// ============================================================================
class PinchReward : public Reward {
public:
    struct Config {
        float base = 1.f;
        float sideTier = 0.25f;           // value of a pinch that only heads toward the opponent side, relative to the net tier
        float sideSpeed = 500.f;          // uu/s along the attack axis needed for the side tier
        float goalBonus = 4.f;            // extra, times the speed factor, for the net-tier pinch that scores
        float fastSpeed = 2500.f;         // the user's definition of a fast pinch (factor 1.0)
        float minFactor = 0.5f, maxFactor = 1.5f;
        int cooldownSteps = 15;
        int goalWindowSteps = 60;
        bool wall = false;                // false: ground pinches, true: wall / corner / ceiling pinches
    };
    Config cfg;
    explicit PinchReward(const Config& c) : cfg(c) {}

    void Reset(const GameState&) override { step = 0; mem.clear(); lastPaid.clear(); }

    void PreStep(const GameState&) override { step++; }

    static float SpeedFactor(float speed, const Config& c) {
        return std::min(c.maxFactor, std::max(c.minFactor, speed / c.fastSpeed));
    }

    float GetReward(const Player& p, const GameState& s, bool) override {
        namespace P = WavedashTickProbe;
        if (!P::enabled) return 0.f;
        // any other car's touch ends this player's claim on the ball
        for (const Player& o : s.players) if (o.carId != p.carId && o.ballTouchedStep) { mem.erase(p.carId); break; }

        float r = 0.f;
        int own = 0;
        if (cfg.wall) { for (int k : { (int)P::SURF_SIDE_WALL, (int)P::SURF_BACK_WALL, (int)P::SURF_CEILING, (int)P::SURF_CORNER }) own += p.tickPinchSurf[k] - p.tickSqzOwnSurf[k]; }
        else          { own += p.tickPinchSurf[P::SURF_GROUND] - p.tickSqzOwnSurf[P::SURF_GROUND]; }
        const bool ready = !p.isDemoed && (!lastPaid.count(p.carId) || step - lastPaid[p.carId] >= cfg.cooldownSteps);

        if (own > 0 && ready) {
            const bool blue = p.team == Team::BLUE;
            const float dir = blue ? 1.f : -1.f;
            const float speed = p.tickPinchMaxSpeed;
            // net tier: tickPinchTowardNet counts every pinch that heads to the net, any surface. A step with both a ground and a wall pinch is rare;
            // the surface-filtered `own` gates the payment, the direction is read off the post-pinch ball.
            const bool net = P::TowardOpponentNet(s.ball.pos, s.ball.vel, blue) && p.tickPinchTowardNet > 0;
            const bool side = s.ball.vel.y * dir >= cfg.sideSpeed;
            const float tier = net ? 1.f : (side ? cfg.sideTier : 0.f);
            if (tier > 0.f) {
                const float f = SpeedFactor(speed, cfg);
                r += cfg.base * tier * f;
                lastPaid[p.carId] = step;
                if (net) mem[p.carId] = { step, f };
            }
        }
        if (s.goalScored && p.eventState.goal) {
            auto it = mem.find(p.carId);
            if (it != mem.end() && step - it->second.step <= cfg.goalWindowSteps) r += cfg.goalBonus * it->second.factor;
        }
        return r;
    }

private:
    struct Mem { int step; float factor; };
    int step = 0;
    std::map<uint32_t, Mem> mem;
    std::map<uint32_t, int> lastPaid;
};

class GroundPinchReward : public PinchReward {
public:
    static Config Make() { Config c; c.wall = false; return c; }
    GroundPinchReward() : PinchReward(Make()) {}
};
class WallPinchReward : public PinchReward {
public:
    static Config Make() { Config c; c.wall = true; return c; }
    WallPinchReward() : PinchReward(Make()) {}
};

} // namespace RLGC
