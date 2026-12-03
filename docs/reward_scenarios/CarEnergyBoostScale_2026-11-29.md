# CarEnergyPotential boost scale 1.5 (Pulsar3) - 2026-11-29

User-directed ("change boost now", after the break-even table). `CarEnergyPotentialReward(gamma, boostScale)`; default 1 (other
stacks unchanged), Pulsar3 1.5. Weight stays 25, ZeroSum x TEAM_SPIRIT, goal weight 150.

Potential: speed energy + height energy + boostScale x sqrt-shaped boost (full tank = boostScale x supersonic energy). Still a
function of state only: exact PBRS, so boost cycling telescopes to the end-state difference.

| Scenario (compiled, `tests/test_car_energy_boost_scale.cpp`) | Result |
|---|---|
| scale 1 / empty tank | unchanged |
| pad pickup 20 -> 32 | pays 1.5x as much |
| 1 boost of acceleration at 20 boost, 1300 uu/s | pays at 1x, costs at 1.5x |
| same at 1800 uu/s | still pays at 1.5x |
| collect, spend, collect, return | discounted sum = gamma^T Phi(end) - Phi(start) |
| goal step | Phi(next) = 0 |

Break-even speed for spending boost (flat acceleration): 100 boost 475 -> 720; 50: 675 -> 1020; 20: 1070 -> 1610; 5: 2080 -> never.

Risks: slower play, fewer boosted aerials; the term's size rises about 15%. Full suite 671/671. Not engine- or play-verified.

Prediction (by 0.5B after 15.60B): per-mode boost up (1v1 +2 to +5, teams +1 to +4 over the first 30 readings); speed down 10-40;
revert if gauntlet all-mode drops more than 2 points or Nexto 1v1 (last 16) more than 6 under 40%. Revert: scale 1.
