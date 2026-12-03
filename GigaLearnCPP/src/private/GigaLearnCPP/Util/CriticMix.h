#pragma once
#include <torch/torch.h>

namespace GGL {

	// Critic mix (2026-11-28, user-directed): gives the short-horizon goal critic a share of the policy advantage and turns the main critic down.
	//   mixed       : the advantage after every earlier injector (main + seek + long goal blend)
	//   mainRaw     : the main critic's GAE advantage before any injector
	//   shortAdv    : the short goal critic's GAE advantage (goals only)
	//   refStd      : the advantage std the other injectors were matched to (read before the long goal blend)
	//   mainScale   : weight of the main advantage (1 = unchanged); only its centred part is scaled, so the mean stays
	//   shortBeta   : the short advantage enters centred, with std = shortBeta x refStd
	// The other injected terms keep their size. A degenerate short advantage or refStd (std ~ 0) leaves `mixed` untouched, main weight included.
	inline torch::Tensor MixShortGoalCritic(const torch::Tensor& mixed, const torch::Tensor& mainRaw, const torch::Tensor& shortAdv,
		float refStd, float mainScale, float shortBeta, float* outBetaEff = nullptr) {
		if (outBetaEff) *outBetaEff = 0.f;
		if (shortBeta <= 0.f) return mixed;
		const float shortStd = shortAdv.std().item<float>();
		if (!(shortStd > 1e-8f) || !(refStd > 1e-8f)) return mixed;
		const float betaEff = shortBeta * refStd / shortStd;
		if (outBetaEff) *outBetaEff = betaEff;
		return mixed + (mainScale - 1.f) * (mainRaw - mainRaw.mean()).view_as(mixed)
			+ betaEff * (shortAdv - shortAdv.mean()).view_as(mixed);
	}
}
