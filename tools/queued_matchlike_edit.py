"""Source edits that wire MatchLikeState into the Pulsar3 reset mix (docs/SMART_RANDOM_STATE.md sections 5-6).
Used by tools/queued_steps.py (step 1). Each pair is (exact old text, new text); every old text must occur exactly once."""

EDITS = [
    ('#include <RLGymCPP/StateSetters/ZeroBoostState.h>\n',
     '#include <RLGymCPP/StateSetters/ZeroBoostState.h>\n#include <RLGymCPP/StateSetters/MatchLikeState.h>\n'),

    ('\tresult.stateSetter = new CombinedState({\n\t\t// Ground touch bootstrap - the proven anti-freeze state\n',
     '\t// 2026-12-07 MATCH-LIKE STARTS (user-directed, docs/SMART_RANDOM_STATE.md sections 5-6; auto-applied by tools/queued_steps.py 0.5B after the\n'
     '\t// BoostPotential cut; the user waived the viewer sign-off). Pulsar3 only, same-size teams only: 10% of all resets taken from Random\n'
     '\t// (0.2375 -> 0.1375), split over the nine families by the per-mode weights of section 5. Each family is its own slice ("MatchLike F1"...),\n'
     '\t// so one family can be reverted alone with weight 0. Revert all: matchLikeShare 0.f (Random back to 0.2375).\n'
     '\tconst bool matchLikeOn = g_Pulsar3 && (orangePlayers == playersPerTeam);\n'
     '\tconst float matchLikeShare = matchLikeOn ? 0.10f : 0.f;\n'
     '\tstatic const float kMatchLikeMix[3][MatchLikeState::FAMILY_N] = {\n'
     '\t\t{ 0.20f, 0.30f, 0.25f, 0.10f, 0.10f, 0.05f, 0.f, 0.f, 0.f },           // 1v1: F7/F8 need a teammate\n'
     '\t\t{ 0.15f, 0.20f, 0.15f, 0.10f, 0.10f, 0.05f, 0.10f, 0.075f, 0.075f },  // 2v2\n'
     '\t\t{ 0.10f, 0.20f, 0.20f, 0.10f, 0.05f, 0.05f, 0.10f, 0.10f, 0.10f },    // 3v3\n'
     '\t};\n'
     '\tconst int mlMode = RS_CLAMP(playersPerTeam, 1, 3) - 1;\n'
     '\tauto mlW = [&](int f) { return matchLikeShare * kMatchLikeMix[mlMode][f]; };\n'
     '\tresult.stateSetter = new CombinedState({\n\t\t// Ground touch bootstrap - the proven anti-freeze state\n'),

    ('\t\t{ new ZeroBoostState(new RandomState(true, true, false), zeroBoostChance, oneSidedBoostChance), otherShare + randomExtra },\n'
     '\t\t// 2026-11-28: wall carry / wall pop / under-the-ball starts (weight 0 unless g_Pulsar3FlipChain)\n'
     '\t\t{ new WallSetupState(), wallShare },\n'
     '\t});\n'
     '\t// 2026-12-07 per-slice telemetry: names for the "Slice <name>/..." panels (order must match the list above).\n'
     '\t((CombinedState*)result.stateSetter)->WithNames({ "BallNearCar", "AirDrill", "AirPlay", "Kickoff", "Random", "WallSetup" });\n',
     '\t\t{ new ZeroBoostState(new RandomState(true, true, false), zeroBoostChance, oneSidedBoostChance), otherShare + randomExtra - matchLikeShare },\n'
     '\t\t// 2026-11-28: wall carry / wall pop / under-the-ball starts (weight 0 unless g_Pulsar3FlipChain)\n'
     '\t\t{ new WallSetupState(), wallShare },\n'
     '\t\t// 2026-12-07 match-like starts, one slice per family (weights above; 0 outside Pulsar3 and in uneven arenas)\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F1_NEUTRAL), mlW(MatchLikeState::F1_NEUTRAL) },\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F2_COUNTER), mlW(MatchLikeState::F2_COUNTER) },\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F3_DEFEND), mlW(MatchLikeState::F3_DEFEND) },\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F4_OFFENCE), mlW(MatchLikeState::F4_OFFENCE) },\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F5_LOOSE), mlW(MatchLikeState::F5_LOOSE) },\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F6_LOW_BOOST), mlW(MatchLikeState::F6_LOW_BOOST) },\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F7_ESCORT), mlW(MatchLikeState::F7_ESCORT) },\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F8A_PASS_RECV), mlW(MatchLikeState::F8A_PASS_RECV) },\n'
     '\t\t{ new MatchLikeState(MatchLikeState::F8B_PASS_MAKE), mlW(MatchLikeState::F8B_PASS_MAKE) },\n'
     '\t});\n'
     '\t// 2026-12-07 per-slice telemetry: names for the "Slice <name>/..." panels (order must match the list above).\n'
     '\t((CombinedState*)result.stateSetter)->WithNames({ "BallNearCar", "AirDrill", "AirPlay", "Kickoff", "Random", "WallSetup",\n'
     '\t\t"MatchLike F1", "MatchLike F2", "MatchLike F3", "MatchLike F4", "MatchLike F5", "MatchLike F6", "MatchLike F7", "MatchLike F8a", "MatchLike F8b" });\n'),
]


def apply(src):
    for old, new in EDITS:
        if src.count(old) != 1:
            raise ValueError(f'MatchLike edit: expected one match, found {src.count(old)} for: {old[:70]!r}')
        src = src.replace(old, new)
    return src
