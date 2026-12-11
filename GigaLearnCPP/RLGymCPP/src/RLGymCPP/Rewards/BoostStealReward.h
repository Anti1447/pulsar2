#pragma once
#include "Reward.h"
#include "../Gamestates/GameState.h"
#include <cmath>
#include <map>
#include <vector>

namespace RLGC {

// ============================================================================
// BOOST STEAL REWARD
// Rewards picking up big boost pads on opponent's side.
// Bonus for corner pads and desperation steals (low own boost).
// ============================================================================
// Added 2026-12-03 as supplied by the user. Audit fixes the same day (user: "fix both first"): any big pad steal pays, scaled by the boost actually gained
// (the supplied form needed a gain over 90 and so paid only cars under 10 boost); pickup radius 200 -> 250 uu (the engine triggers at about 204-211, and 31%
// of real pickups went unpaid); the midfield side pads are dropped (y = 0 never passed the side test); demoed cars never pay.
// Value: (0.1 base + 0.08 corner + 0.05 x emptiness) x boost gained / 100. Every remaining pad is a corner. Trace: docs/reward_scenarios/BoostRewards_2026-12-03.md.
// 2026-12-06 (user-directed): the two big MIDDLE pads (x = +-3584, y = 0) pay too, at HALF the opponent-corner value (middleFactor 0.5), for either team (they sit on the
// halfway line, so there is no own side). Revert: middleFactor = 0 (or delete the middle list). Trace: docs/reward_scenarios/BoostStealMiddle_2026-12-06.md.
class BoostStealReward : public Reward {
private:
    const std::vector<Vec> bigBoostPads = {
        Vec(-3072.0f, -4096.0f, 73.0f),
        Vec(3072.0f, -4096.0f, 73.0f),
        Vec(-3072.0f, 4096.0f, 73.0f),
        Vec(3072.0f, 4096.0f, 73.0f)
    };

    const std::vector<Vec> middleBoostPads = {
        Vec(-3584.0f, 0.0f, 73.0f),
        Vec(3584.0f, 0.0f, 73.0f)
    };

    mutable std::map<uint32_t, float> lastBoostAmounts;

    bool IsOpposingSide(const Vec& padPos, Team team) const {
        if (team == Team::BLUE) {
            return padPos.y > 1000.0f;
        }
        else {
            return padPos.y < -1000.0f;
        }
    }

public:
    float pickupRadius = 250.0f;
    float middleFactor = 0.5f; // middle big pad value as a fraction of the opponent-corner value; 0 turns the middle pads off

    virtual void Reset(const GameState& initialState) override {
        lastBoostAmounts.clear();
    }

    virtual float GetReward(const Player& player, const GameState& state, bool isFinal) override {
        float reward = 0.0f;

        if (lastBoostAmounts.find(player.carId) == lastBoostAmounts.end()) {
            lastBoostAmounts[player.carId] = player.boost;
            return 0.0f;
        }

        float boostGained = player.boost - lastBoostAmounts[player.carId];

        if (boostGained > 0.0f && !player.isDemoed) {
            for (const auto& pad : bigBoostPads) {
                float dist = pad.Dist(player.pos);

                if (dist < pickupRadius) {
                    if (IsOpposingSide(pad, player.team)) {
                        float desperation = 1.0f - (lastBoostAmounts[player.carId] / 100.0f);
                        reward = (0.1f + 0.08f + desperation * 0.05f) * (boostGained / 100.0f);
                    }
                    break;
                }
            }
            if (reward == 0.0f && middleFactor > 0.0f) {
                for (const auto& pad : middleBoostPads) {
                    if (pad.Dist(player.pos) < pickupRadius) {
                        float desperation = 1.0f - (lastBoostAmounts[player.carId] / 100.0f);
                        reward = middleFactor * (0.1f + 0.08f + desperation * 0.05f) * (boostGained / 100.0f);
                        break;
                    }
                }
            }
        }

        lastBoostAmounts[player.carId] = player.boost;
        return reward;
    }
};

} // namespace RLGC
