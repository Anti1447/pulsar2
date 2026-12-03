#pragma once
#include "ExternalOpponent.h"

#include <RLGymCPP/EnvSet/EnvSet.h>

namespace GGL {

	// Drives the cars of `mask` with bot->rawActions on the next EnvSet::StepSecondHalf (see ExternalOpponent::rawActions).
	// Call ClearRawActions once per env step first, then this for every external bot that acted.
	inline void ClearRawActions(RLGC::EnvSet& env) {
		std::fill(env.controlOverrideMask.begin(), env.controlOverrideMask.end(), 0);
	}
	inline void ApplyRawActions(RLGC::EnvSet& env, const ExternalOpponent& bot, const std::vector<bool>& mask) {
		if (bot.rawActions.empty())
			return;
		RG_ASSERT(bot.rawActions.size() == mask.size());
		if (env.controlOverrideMask.size() != mask.size()) {
			env.controlOverrideMask.assign(mask.size(), 0);
			env.controlOverrides.assign(mask.size(), RLGC::Action{});
		}
		for (size_t i = 0; i < mask.size(); i++)
			if (mask[i]) {
				env.controlOverrideMask[i] = 1;
				env.controlOverrides[i] = bot.rawActions[i];
			}
	}
}
