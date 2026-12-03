#include "PPOLearner.h"
#include <public/GigaLearnCPP/Util/LightMode.h>
#include <map>

#include <torch/nn/utils/convert_parameters.h>
#include <torch/nn/utils/clip_grad.h>
#include <torch/csrc/autograd/autograd.h>   // torch::autograd::grad — the input-gradient the HJB residual needs
#include <torch/csrc/api/include/torch/serialize.h>
#include <public/GigaLearnCPP/Util/AvgTracker.h>
#include <RLGymCPP/CommonValues.h>
#include "../Util/Plasticity.h"
#include <ATen/cuda/CUDAEvent.h>
#include <c10/cuda/CUDAStream.h>

using namespace torch;

GGL::PPOLearner::PPOLearner(int obsSize, int numActions, PPOLearnerConfig _config, Device _device) : config(_config), device(_device) {

	if (config.miniBatchSize == 0)
		config.miniBatchSize = config.batchSize;

	if (config.batchSize % config.miniBatchSize != 0)
		RG_ERR_CLOSE("PPOLearner: config.batchSize (" << config.batchSize << ") must be a multiple of config.miniBatchSize (" << config.miniBatchSize << ")");

	MakeModels(true, obsSize, numActions, config.sharedHead, config.policy, config.critic,
		config.criticTrunk, device, models);

	// Secondary goal-only critic. Lives in `models` so it checkpoints and steps with everything
	// else; excluded from GetPolicyModels() like the main critic.
	// Its input is the CRITIC TRUNK's output when one is configured — so unlike every version
	// before 2026-07-29 its gradient DOES reach the shared perception path. With no critic trunk
	// it falls back to the original fully-independent form: raw obs in, no shared body, gradients
	// structurally unable to touch the policy. See PPOLearnerConfig::criticTrunk for the tradeoff.
	if (config.goalCritic.enabled) {
		RG_ASSERT(config.goalCritic.model.IsValid());
		RG_ASSERT(config.goalCritic.beta >= 0); // a negative blend would train AWAY from goals
		ModelConfig gcConfig = config.goalCritic.model;
		// models["critic"]->config.numInputs is whatever the critic head reads: critic-trunk
		// width, or main-trunk width, or obsSize. Deriving it keeps the two heads in lockstep
		// instead of re-deriving the same width from two places.
		gcConfig.numInputs = models["critic_trunk"] ? models["critic"]->config.numInputs : obsSize;
		gcConfig.numOutputs = 1;
		models.Add(new Model("goal_critic", gcConfig, device));

		if (config.goalCriticShort.enabled) { // watch-only, see PPOLearnerConfig::goalCriticShort
			ModelConfig shortConfig = gcConfig;
			shortConfig.layerSizes = config.goalCriticShort.layerSizes;
			models.Add(new Model("goal_critic_short", shortConfig, device));
		}
	}

	// HEADROOM composition critic: twin V-dagger heads reading the SHARED TRUNK
	// (same input width as the main critic head; gradients flow into the trunk —
	// fresh-run co-adaptation). Mirror the critic head's architecture/optimizer.
	if (config.vdagEnabled) {
		RG_ASSERT(models["critic"]); // V-dagger heads mirror the critic head config
		ModelConfig vc = models["critic"]->config;
		models.Add(new Model("vdag1", vc, device));
		models.Add(new Model("vdag2", vc, device));
		// THEORY: twin optimistic reward models (same head shape, own outputs)
		if (config.vdagTheoryEnabled) {
			models.Add(new Model("rhat1", vc, device));
			models.Add(new Model("rhat2", vc, device));
		}
	}

	// CRITIC CONTEXT Phase A (docs/GCO_CRITIC_CONTEXT_TEST.md): four measurement-only side heads on the DETACHED critic-trunk output.
	// src/clk/both add the source one-hot / clock features / both; nul adds nothing (the control: what the trunk read alone buys).
	// Last layer zero-initialised so Delta = 0 and V_ctx = V_old exactly at the start.
	if (CriticCtxEnabled()) {
		RG_ASSERT(models["critic"]);
		const int trunkW = models["critic"]->config.numInputs;
		struct CtxHead { const char* name; int extra; };
		for (CtxHead h : { CtxHead{ "critic_ctx_src", CTX_SRC_DIMS }, CtxHead{ "critic_ctx_clk", CTX_CLK_DIMS },
			CtxHead{ "critic_ctx_both", CTX_DIMS }, CtxHead{ "critic_ctx_nul", 0 } }) {
			ModelConfig cc = models["critic"]->config; // optimizer type and activation follow the critic head
			cc.layerSizes = { 256, 256 };
			cc.addResiduals = false;
			cc.numInputs = trunkW + h.extra;
			cc.numOutputs = 1;
			Model* m = new Model(h.name, cc, device);
			{
				torch::NoGradGuard ng;
				torch::nn::LinearImpl* last = nullptr;
				for (auto& c : m->seq->children())
					if (auto* l = dynamic_cast<torch::nn::LinearImpl*>(c.get()))
						last = l;
				RG_ASSERT(last);
				last->weight.zero_();
				if (last->bias.defined())
					last->bias.zero_();
			}
			models.Add(m);
		}
		RG_LOG("Critic context Phase A ENABLED (GGL_CRITIC_CTX=1): 4 measurement-only side heads, zero-initialised");
	}

	// CRITIC HEADS (docs/GCO_CRITIC_HEADS_FRESH.md): detached side heads on the critic-trunk output. heads_ev / heads_ctl (event logits; the control is
	// trained on shuffled labels), heads_vb (an independently initialised second value head), heads_uerr (predicts the live critic's squared error).
	if (CriticHeadsEnabled()) {
		RG_ASSERT(models["critic"]);
		const int trunkW = models["critic"]->config.numInputs;
		struct HeadSpec { const char* name; int out; bool zeroLast; };
		for (HeadSpec h : { HeadSpec{ "heads_ev", HEAD_EV_OUT, true }, HeadSpec{ "heads_ctl", HEAD_EV_OUT, true },
			HeadSpec{ "heads_vb", 1, false }, HeadSpec{ "heads_uerr", 1, true } }) {
			ModelConfig hc = models["critic"]->config; // optimizer type and activation follow the critic head
			hc.layerSizes = { 256, 256 };
			hc.addResiduals = false;
			hc.numInputs = trunkW;
			hc.numOutputs = h.out;
			Model* m = new Model(h.name, hc, device);
			if (h.zeroLast) {
				torch::NoGradGuard ng;
				torch::nn::LinearImpl* last = nullptr;
				for (auto& c : m->seq->children())
					if (auto* l = dynamic_cast<torch::nn::LinearImpl*>(c.get()))
						last = l;
				RG_ASSERT(last);
				last->weight.zero_();
				if (last->bias.defined())
					last->bias.zero_();
			}
			models.Add(m);
		}
		RG_LOG("Critic heads ENABLED (GGL_CRITIC_HEADS=1): event heads + shuffled-label control + V_b + error head, all detached, measurement only");
	}

	// GEOMETRY (4th rung). Three INDEPENDENT nets on raw obs — no trunk, like the original
	// goal-critic form — so this rung cannot co-adapt the shared perception path on day one.
	//   geo_sigma : obs -> 2*obs   conditional (mean, log-std) of the one-step displacement.
	//               Only the log-std is used by the HJB; the mean exists so that std is the
	//               spread AROUND the drift (what the action buys) rather than total motion
	//               (which would include the ball falling whether we act or not).
	//   geo_rew   : obs -> 1       r_hat on the ARRIVAL state, fit on the reservoir.
	//   geo_v     : obs -> 1       V_geo, trained to zero the HJB residual.
	if (config.geoEnabled) {
		RG_ASSERT(config.geoModel.IsValid());
		ModelConfig gs = config.geoModel; gs.numInputs = obsSize; gs.numOutputs = obsSize * 2;
		ModelConfig gr = config.geoModel; gr.numInputs = obsSize; gr.numOutputs = 1;
		ModelConfig gv = config.geoModel; gv.numInputs = obsSize; gv.numOutputs = 1;
		models.Add(new Model("geo_sigma", gs, device));
		models.Add(new Model("geo_rew", gr, device));
		models.Add(new Model("geo_v", gv, device));
	}

	if (config.reachability.enabled) {
		int trunkOutSize = config.sharedHead.IsValid() ? config.sharedHead.layerSizes.back() : obsSize;
		reach = new ReachabilityModule(trunkOutSize, numActions, config.reachability, device, models,
			/*makeCarStateHead=*/config.reachability.carStateHead);
	}

	SetLearningRates(config.policyLR, config.criticLR);

	// Print param counts
	RG_LOG("Model parameter counts:");
	uint64_t total = 0;
	for (auto model : this->models) {
		uint64_t count = model->GetParamCount();
		RG_LOG("\t\"" << model->modelName << "\": " << Utils::NumToStr(count));
		total += count;
	}
	RG_LOG("\t[Total]: " << Utils::NumToStr(total));

	if (config.useGuidingPolicy) {
		RG_LOG("Guiding policy enabled, loading from " << config.guidingPolicyPath << "...");
		// makeCritic=false, so no critic trunk either (it is value-side only)
		MakeModels(false, obsSize, numActions, config.sharedHead, config.policy, config.critic,
			/*criticTrunkConfig=*/{}, device, guidingPolicyModels);
		guidingPolicyModels.Load(config.guidingPolicyPath, false, false);
	}
}

void GGL::PPOLearner::MakeModels(
	bool makeCritic,
	int obsSize, int numActions,
	PartialModelConfig sharedHeadConfig, PartialModelConfig policyConfig, PartialModelConfig criticConfig,
	PartialModelConfig criticTrunkConfig,
	torch::Device device,
	ModelSet& outModels) {

	ModelConfig fullPolicyConfig = policyConfig;
	fullPolicyConfig.numInputs = obsSize;
	fullPolicyConfig.numOutputs = numActions;

	ModelConfig fullCriticConfig = criticConfig;
	fullCriticConfig.numInputs = obsSize;
	fullCriticConfig.numOutputs = 1;

	if (sharedHeadConfig.IsValid()) {

		ModelConfig fullSharedHeadConfig = sharedHeadConfig;
		fullSharedHeadConfig.numInputs = obsSize;
		fullSharedHeadConfig.numOutputs = 0;

		RG_ASSERT(!sharedHeadConfig.addOutputLayer);

		fullPolicyConfig.numInputs = fullSharedHeadConfig.layerSizes.back();
		fullCriticConfig.numInputs = fullSharedHeadConfig.layerSizes.back();

		outModels.Add(new Model("shared_head", fullSharedHeadConfig, device));
	}

	outModels.Add(new Model("policy", fullPolicyConfig, device));

	if (makeCritic) {
		// CRITIC TRUNK: a second shared body between the main trunk and the value heads. Built
		// only alongside the critics, so inference-only model sets (InferUnit, old policy
		// versions) never carry it. Every value head's input width becomes its output width;
		// the goal critic picks that up from models["critic"] in the ctor above.
		if (criticTrunkConfig.IsValid()) {
			RG_ASSERT(!criticTrunkConfig.addOutputLayer); // it is a body, not a head
			ModelConfig fullCriticTrunkConfig = criticTrunkConfig;
			fullCriticTrunkConfig.numInputs = fullCriticConfig.numInputs;
			fullCriticTrunkConfig.numOutputs = 0;
			outModels.Add(new Model("critic_trunk", fullCriticTrunkConfig, device));
			fullCriticConfig.numInputs = criticTrunkConfig.layerSizes.back();
		}

		outModels.Add(new Model("critic", fullCriticConfig, device));
	}
}

torch::Tensor GGL::PPOLearner::InferPolicyProbsFromModels(
	ModelSet& models,
	torch::Tensor obs, torch::Tensor actionMasks,
	float temperature, bool halfPrec,
	torch::Tensor steerDelta, torch::Tensor* outRowOk) {

	actionMasks = actionMasks.to(torch::kBool);

	constexpr float ACTION_MIN_PROB = 1e-11f;
	constexpr float ACTION_DISABLED_LOGIT = -1e10f;

	torch::Tensor rawObs = obs; // kept for the non-finite diagnostic below
	if (models["shared_head"])
		obs = models["shared_head"]->Forward(obs, halfPrec);

	// Steered-practice collection: shift the trunk output along the commitment direction for
	// the masked rows. Model::Forward returns kFloat even on the halfPrec path, so this add is
	// always fp32. Post-trunk only - steering raw obs would be meaningless.
	if (steerDelta.defined()) {
		RG_ASSERT(models["shared_head"]); // the direction lives in trunk-output space
		obs = obs + steerDelta.to(obs.device());
	}

	auto logits = models["policy"]->Forward(obs, halfPrec) / temperature;

	// A non-finite logit row would crash multinomial downstream with a device-side assert that
	// poisons the CUDA context - identify the SOURCE here instead. The reduction is cheap; the
	// .item() is NOT: it is a blocking sync between the forward and the sample, once per
	// collection step (and on a shared stream it drained queued learn kernels too). So the hot
	// path (outRowOk set) does not sync: bad rows are sanitized to uniform logits so sampling
	// stays safe, and the flags are returned for a deferred verdict at a sync the caller pays
	// anyway. On failure the caller re-invokes with outRowOk = null, which lands in the
	// synchronous branch below and dies with the full forensic message.
	auto rowOk = logits.isfinite().all(-1, /*keepdim=*/true);
	if (outRowOk) {
		*outRowOk = rowOk;
		logits = torch::where(rowOk, logits, torch::zeros_like(logits));
	} else if (!rowOk.all().item<bool>()) {
		bool trunkOutFinite = obs.isfinite().all().item<bool>(); // post-trunk (+delta)
		auto rawBadRows = (~rawObs.isfinite().all(-1)).nonzero().flatten();
		bool policyWFinite = true, trunkWFinite = true;
		for (auto& p : models["policy"]->parameters())
			policyWFinite &= p.isfinite().all().item<bool>();
		if (models["shared_head"])
			for (auto& p : models["shared_head"]->parameters())
				trunkWFinite &= p.isfinite().all().item<bool>();
		std::ostringstream rows;
		for (int64_t i = 0; i < RS_MIN((int64_t)8, rawBadRows.numel()); i++)
			rows << rawBadRows[i].item<int64_t>() << " ";
		RG_ERR_CLOSE("InferPolicyProbsFromModels: non-finite logits ("
			<< (~logits.isfinite().all(-1)).sum().item<int64_t>() << " of " << logits.size(0)
			<< " rows). RAW obs non-finite rows: " << rawBadRows.numel()
			<< " (first: " << rows.str() << "), trunk out finite: " << trunkOutFinite
			<< ", trunk weights finite: " << trunkWFinite
			<< ", policy weights finite: " << policyWFinite
			<< ", steerDelta " << (steerDelta.defined()
				? (steerDelta.isfinite().all().item<bool>() ? "DEFINED-finite" : "DEFINED-NONFINITE")
				: "none")
			<< ", logits absmax " << logits.abs().max().item<float>()
			<< ", halfPrec " << halfPrec);
	}

	auto result = torch::softmax(logits + ACTION_DISABLED_LOGIT * actionMasks.logical_not(), -1);
	return result.view({ -1, models["policy"]->config.numOutputs }).clamp(ACTION_MIN_PROB, 1);
}

void GGL::PPOLearner::InferActionsFromModels(
	ModelSet& models,
	torch::Tensor obs, torch::Tensor actionMasks,
	bool deterministic, float temperature, bool halfPrec,
	torch::Tensor* outActions, torch::Tensor* outLogProbs,
	torch::Tensor steerDelta) {

	torch::Tensor rowOk;
	auto probs = InferPolicyProbsFromModels(models, obs, actionMasks, temperature, halfPrec, steerDelta, &rowOk);

	if (deterministic) {
		auto action = probs.argmax(1);
		if (outActions)
			*outActions = action.flatten();
	} else {
		auto action = torch::multinomial(probs, 1, true);
		auto logProb = torch::log(probs).gather(-1, action);
		if (outActions)
			*outActions = action.flatten();

		if (outLogProbs)
			*outLogProbs = logProb.flatten();
	}

	// Deferred non-finite verdict. This drain sits AFTER the sample, immediately before the
	// caller's D2H of the actions (which then costs ~nothing) - vs the old mid-pipeline sync
	// that left a GPU bubble between forward and multinomial on every collection step. On
	// failure, the re-invocation takes the synchronous branch and RG_ERR_CLOSEs with the full
	// forensic message; sampling above was safe because bad rows were sanitized to uniform.
	if (!rowOk.all().item<bool>()) {
		InferPolicyProbsFromModels(models, obs, actionMasks, temperature, halfPrec, steerDelta);
		RG_ERR_CLOSE("InferActionsFromModels: non-finite logits, but the diagnostic rerun did not reproduce them");
	}
}

void GGL::PPOLearner::InferActions(torch::Tensor obs, torch::Tensor actionMasks, torch::Tensor* outActions, torch::Tensor* outLogProbs, ModelSet* models) {
	ModelSet& m = models ? *models : this->models;

	// Activation steering was removed 2026-07-25 (it had been inert at alpha = 0 since the
	// Ladder superseded it). The opponent-STYLE delta below is a separate, still-supported
	// path; steerDelta stays as its carrier.
	torch::Tensor steerDelta = {};

	InferActionsFromModels(m, obs, actionMasks, config.deterministic, config.policyTemperature, config.useHalfPrecision, outActions, outLogProbs, steerDelta);
}

torch::Tensor GGL::PPOLearner::ValueTrunk(torch::Tensor obs, bool halfPrec) {
	if (models["shared_head"])
		obs = models["shared_head"]->Forward(obs, halfPrec);
	if (models["critic_trunk"])
		obs = models["critic_trunk"]->Forward(obs, halfPrec);
	return obs;
}

torch::Tensor GGL::PPOLearner::InferCritic(torch::Tensor obs) {
	return models["critic"]->Forward(
		ValueTrunk(obs, config.useHalfPrecision), config.useHalfPrecision).flatten();
}

torch::Tensor GGL::PPOLearner::InferVdagMin(torch::Tensor obs) {
	RG_NO_GRAD;
	obs = ValueTrunk(obs.to(device, true), config.useHalfPrecision);
	auto a = models["vdag1"]->Forward(obs, config.useHalfPrecision).flatten().to(torch::kFloat32);
	auto b = models["vdag2"]->Forward(obs, config.useHalfPrecision).flatten().to(torch::kFloat32);
	return torch::minimum(a, b);
}

torch::Tensor GGL::PPOLearner::InferCtxDeltas(torch::Tensor obs, torch::Tensor ctx) {
	if (!models["critic_ctx_both"])
		return torch::Tensor();
	RG_NO_GRAD;
	const int64_t n = obs.size(0), chunk = 32768;
	torch::Tensor out = torch::zeros({ n, 4 });
	for (int64_t i = 0; i < n; i += chunk) {
		int64_t j = RS_MIN(n, i + chunk);
		torch::Tensor trunk = ValueTrunk(obs.slice(0, i, j).to(device, true), false).to(torch::kFloat32);
		torch::Tensor c = ctx.slice(0, i, j).to(device, true);
		torch::Tensor ins[4] = {
			torch::cat({ c.slice(1, 0, CTX_SRC_DIMS), trunk }, 1),
			torch::cat({ c.slice(1, CTX_SRC_DIMS, CTX_DIMS), trunk }, 1),
			torch::cat({ c, trunk }, 1),
			trunk };
		const char* names[4] = { "critic_ctx_src", "critic_ctx_clk", "critic_ctx_both", "critic_ctx_nul" };
		for (int h = 0; h < 4; h++)
			out.slice(0, i, j).select(1, h).copy_(models[names[h]]->Forward(ins[h], false).flatten().to(torch::kFloat32).cpu());
	}
	return out;
}

torch::Tensor GGL::PPOLearner::InferHeads(torch::Tensor obs) {
	if (!models["heads_ev"])
		return torch::Tensor();
	RG_NO_GRAD;
	const int64_t n = obs.size(0), chunk = 32768;
	torch::Tensor out = torch::zeros({ n, HEAD_OUT_DIMS });
	for (int64_t i = 0; i < n; i += chunk) {
		int64_t j = RS_MIN(n, i + chunk);
		torch::Tensor trunk = ValueTrunk(obs.slice(0, i, j).to(device, true), false).to(torch::kFloat32);
		auto o = out.slice(0, i, j);
		o.slice(1, 0, HEAD_EV_OUT).copy_(models["heads_ev"]->Forward(trunk, false).to(torch::kFloat32).cpu());
		o.slice(1, HEAD_EV_OUT, 2 * HEAD_EV_OUT).copy_(models["heads_ctl"]->Forward(trunk, false).to(torch::kFloat32).cpu());
		o.select(1, 2 * HEAD_EV_OUT).copy_(models["heads_vb"]->Forward(trunk, false).flatten().to(torch::kFloat32).cpu());
		o.select(1, 2 * HEAD_EV_OUT + 1).copy_(models["heads_uerr"]->Forward(trunk, false).flatten().to(torch::kFloat32).cpu());
	}
	return out;
}

torch::Tensor GGL::PPOLearner::InferRhatMax(torch::Tensor obs) {
	RG_NO_GRAD;
	obs = ValueTrunk(obs.to(device, true), config.useHalfPrecision);
	auto a = models["rhat1"]->Forward(obs, config.useHalfPrecision).flatten().to(torch::kFloat32);
	auto b = models["rhat2"]->Forward(obs, config.useHalfPrecision).flatten().to(torch::kFloat32);
	return torch::maximum(a, b);
}

torch::Tensor GGL::PPOLearner::InferGeoV(torch::Tensor obs) {
	RG_NO_GRAD;
	obs = obs.to(device, true);
	return models["geo_v"]->Forward(obs, config.useHalfPrecision).flatten().to(torch::kFloat32);
}

void GGL::PPOLearner::GeoReservoirAdd(torch::Tensor obs, torch::Tensor nextObs, torch::Tensor rew, int cap) {
	// Uniform reservoir over the whole run. Vectorised: a per-row loop over a 6144-row buffer
	// dominated runtime in the offline harness.
	RG_NO_GRAD;
	int64_t n = obs.size(0);
	if (n <= 0 || cap <= 0) return;
	auto o = obs.to(torch::kCPU, torch::kFloat32);
	auto no = nextObs.to(torch::kCPU, torch::kFloat32);
	auto r = rew.to(torch::kCPU, torch::kFloat32).flatten();
	if (!geoResObs.defined()) {
		geoResObs = torch::zeros({ (int64_t)cap, o.size(1) }, torch::kFloat32);
		geoResNext = torch::zeros({ (int64_t)cap, o.size(1) }, torch::kFloat32);
		geoResRew = torch::zeros({ (int64_t)cap }, torch::kFloat32);
	}
	int64_t take = RS_MIN((int64_t)cap - geoResFill, n);
	if (take > 0) {
		geoResObs.slice(0, geoResFill, geoResFill + take).copy_(o.slice(0, 0, take));
		geoResNext.slice(0, geoResFill, geoResFill + take).copy_(no.slice(0, 0, take));
		geoResRew.slice(0, geoResFill, geoResFill + take).copy_(r.slice(0, 0, take));
		geoResFill += take;
	}
	int64_t rest = n - take;
	if (rest > 0) {
		auto idx = torch::randint(0, cap, { rest }, torch::TensorOptions().dtype(torch::kLong));
		auto keep = torch::rand({ rest }) < ((float)cap / (float)(geoResSeen + n));
		auto sel = keep.nonzero().flatten();
		if (sel.numel() > 0) {
			auto dst = idx.index_select(0, sel);
			geoResObs.index_copy_(0, dst, o.slice(0, take, n).index_select(0, sel));
			geoResNext.index_copy_(0, dst, no.slice(0, take, n).index_select(0, sel));
			geoResRew.index_copy_(0, dst, r.slice(0, take, n).index_select(0, sel));
		}
	}
	geoResSeen += n;
}

void GGL::PPOLearner::BankAscent(torch::Tensor obs, torch::Tensor nextObs, torch::Tensor acts, int cap) {
	// Ring-bank ascent transitions on CPU; replay re-scores them with the CURRENT field.
	int64_t n = obs.size(0);
	if (n <= 0) return;
	if (!archObs.defined()) {
		archObs = torch::zeros({ (int64_t)cap, obs.size(1) }, torch::kFloat32);
		archNextObs = torch::zeros({ (int64_t)cap, obs.size(1) }, torch::kFloat32);
		archAct = torch::zeros({ (int64_t)cap }, torch::kLong);
	}
	auto o = obs.to(torch::kCPU, torch::kFloat32), no = nextObs.to(torch::kCPU, torch::kFloat32);
	auto ac = acts.to(torch::kCPU, torch::kLong);
	for (int64_t i = 0; i < n; i++) {
		archObs[archPtr] = o[i]; archNextObs[archPtr] = no[i]; archAct[archPtr] = ac[i];
		archPtr = (archPtr + 1) % cap; archFill = RS_MIN(archFill + 1, (int64_t)cap);
	}
}

torch::Tensor GGL::PPOLearner::InferGoalCritic(torch::Tensor obs) {
	// Reads the critic trunk when one exists (its gradient therefore reaches shared perception —
	// see PPOLearnerConfig::criticTrunk); otherwise the original independent raw-obs path.
	if (models["critic_trunk"])
		obs = ValueTrunk(obs, config.useHalfPrecision);
	return models["goal_critic"]->Forward(obs, config.useHalfPrecision).flatten();
}

torch::Tensor GGL::PPOLearner::InferGoalCriticShort(torch::Tensor obs) {
	if (models["critic_trunk"])
		obs = ValueTrunk(obs, config.useHalfPrecision);
	return models["goal_critic_short"]->Forward(obs.detach(), config.useHalfPrecision).flatten();
}

torch::Tensor ComputeEntropy(torch::Tensor probs, torch::Tensor actionMasks, bool maskEntropy) {
	// Compute log probs and entropy
	auto entropy = -(probs.log() * probs).sum(-1);

	if (maskEntropy) {
		// Account for action masking in entropy
		// We will effectively narrow the entropy to the scope of the valid actions
		// This way states with more masked actions don't just have inherently lower entropy
		// clamp_min(2): a single-valid-action row would divide by log(1) = 0 (its true
		// entropy is ~0 anyway, so log(2) keeps it finite without changing the semantics)
		entropy /= actionMasks.to(torch::kFloat32).sum(-1).clamp_min(2).log();
	} else {
		entropy /= logf(actionMasks.size(-1));
	}

	return entropy.mean();
}

void GGL::PPOLearner::Learn(ExperienceBuffer& experience, Report& report, bool isFirstIteration) {
	auto mseLoss = torch::nn::MSELoss();

	// LEARN-PASS PHASE TIMERS (2026-11-23, measurement only; docs/GCO_IMITATION_CHRONOS.md aside, see the speed discussion in the session record): CUDA events on the current
	// stream around the minibatch forward+loss, the backward, the clip block and StepOptims. No synchronisation is added (the elapsed times are read once, after the
	// learn pass's own final .item() sync), so the timers do not change the schedule of the kernels. Panels: "Learn Phase/*" in ms per learn pass.
	struct PhaseEv { at::cuda::CUDAEvent a{ cudaEventDefault }, b{ cudaEventDefault }; };
	std::vector<std::unique_ptr<PhaseEv>> evFwd, evBwd, evClip, evOpt;
	const bool phaseTimers = device.is_cuda();
	auto evStart = [&](std::vector<std::unique_ptr<PhaseEv>>& v) {
		if (!phaseTimers) return;
		v.push_back(std::make_unique<PhaseEv>());
		v.back()->a.record(c10::cuda::getCurrentCUDAStream(device.index()));
	};
	auto evStop = [&](std::vector<std::unique_ptr<PhaseEv>>& v) {
		if (!phaseTimers || v.empty()) return;
		v.back()->b.record(c10::cuda::getCurrentCUDAStream(device.index()));
	};
	// COMPONENT TIMERS inside the minibatch forward+loss (2026-11-23, measurement only, same no-sync scheme): consecutive marks, the interval from one mark to the next is
	// charged to the first mark's label. Panels "Learn Phase/Seg <label> ms". Labels in order: prep (device copies, advantage filter), policy (forward, PPO loss), critic (value-side
	// body + critic head), goal_critic, vdag (twin expectile heads), ctx_heads, geo (HJB residual, an input-gradient), reach (InfoNCE heads), tail (KL/clip stats, archive loss).
	struct SegMark { const char* label; at::cuda::CUDAEvent ev{ cudaEventDefault }; };
	std::vector<std::unique_ptr<SegMark>> segMarks;
	auto segMark = [&](const char* label) {
		if (!phaseTimers) return;
		segMarks.push_back(std::make_unique<SegMark>());
		segMarks.back()->label = label;
		segMarks.back()->ev.record(c10::cuda::getCurrentCUDAStream(device.index()));
	};


	MutAvgTracker
		avgEntropy,
		avgDivergence,
		avgPolicyLoss,
		avgRelEntropyLoss,
		avgCriticLoss,
		avgGoalCriticLoss,
		avgGoalCriticShortLoss,
		avgGuidingLoss,
		avgRatio,
		avgClip,
		avgReachCarAcc,
		avgReachBallAcc,
		avgReachCarStateAcc,
		avgReachCarStateLoss,
		avgReachLoss,
		avgVdagLoss,
		avgVdagTwinSpread,
		avgRhatLoss,
		avgArchLive;

	// BF16 LEARNING (config.bf16Learn, docs/ledger/H-021.md). Only the large dense bodies; reach, geo and the side heads stay fp32.
	for (const char* n : { "shared_head", "policy", "critic_trunk", "critic", "goal_critic", "goal_critic_short", "vdag1", "vdag2" })
		if (models[n])
			models[n]->learnBf16 = config.bf16Learn;
	static bool bf16Logged = false;
	if (!bf16Logged) {
		bf16Logged = true;
		RG_LOG("PPO learn precision: " << (config.bf16Learn && device.is_cuda() ? "BF16 autocast (hidden layers of the dense bodies)" : "fp32"));
	}

	// Save parameters first
	auto policyBefore = models["policy"]->CopyParams();
	auto criticBefore = models["critic"]->CopyParams();
	auto goalShortBefore = models["goal_critic_short"] ? models["goal_critic_short"]->CopyParams() : torch::Tensor();
	// V-dagger: the direct "are these weights actually moving?" signal. Frozen at lr=0 this
	// read exactly 0 for the life of the run, which nothing would have revealed.
	auto vdagBefore = models["vdag1"] ? models["vdag1"]->CopyParams() : torch::Tensor();
	// Same trap as V-dagger: report whether the ctx heads actually move (their LR must be named in SetLearningRates)
	static const char* CTX_HEADS[4] = { "critic_ctx_src", "critic_ctx_clk", "critic_ctx_both", "critic_ctx_nul" };
	torch::Tensor ctxBefore[4];
	for (int h = 0; h < 4; h++)
		if (models[CTX_HEADS[h]])
			ctxBefore[h] = models[CTX_HEADS[h]]->CopyParams();

	// CRITIC HEADS: same lr=0 trap; "Heads/Update Magnitude" must read > 0 for every head
	static const char* HEAD_MODELS[4] = { "heads_ev", "heads_ctl", "heads_vb", "heads_uerr" };
	torch::Tensor headsBefore[4];
	for (int h = 0; h < 4; h++)
		if (models[HEAD_MODELS[h]])
			headsBefore[h] = models[HEAD_MODELS[h]]->CopyParams();
	torch::Tensor headsLossAcc; // GPU accumulator, synced once after the learn pass
	int headsLossN = 0;

	bool trainPolicy = config.policyLR != 0;
	bool trainCritic = config.criticLR != 0;
	bool trainSharedHead = models["shared_head"] && (trainPolicy || trainCritic);

	// GEOMETRY world-facing fits, ONCE per Learn call. r_hat and Sigma are STATIONARY targets
	// fit on the reservoir, so they neither need nor benefit from a pass per PPO minibatch:
	// the previous form retrained them epochs x minibatches (16x) per iteration, whose
	// reservoir sampling alone moved ~740 MB over PCIe per iteration for two tiny supervised
	// regressions. A fixed 4-chunk budget matches the offline validation's per-iteration dose;
	// Geo/Residual and Geo/Rew Loss are the panels that would show it starving. The HJB
	// residual stays per-minibatch below - the FIELD must track the policy's states; the world
	// does not move. The geo nets touch no shared parameters, so stepping them here is
	// independent of the main backward.
	if (models["geo_v"] && geoResFill > 1024) {
		torch::Tensor sigAcc, rewAcc;
		int64_t chunk = RS_MIN((int64_t)config.miniBatchSize, geoResFill);
		constexpr int GEO_FIT_CHUNKS = 4;
		for (int k = 0; k < GEO_FIT_CHUNKS; k++) {
			auto ridx = torch::randint(0, geoResFill, { chunk },
				torch::TensorOptions().dtype(torch::kLong));
			auto ro = geoResObs.index_select(0, ridx).to(device, true);
			auto rn = geoResNext.index_select(0, ridx).to(device, true);
			auto rr = geoResRew.index_select(0, ridx).to(device, true).flatten();
			int64_t od = ro.size(1);

			// Sigma: Gaussian NLL of the displacement. Predicting the mean as well makes the
			// std the spread AROUND the drift (what the action buys) rather than total motion
			// (which the world supplies regardless of what we do).
			auto sOut = models["geo_sigma"]->Forward(ro, false).to(torch::kFloat32);
			auto sMu = sOut.slice(1, 0, od);
			auto sLs = sOut.slice(1, od, 2 * od).clamp(-8.f, 2.f);
			auto dlt = rn - ro;
			auto sigLoss = (sLs + 0.5f * ((dlt - sMu) / sLs.exp()).pow(2)).mean();

			auto rPred = models["geo_rew"]->Forward(rn, false).flatten().to(torch::kFloat32);
			auto rewLoss = mseLoss(rPred, rr);

			(sigLoss + rewLoss).backward();
			nn::utils::clip_grad_norm_(models["geo_sigma"]->parameters(), 1.0f);
			nn::utils::clip_grad_norm_(models["geo_rew"]->parameters(), 1.0f);
			models["geo_sigma"]->StepOptim();
			models["geo_rew"]->StepOptim();

			sigAcc = sigAcc.defined() ? sigAcc + sigLoss.detach() : sigLoss.detach();
			rewAcc = rewAcc.defined() ? rewAcc + rewLoss.detach() : rewLoss.detach();
		}
		// One sync for the panel value, outside the minibatch hot loop.
		dbgGeoRew = (rewAcc / (float)GEO_FIT_CHUNKS).cpu().item<float>();
	}
	// HJB debug accumulators: summed as GPU tensors across minibatches, synced ONCE after the
	// epoch loop. The previous form did three .item() syncs per minibatch (48 per iteration)
	// in the middle of the learn pass.
	torch::Tensor geoResidAcc, geoMeanAcc;
	int geoMbCount = 0;

	for (int epoch = 0; epoch < config.epochs; epoch++) {

		// Get randomly-ordered timesteps for PPO
		dbgVdagRows = experience.data.vdagTargets.defined() ? (float)experience.data.vdagTargets.numel() : -2.f;
		dbgRhatEntry = experience.data.rhatTargets.defined() ? (float)experience.data.rhatTargets.numel() : -2.f;
		auto batches = experience.GetAllBatchesShuffled(config.batchSize, config.overbatching);
		if (dbgVdagRows > 0 && !batches.empty())
			dbgRhatRows = batches[0].vdagTargets.defined() ? (float)batches[0].vdagTargets.numel() : -3.f;

		for (auto& batch : batches) {
			auto batchActs = batch.actions;
			auto batchOldProbs = batch.logProbs;
			auto batchObs = batch.states;
			auto batchActionMasks = batch.actionMasks;
			auto batchTargetValues = batch.targetValues;
			auto batchGoalTargetValues = batch.goalTargetValues; // undefined unless goalCritic.enabled
			auto batchGoalShortTargetValues = batch.goalShortTargetValues; // undefined unless the watch-only short goal critic is on
			auto batchPracticeMask = batch.practiceMask; // undefined unless steering enabled
			auto batchAdvantages = batch.advantages;

			// May exceed config.batchSize: with overbatching (default on) the final batch
			// of each epoch is extended with the whole-episode collection overshoot. The
			// minibatch loop below must cover ALL of it, and batchSizeRatio must divide by
			// the ACTUAL size so the accumulated gradient is the exact mean over the
			// (possibly larger) batch — otherwise the overshoot rows are silently dropped.
			const int64_t curBatchSize = batch.states.size(0);

			// ADVANTAGE FILTERING: rows outside the top advFilterFrac (threshold computed
			// buffer-wide in Learner.cpp) are dropped from the POLICY loss only. The batch-wide
			// kept count is the denominator every minibatch shares, so the accumulated policy
			// gradient is the exact mean over the batch's kept rows - filtering changes WHICH
			// rows teach, not the step size (a per-minibatch mean would instead have scaled the
			// effective policy LR by the kept fraction, i.e. a silent LR cut disguised as a
			// selection rule). Mask stays on CPU: the counts below are host-side scalars, so
			// reading them costs no device sync.
			torch::Tensor batchAdvFilter = batch.advFilterMask;
			float batchKeptRows = (float)curBatchSize;
			if (batchAdvFilter.defined())
				batchKeptRows = RS_MAX(batchAdvFilter.sum().item<float>(), 1.f);

			auto fnRunMinibatch = [&](int64_t start, int64_t stop) {
				evStart(evFwd);
				segMark("prep");

				float batchSizeRatio = (stop - start) / (float)curBatchSize;

				// Send everything to the device and enforce correct shapes
				auto acts = batchActs.slice(0, start, stop).to(device, true, true);
				auto obs = batchObs.slice(0, start, stop).to(device, true, true);
				auto actionMasks = batchActionMasks.slice(0, start, stop).to(device, true, true);
				
				auto advantages = batchAdvantages.slice(0, start, stop).to(device, true, true);
				auto oldProbs = batchOldProbs.slice(0, start, stop).to(device, true, true);
				auto targetValues = batchTargetValues.slice(0, start, stop).to(device, true, true);

				// Advantage filtering (policy only; see the note above the minibatch lambda)
				torch::Tensor advKeep;
				float mbKeptRows = (float)(stop - start);
				if (batchAdvFilter.defined()) {
					auto keepCpu = batchAdvFilter.slice(0, start, stop);
					mbKeptRows = keepCpu.sum().item<float>();
					advKeep = keepCpu.to(device, true, true);
				}

				segMark("policy");
				torch::Tensor probs, logProbs, entropy, ratio, clipped, policyLoss, ppoLoss;
				if (trainPolicy) {

					// Get policy log probs and entropy
					float curEntropy;
					{
						probs = InferPolicyProbsFromModels(models, obs, actionMasks, config.policyTemperature, false);
						logProbs = probs.log().gather(-1, acts.unsqueeze(-1));
						entropy = ComputeEntropy(probs, actionMasks, config.maskEntropy);
						curEntropy = entropy.detach().cpu().item<float>();
						avgEntropy += curEntropy;
					}

					logProbs = logProbs.view_as(oldProbs);

					// Compute PPO loss
					ratio = exp(logProbs - oldProbs);
					avgRatio += ratio.mean().detach().cpu().item<float>();
					clipped = clamp(
						ratio, 1 - config.clipRange, 1 + config.clipRange
					);

					// Compute policy loss (mean over the rows the policy is allowed to train on:
					// all of them, or the advantage-filtered subset)
					auto ppoPerRow = -min(
						ratio * advantages, clipped * advantages
					);
					// policyLossRatio is this minibatch's share of the batch-wide mean; with no
					// filter that is just its row share (the original batchSizeRatio)
					float policyLossRatio = batchSizeRatio;
					if (advKeep.defined()) {
						policyLoss = (ppoPerRow * advKeep.view_as(ppoPerRow)).sum()
							/ RS_MAX(mbKeptRows, 1.f);
						policyLossRatio = mbKeptRows / batchKeptRows;
					} else {
						policyLoss = ppoPerRow.mean();
					}
					float curPolicyLoss = policyLoss.detach().cpu().item<float>();
					avgPolicyLoss += curPolicyLoss;

					// A fully-filtered minibatch (no kept rows) gives policyLoss == 0 exactly, and
					// one inf would poison this tracker for the whole report
					if (curPolicyLoss != 0)
						avgRelEntropyLoss += (curEntropy * config.entropyScale) / curPolicyLoss;

					// Entropy keeps the unfiltered row share: it regularizes the policy over the
					// whole visited state distribution, not just the rows that scored well.
					ppoLoss = policyLoss * policyLossRatio
						- entropy * config.entropyScale * batchSizeRatio;

					if (config.useGuidingPolicy) {
						torch::Tensor guidingProbs;
						{
							RG_NO_GRAD;
							guidingProbs = InferPolicyProbsFromModels(guidingPolicyModels, obs, actionMasks, config.policyTemperature, config.useHalfPrecision);
						}

						auto guidingLoss = (guidingProbs - probs).abs().mean();
						avgGuidingLoss.Add(guidingLoss.detach().cpu().item<float>());
						// batchSizeRatio keeps gradient accumulation identical to a full-batch
						// pass; without it the accumulated guiding gradient scales with the
						// minibatch count (effective strength would depend on miniBatchSize)
						guidingLoss = guidingLoss * config.guidingStrength * batchSizeRatio;
						ppoLoss = ppoLoss + guidingLoss;
					}
				}

				// Steered-practice rows: the MAIN critic MUST train on them. Excluding them
				// (the first version of this code) left V(s) pricing frontier states at full
				// match value while practice episodes end true-terminal with only the small
				// attempt pay - GAE then charged ~ -V(s_end) as a phantom penalty smeared over
				// every (short) practice episode, and the policy rapidly unlearned ball
				// engagement (live Elo freefall, 2026-07-12). With practice rows included, V
				// learns the honest practice/match mixture for aliased states; the residual
				// mixture bias on match values is the far smaller error (escalation path if it
				// ever matters: a dedicated practice-value head).
				// The GOAL critic stays excluded: its +/-1 channel is structurally absent in
				// resolution-terminated episodes, so those rows would only teach it "0 here".
				torch::Tensor keepRow = {};
				if (batchPracticeMask.defined())
					keepRow = 1.0f - batchPracticeMask.slice(0, start, stop).to(device, true, true);

				auto fnMaskedMSE = [&](torch::Tensor pred, torch::Tensor target) {
					if (!keepRow.defined())
						return mseLoss(pred, target);
					auto keep = keepRow.view_as(target);
					return ((pred - target).square() * keep).sum() / keep.sum().clamp_min(1);
				};

				// ONE forward of the value-side body (main trunk -> critic trunk) serves EVERY
				// value head below: critic, goal critic, V-dagger twins, r-hat twins. Autograd
				// accumulates their trunk gradients identically whether they share a graph or
				// not - but a separate forward per head RETAINS a separate full-minibatch
				// activation set per head, and that product (heads x depth x width x rows) is
				// what sets the learn-pass memory peak and therefore the miniBatchSize ceiling.
				// Before this, InferCritic re-forwarded the main trunk on its own while the
				// V-dagger family used its own copy, so the trunk was materialized twice per
				// minibatch for nothing.
				torch::Tensor trunkVR, valueTrunkVR;
				auto fnTrunkVR = [&]() -> torch::Tensor& {
					if (!trunkVR.defined())
						trunkVR = models["shared_head"]
							? models["shared_head"]->Forward(obs, false) : obs;
					return trunkVR;
				};
				auto fnValueTrunk = [&]() -> torch::Tensor& {
					if (!valueTrunkVR.defined()) {
						torch::Tensor& t = fnTrunkVR();
						valueTrunkVR = models["critic_trunk"]
							? models["critic_trunk"]->Forward(t, false) : t;
					}
					return valueTrunkVR;
				};

				segMark("critic");
				torch::Tensor criticLoss;
				if (trainCritic) {
					auto vals = models["critic"]->Forward(fnValueTrunk(), false).flatten();

					// Compute value loss (ALL rows - see comment above)
					vals = vals.view_as(targetValues);
					criticLoss = mseLoss(vals, targetValues) * batchSizeRatio;
					avgCriticLoss += criticLoss.detach().cpu().item<float>();
				}

				// Secondary goal-only critic: plain value regression on its own channel. It reads
				// the same value-side body as the main critic (2026-07-29), so unlike every
				// version before it this gradient DOES reach shared perception - the tradeoff is
				// argued in PPOLearnerConfig::criticTrunk. With no critic trunk configured,
				// InferGoalCritic's raw-obs path keeps the old isolation.
				segMark("goal_critic");
				torch::Tensor goalCriticLoss;
				if (batchGoalTargetValues.defined() && models["goal_critic"]) {
					auto goalTargets = batchGoalTargetValues.slice(0, start, stop).to(device, true, true);
					auto goalVals = (models["critic_trunk"]
						? models["goal_critic"]->Forward(fnValueTrunk(), false).flatten()
						: InferGoalCritic(obs)).view_as(goalTargets);
					goalCriticLoss = fnMaskedMSE(goalVals, goalTargets) * batchSizeRatio;
					avgGoalCriticLoss += goalCriticLoss.detach().cpu().item<float>();
				}

				// Watch-only short-horizon goal critic: its input is detached, so this loss trains its own head and nothing else
				torch::Tensor goalCriticShortLoss;
				if (batchGoalShortTargetValues.defined() && models["goal_critic_short"]) {
					auto shortTargets = batchGoalShortTargetValues.slice(0, start, stop).to(device, true, true);
					auto shortVals = (models["critic_trunk"]
						? models["goal_critic_short"]->Forward(fnValueTrunk().detach(), false).flatten()
						: InferGoalCriticShort(obs)).view_as(shortTargets);
					goalCriticShortLoss = fnMaskedMSE(shortVals, shortTargets) * batchSizeRatio;
					avgGoalCriticShortLoss += goalCriticShortLoss.detach().cpu().item<float>();
				}

				// HEADROOM twin V-dagger: expectile regression vs one-iteration-frozen TD
				// targets (precomputed at learn-prep, riding the buffer). Gradients FLOW
				// into the shared trunk (fresh-run co-adaptation; see PPOLearnerConfig).
				// THEORY (r-hat): twin expectile regression on the reward that landed on
				// each arrival state + group-L1 over INPUT features (Occam). Occam is what
				// makes the theory TRANSFER: among theories equally consistent with the
				// data, prefer the one using fewer features, so "this kind of state pays"
				// generalizes to configurations never paid at.
				// Both families read the SAME memoized value-side body as the critic above
				// (fnValueTrunk) - see the note there for why one shared forward matters.
				torch::Tensor rhatLoss;
				if (batch.rhatTargets.defined() && models["rhat1"] && models["rhat2"]) {
					auto yr = batch.rhatTargets.slice(0, start, stop).to(device, true, true).flatten();
					torch::Tensor& trunkR = fnValueTrunk();
					for (Model* rh : { models["rhat1"], models["rhat2"] }) {
						auto pred = rh->Forward(trunkR, false).flatten().to(torch::kFloat32);
						auto u = yr - pred;
						auto tau = config.vdagTheoryTau;
						auto w = torch::where(u > 0, torch::full_like(u, tau), torch::full_like(u, 1.f - tau));
						auto l = (w * u * u).mean() * batchSizeRatio;
						auto& firstLin = rh->seq->named_parameters()["0.weight"];
						l = l + config.vdagTheoryL1 * firstLin.norm(2, /*dim=*/0).sum() * batchSizeRatio;
						rhatLoss = rhatLoss.defined() ? rhatLoss + l : l;
					}
					avgRhatLoss += rhatLoss.detach().cpu().item<float>();
				}

				segMark("vdag");
				torch::Tensor vdagLoss;
				dbgVdagRows = batch.vdagTargets.defined() ? (float)batch.vdagTargets.numel() : -1.f;
				dbgRhatRows = batch.rhatTargets.defined() ? (float)batch.rhatTargets.numel() : -1.f;
				if (batch.vdagTargets.defined() && models["vdag1"] && models["vdag2"]) {
					auto yv = batch.vdagTargets.slice(0, start, stop).to(device, true, true).flatten();
					torch::Tensor& trunkV = fnValueTrunk();
					// PLANT: hypothesis rows from the theory, EVENT-MASKED. r-hat is a
					// REWARD theory, not a VALUE theory - seeding V-dagger with its small
					// interior predictions is ballast that flattens the field and kills the
					// backward relay (measured). Seed only where it predicts a real event.
					torch::Tensor ySeed, mSeed;
					if (models["rhat1"] && models["rhat2"] && rhatMaxObserved > 0) {
						RG_NO_GRAD;
						auto ra = models["rhat1"]->Forward(trunkV.detach(), false).flatten().to(torch::kFloat32);
						auto rb = models["rhat2"]->Forward(trunkV.detach(), false).flatten().to(torch::kFloat32);
						ySeed = torch::maximum(ra, rb).clamp(0.f, rhatMaxObserved);
						mSeed = (ySeed > config.vdagSeedFrac * rhatMaxObserved).to(torch::kFloat32);
					}
					// TWIN SPREAD: mean |V1 - V2| on the same rows. The min-in-target anti-ratchet
					// only works while the twins are DIFFERENT functions, and as of 2026-07-29
					// they share a critic_trunk and keep just two private layers each - so their
					// disagreement is now a thing that can quietly go to zero. Compare against
					// Headroom/Yv Abs (the target scale): a spread collapsing toward 0 while H
					// climbs is the 0.3 -> 11.8 inflation shape from COMPOSITION_CRITIC.md 4.4.
					torch::Tensor twinPredA;
					for (Model* vh : { models["vdag1"], models["vdag2"] }) {
						auto pred = vh->Forward(trunkV, false).flatten().to(torch::kFloat32);
						if (!twinPredA.defined()) {
							twinPredA = pred.detach();
						} else {
							avgVdagTwinSpread += (twinPredA - pred.detach())
								.abs().mean().item<float>();
						}
						auto u = yv - pred;
						auto w = torch::where(u > 0,
							torch::full_like(u, config.vdagTau), torch::full_like(u, 1.f - config.vdagTau));
						auto l = (w * u * u).mean() * batchSizeRatio;
						if (ySeed.defined() && mSeed.sum().item<float>() > 0) {
							auto us = ySeed - pred;
							auto ws = torch::where(us > 0,
								torch::full_like(us, config.vdagTau), torch::full_like(us, 1.f - config.vdagTau));
							l = l + config.vdagSeedWeight * ((mSeed * ws * us * us).sum()
								/ (mSeed.sum() + 1e-6f)) * batchSizeRatio;
						}
						vdagLoss = vdagLoss.defined() ? vdagLoss + l : l;
					}
					avgVdagLoss += vdagLoss.detach().cpu().item<float>();
					dbgVdagRaw = vdagLoss.detach().cpu().item<float>();
					dbgYvAbs = yv.abs().mean().item<float>();
				}

				// CRITIC CONTEXT Phase A: measurement-only side heads. Every input is DETACHED (the trunk read, the live critic's value),
				// so no gradient reaches critic_trunk, shared_head or the policy; the loss trains only these heads' own weights.
				segMark("ctx_heads");
				torch::Tensor ctxLoss;
				if (batch.criticCtx.defined() && models["critic_ctx_both"]) {
					torch::Tensor ctxB = batch.criticCtx.slice(0, start, stop).to(device, true, true);
					torch::Tensor trunkD = fnValueTrunk().detach().to(torch::kFloat32);
					torch::Tensor vOld;
					{
						RG_NO_GRAD;
						vOld = models["critic"]->Forward(trunkD, false).flatten().to(torch::kFloat32);
					}
					torch::Tensor tgt = targetValues.flatten().to(torch::kFloat32);
					torch::Tensor ins[4] = {
						torch::cat({ ctxB.slice(1, 0, CTX_SRC_DIMS), trunkD }, 1),
						torch::cat({ ctxB.slice(1, CTX_SRC_DIMS, CTX_DIMS), trunkD }, 1),
						torch::cat({ ctxB, trunkD }, 1),
						trunkD };
					for (int h = 0; h < 4; h++) {
						auto delta = models[CTX_HEADS[h]]->Forward(ins[h], false).flatten().to(torch::kFloat32);
						auto l = mseLoss(vOld + delta, tgt) * batchSizeRatio;
						ctxLoss = ctxLoss.defined() ? ctxLoss + l : l;
					}
				}

				// CRITIC HEADS: measurement-only. Inputs detached (the trunk read and the live critic's value), so the loss trains only these heads.
				torch::Tensor headsLoss;
				if (batch.headLabels.defined() && models["heads_ev"]) {
					torch::Tensor lab = batch.headLabels.slice(0, start, stop).to(device, true, true);
					torch::Tensor trunkH;
					{
						// headsCouple c (GGL_HEADS_COUPLE, default 0 = exactly detached): value c, gradient scaled by c into the critic trunk and shared head.
						torch::Tensor tv = fnValueTrunk().to(torch::kFloat32);
						float c = CriticHeadsCouple();
						trunkH = c > 0.f ? (tv * c + tv.detach() * (1.f - c)) : tv.detach();
					}
					torch::Tensor tgtH = targetValues.flatten().to(torch::kFloat32);
					auto fnEvLoss = [&](const torch::Tensor& logits, const torch::Tensor& labs) {
						torch::Tensor l = torch::binary_cross_entropy_with_logits(logits.select(1, HEAD_EV_OUT - 1), labs.select(1, HEAD_HORIZONS));
						for (int k = 0; k < HEAD_HORIZONS; k++)
							l = l + torch::nn::functional::cross_entropy(logits.slice(1, k * HEAD_CLASSES, (k + 1) * HEAD_CLASSES), labs.select(1, k).to(torch::kLong));
						return l;
					};
					torch::Tensor lEv = fnEvLoss(models["heads_ev"]->Forward(trunkH, false).to(torch::kFloat32), lab);
					torch::Tensor perm = torch::randperm(lab.size(0), torch::TensorOptions().dtype(torch::kLong).device(lab.device()));
					torch::Tensor lCtl = fnEvLoss(models["heads_ctl"]->Forward(trunkH, false).to(torch::kFloat32), lab.index_select(0, perm)); // shuffled labels
					torch::Tensor vOldH;
					{
						RG_NO_GRAD;
						vOldH = models["critic"]->Forward(trunkH, false).flatten().to(torch::kFloat32);
					}
					torch::Tensor lVb = mseLoss(models["heads_vb"]->Forward(trunkH, false).flatten().to(torch::kFloat32), tgtH);
					torch::Tensor errTgt = (tgtH - vOldH).pow(2).detach();
					torch::Tensor lUe = mseLoss(models["heads_uerr"]->Forward(trunkH, false).flatten().to(torch::kFloat32), errTgt);
					headsLoss = (lEv + lCtl + lVb + lUe) * batchSizeRatio;
					headsLossAcc = headsLossAcc.defined() ? headsLossAcc + headsLoss.detach() : headsLoss.detach();
					headsLossN++;
				}

				// ===================== GEOMETRY: the HJB residual =====================
				// (1 - gamma) V(s) = r_hat(s) + gamma * || grad_s V(s) ||_Sigma(s)
				//
				// The gradient here is w.r.t. the INPUT, not the parameters — that is the whole
				// cost of this rung: one extra backward through geo_v per minibatch. create_graph
				// is required so the residual stays differentiable in the parameters.
				//
				// r_hat and Sigma are fit on the RESERVOIR (stationary targets, see config); the
				// residual is solved on the CURRENT states, which is where the field is read.
				segMark("geo");
				torch::Tensor geoLoss;
				if (models["geo_v"] && geoResFill > 1024) {
					// HJB residual ONLY - the world-facing fits (Sigma, r_hat) train once per
					// Learn call before the epoch loop, and are read here frozen (no_grad).
					auto gin = obs.detach().clone().set_requires_grad(true);
					auto vg = models["geo_v"]->Forward(gin, false).flatten().to(torch::kFloat32);
					auto grads = torch::autograd::grad({ vg.sum() }, { gin }, {}, true, true);
					auto gx = grads[0];
					int64_t od = gin.size(1);
					torch::Tensor sig, rh;
					{
						RG_NO_GRAD;
						auto so = models["geo_sigma"]->Forward(obs, false).to(torch::kFloat32);
						sig = so.slice(1, od, 2 * od).clamp(-8.f, 2.f).exp() * config.geoSigmaScale;
						rh = models["geo_rew"]->Forward(obs, false).flatten().to(torch::kFloat32);
					}
					// NO advection term: mu is estimated under the POLICY, so including it
					// re-imports the habit this rung exists to see past (measured: drift-on
					// loses the beats-habit property at every sigma).
					auto gnorm = (gx.pow(2) * sig.pow(2)).sum(-1).clamp_min(1e-12f).sqrt();
					auto resid = (1.f - config.gaeGamma) * vg - rh - config.gaeGamma * gnorm;
					auto hjb = resid.pow(2).mean() * batchSizeRatio;

					geoLoss = hjb;
					// No syncs here: accumulate, item once after the epoch loop.
					geoResidAcc = geoResidAcc.defined() ? geoResidAcc + hjb.detach() : hjb.detach();
					auto vgm = vg.detach().mean();
					geoMeanAcc = geoMeanAcc.defined() ? geoMeanAcc + vgm : vgm;
					geoMbCount++;
				}

				// Reachability aux losses (InfoNCE on a subsample; gradient flows into the shared head)
				segMark("reach");
				torch::Tensor reachLoss, carStateLoss;
				if (reach && batch.carHerGoals.defined()) {
					int64_t mbRows = stop - start;
					int64_t sub = RS_MIN((int64_t)config.reachability.infoSubSample, mbRows);
					if (sub > 1) {
						torch::Tensor subIdx = torch::randperm(mbRows, TensorOptions().dtype(kLong)).slice(0, 0, sub);
						torch::Tensor subIdxDev = subIdx.to(device);

						torch::Tensor subObs = obs.index_select(0, subIdxDev);
						torch::Tensor subActs = acts.index_select(0, subIdxDev);
						torch::Tensor subCarGoals = batch.carHerGoals.slice(0, start, stop)
							.index_select(0, subIdx).to(device, true, true);

						torch::Tensor trunkOut = models["shared_head"]
							? models["shared_head"]->Forward(subObs, false)
							: subObs;
						torch::Tensor sa = reach->EncodeStateAction(trunkOut, subActs);

						auto carRes = reach->ComputeInfoNCELoss(reach->psiCar, sa, subCarGoals);
						if (carRes.loss.defined()) {
							reachLoss = carRes.loss;
							avgReachCarAcc += carRes.categoricalAccuracy;
						}

						// The ball head only trains on rows from episodes where the ball moved
						if (batch.ballHerGoals.defined() && batch.ballMovedMask.defined()) {
							torch::Tensor subMoved = batch.ballMovedMask.slice(0, start, stop).index_select(0, subIdx);
							torch::Tensor movedIdx = subMoved.nonzero().flatten();
							if (movedIdx.size(0) > 1) {
								torch::Tensor subBallGoals = batch.ballHerGoals.slice(0, start, stop)
									.index_select(0, subIdx).index_select(0, movedIdx).to(device, true, true);
								auto ballRes = reach->ComputeInfoNCELoss(
									reach->psiBall, sa.index_select(0, movedIdx.to(device)), subBallGoals);
								if (ballRes.loss.defined()) {
									reachLoss = reachLoss.defined() ? reachLoss + ballRes.loss : ballRes.loss;

									// Tiny subsets give chance-inflated accuracy (chance = 1/rows,
									// e.g. 50% at 2 rows); don't let them feed the gate anneal
									if (movedIdx.size(0) >= 32)
										avgReachBallAcc += ballRes.categoricalAccuracy;
								}
							}
						}

						// Car-state head: same InfoNCE on canonical car-state HER goals, on ALL rows
						// (no move-mask - the car always has a state). Its state-action side is
						// DETACHED (gradient confined to psi_carstate) unless carStateCouple > 0:
						// on 2026-07-14 this term shipped fully coupled while the fresh head was at
						// chance, and its loss (~2x every other aux term combined) churned the
						// shared trunk - Rating slid ~125 across all modes in ~500 iterations with
						// every behavioral guard green. Detached is exactly the offline-validated
						// frozen-phi regime (calibration monotone at ~7x the ball head's margin),
						// so the head keeps its frontier-detector role at zero policy risk. Kept
						// OUT of reachLoss so Reach/Aux Loss keeps meaning "trunk-coupled aux
						// pressure" (its 0.5 baseline is the fix's verification signal on wandb).
						if (reach->psiCarState && batch.carStateHerGoals.defined()) {
							torch::Tensor subCarStateGoals = batch.carStateHerGoals.slice(0, start, stop)
								.index_select(0, subIdx).to(device, true, true);
							float couple = config.reachability.carStateCouple;
							torch::Tensor saCS = couple >= 1.f ? sa
								: (couple <= 0.f ? sa.detach()
									: sa.detach() + (sa - sa.detach()) * couple);
							auto carStateRes = reach->ComputeInfoNCELoss(reach->psiCarState, saCS, subCarStateGoals);
							if (carStateRes.loss.defined()) {
								carStateLoss = carStateRes.loss
									* config.reachability.auxLossWeight * batchSizeRatio;
								avgReachCarStateLoss += carStateLoss.detach().cpu().item<float>();
								avgReachCarStateAcc += carStateRes.categoricalAccuracy;
							}
						}

						if (reachLoss.defined()) {
							reachLoss = (reachLoss + reach->StateActionVarPenalty(sa))
								* config.reachability.auxLossWeight * batchSizeRatio;
							avgReachLoss += reachLoss.detach().cpu().item<float>();
						}
					}
				}

				if (trainPolicy) {
					segMark("tail");
					// Compute KL divergence & clip fraction using SB3 method for reporting;
					{
						RG_NO_GRAD;

						auto logRatio = logProbs - oldProbs;
						auto klTensor = (exp(logRatio) - 1) - logRatio;
						avgDivergence += klTensor.mean().detach().cpu().item<float>();

						auto clipFraction = mean((abs(ratio - 1) > config.clipRange).to(kFloat));
						avgClip += clipFraction.cpu().item<float>();
					}
				}

				// One combined backward so policy, critic and reachability gradients
				// accumulate into the shared head together
				torch::Tensor totalLoss;
				if (trainPolicy)
					totalLoss = ppoLoss;
				if (trainCritic)
					totalLoss = totalLoss.defined() ? totalLoss + criticLoss : criticLoss;
				if (goalCriticLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + goalCriticLoss : goalCriticLoss;
				if (goalCriticShortLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + goalCriticShortLoss : goalCriticShortLoss;
				if (reachLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + reachLoss : reachLoss;
				if (carStateLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + carStateLoss : carStateLoss;
				if (vdagLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + vdagLoss : vdagLoss;
				if (rhatLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + rhatLoss : rhatLoss;
				if (geoLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + geoLoss : geoLoss;
				if (ctxLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + ctxLoss : ctxLoss;
				if (headsLoss.defined())
					totalLoss = totalLoss.defined() ? totalLoss + headsLoss : headsLoss;

				// ARCHIVE replay: convert the field into POLICY. PBRS with a good field is
				// neutral BY THEOREM, so ascent must be imitated directly. Weights are
				// RE-COMPUTED with the CURRENT field, so entries that no longer climb drop
				// out on their own (no eviction heuristic, no stale imitation).
				if (config.vdagArchiveEnabled && trainPolicy && archFill > 64 && models["vdag1"]) {
					int64_t nRep = RS_MIN((int64_t)512, archFill);
					auto ridx = torch::randint(0, archFill, { nRep }, torch::TensorOptions().dtype(torch::kLong));
					auto rs = archObs.index_select(0, ridx).to(device, true);
					auto rsn = archNextObs.index_select(0, ridx).to(device, true);
					auto ra = archAct.index_select(0, ridx).to(device, true);
					torch::Tensor wr;
					{
						RG_NO_GRAD;
						wr = torch::relu(config.gaeGamma * InferVdagMin(rsn) - InferVdagMin(rs));
					}
					auto live = wr > config.vdagArchiveLiveThresh;
					float liveFrac = live.to(torch::kFloat32).mean().item<float>();
					avgArchLive += liveFrac;
					if (live.any().item<bool>()) {
						auto li = live.nonzero().flatten();
						auto sObs = rs.index_select(0, li);
						auto sAct = ra.index_select(0, li);
						auto wSel = wr.index_select(0, li);
						wSel = (wSel / (wSel.mean() + 1e-8f)).clamp(0.f, 10.f);
						auto trunkA = models["shared_head"] ? models["shared_head"]->Forward(sObs, false) : sObs;
						auto logits = models["policy"]->Forward(trunkA, false);
						auto logp = torch::log_softmax(logits.to(torch::kFloat32), -1)
							.gather(1, sAct.view({ -1, 1 })).flatten();
						auto bc = config.vdagArchiveWeight * (wSel * (-logp)).mean() * batchSizeRatio;
						totalLoss = totalLoss.defined() ? totalLoss + bc : bc;
					}
				}

				segMark("end");
				evStop(evFwd);
				evStart(evBwd);
				if (totalLoss.defined())
					totalLoss.backward();
				evStop(evBwd);
			};

			
			if (device.is_cpu()) {
				// Just run one minibatch
				fnRunMinibatch(0, curBatchSize);
			} else {
				for (int64_t mbs = 0; mbs < curBatchSize; mbs += config.miniBatchSize) {
					int64_t start = mbs;
					int64_t stop = RS_MIN(start + config.miniBatchSize, curBatchSize);
					fnRunMinibatch(start, stop);
					static thread_local std::chrono::steady_clock::time_point lightMark; // light mode (Util/LightMode.h)
					LightMode::Get().Pace(lightMark, [&] { c10::cuda::getCurrentCUDAStream(device.index()).synchronize(); });
				}
			}


			evStart(evClip);
			if (trainPolicy)
				nn::utils::clip_grad_norm_(models["policy"]->parameters(), 0.5f);
			if (trainCritic)
				nn::utils::clip_grad_norm_(models["critic"]->parameters(), 0.5f);

			if (trainSharedHead)
				nn::utils::clip_grad_norm_(models["shared_head"]->parameters(), 0.5f);

			// Same 0.5 as every other block. It carries the SUM of four value heads' gradients,
			// so it is the last place an unclipped block would be acceptable.
			if (models["critic_trunk"])
				nn::utils::clip_grad_norm_(models["critic_trunk"]->parameters(), 0.5f);

			if (models["goal_critic"])
				nn::utils::clip_grad_norm_(models["goal_critic"]->parameters(), 0.5f);

			if (models["goal_critic_short"])
				nn::utils::clip_grad_norm_(models["goal_critic_short"]->parameters(), 0.5f);

			// V-dagger twins clip at the same 0.5 as every other head. They were absent from
			// this list, which was harmless only because their LR was 0 - the moment the LR is
			// wired (same commit) 16.1M params would otherwise be the only unclipped block in
			// the model, on an expectile loss whose targets are the widest-scale ones here.
			for (const char* n : { "vdag1", "vdag2" })
				if (models[n])
					nn::utils::clip_grad_norm_(models[n]->parameters(), 0.5f);

			for (const char* n : { "geo_sigma", "geo_rew", "geo_v" })
				if (models[n])
					nn::utils::clip_grad_norm_(models[n]->parameters(), 1.0f);

			for (int h = 0; h < 4; h++)
				if (models[CTX_HEADS[h]])
					nn::utils::clip_grad_norm_(models[CTX_HEADS[h]]->parameters(), 0.5f);
			for (int h = 0; h < 4; h++)
				if (models[HEAD_MODELS[h]])
					nn::utils::clip_grad_norm_(models[HEAD_MODELS[h]]->parameters(), 0.5f);

			if (reach) {
				nn::utils::clip_grad_norm_(reach->phi->parameters(), 0.5f);
				nn::utils::clip_grad_norm_(reach->psiCar->parameters(), 0.5f);
				nn::utils::clip_grad_norm_(reach->psiBall->parameters(), 0.5f);
				if (reach->psiCarState)
					nn::utils::clip_grad_norm_(reach->psiCarState->parameters(), 0.5f);
			}

			evStop(evClip);
			evStart(evOpt);
			models.StepOptims();
			evStop(evOpt);
		}
	}

	// GEOMETRY debug panel values: one sync for the whole learn pass (see accumulators above).
	if (geoMbCount > 0) {
		dbgGeoResid = (geoResidAcc / (float)geoMbCount).cpu().item<float>();
		dbgGeoMean = (geoMeanAcc / (float)geoMbCount).cpu().item<float>();
	}

	// Compute magnitude of updates made to the policy and value estimator
	auto policyAfter = models["policy"]->CopyParams();
	auto criticAfter = models["critic"]->CopyParams();

	float policyUpdateMagnitude = (policyBefore - policyAfter).norm().item<float>();
	float criticUpdateMagnitude = (criticBefore - criticAfter).norm().item<float>();
	float vdagUpdateMagnitude = vdagBefore.defined()
		? (vdagBefore - models["vdag1"]->CopyParams()).norm().item<float>() : 0.f;

	if (phaseTimers) {
		// The .item() calls above synchronised the device, so every event has completed.
		auto sumMs = [&](std::vector<std::unique_ptr<PhaseEv>>& v) { float t = 0; for (auto& e : v) t += e->a.elapsed_time(e->b); return t; };
		try {
			report["Learn Phase/Fwd+Loss ms"] = sumMs(evFwd);
			report["Learn Phase/Backward ms"] = sumMs(evBwd);
			report["Learn Phase/Clip ms"] = sumMs(evClip);
			report["Learn Phase/Optimizer ms"] = sumMs(evOpt);
			report["Learn Phase/Minibatches"] = (float)evFwd.size();
			{
				std::map<std::string, float> seg;
				for (size_t i = 0; i + 1 < segMarks.size(); i++)
					if (std::string(segMarks[i]->label) != "end")
						seg[segMarks[i]->label] += segMarks[i]->ev.elapsed_time(segMarks[i + 1]->ev);
				for (auto& kv : seg)
					report["Learn Phase/Seg " + kv.first + " ms"] = kv.second;
			}
		} catch (const std::exception& e) {
			RG_LOG("Learn phase timers unavailable: " << e.what());
		}
	}

	if (reach) {
		float carAcc = avgReachCarAcc.Get();
		float ballAcc = avgReachBallAcc.Get();
		// The ball head may not have trained at all (no ball movement yet); use the car head alone then
		lastReachAccuracy = (avgReachBallAcc.count > 0) ? RS_MIN(carAcc, ballAcc) : carAcc;
		if (avgReachCarAcc.count > 0)
			lastReachTrained = true;

		report["Reach/Car Accuracy"] = carAcc;
		report["Reach/Ball Accuracy"] = ballAcc;
		if (avgReachCarStateAcc.count > 0)
			report["Reach/Car State Accuracy"] = avgReachCarStateAcc.Get();
		// Reported apart from Aux Loss: with carStateCouple=0 this term never touches
		// the trunk, and folding it in is what masked the 2026-07-14 aux-pressure jump
		if (avgReachCarStateLoss.count > 0)
			report["Reach/Car State Loss"] = avgReachCarStateLoss.Get();
		report["Reach/Aux Loss"] = avgReachLoss.Get();
	}
	// 2026-11-19: this block used to sit INSIDE `if (reach)` despite its indentation, so with reachability off (every GCO run) the twin-health panels
	// (Vdag Loss / Update Magnitude / Twin Spread / Yv Abs) never printed and an inert or collapsed twin pair was invisible.
	if (models["vdag1"]) {
		report["Headroom/Vdag Loss"] = avgVdagLoss.Get();
		// Must be > 0. It was exactly 0 for the whole run until the LR was wired (2026-07-25);
		// if it reads 0 again, HEADROOM is inert and its 0.15-sigma injection is noise.
		report["Headroom/Vdag Update Magnitude"] = vdagUpdateMagnitude;
		// Must stay clearly above 0 - read it against Headroom/Yv Abs (the target scale).
		// 0 means the twins have converged to a single function and min(V1,V2) has stopped
		// being a pessimism operator, which is how the seek term inflates with nothing
		// behind it. Added 2026-07-29 with the critic trunk, which is what made twin
		// collapse plausible: they now share their first three layers.
		if (avgVdagTwinSpread.count > 0)
			report["Headroom/Vdag Twin Spread"] = avgVdagTwinSpread.Get();
		// Row counts: -1 means the targets never reached the batch (broken plumbing),
		// which is indistinguishable from "loss is small" on the loss panel alone.
		report["Headroom/Vdag Rows"] = dbgVdagRows;
		report["Headroom/Rhat Rows"] = dbgRhatRows;
		report["Headroom/Rhat Entry"] = dbgRhatEntry;
		report["Headroom/Vdag Raw"] = dbgVdagRaw;
		report["Headroom/Rhat Entry"] = dbgRhatEntry;
		report["Headroom/Vdag Raw"] = dbgVdagRaw;
		report["Headroom/Yv Abs"] = dbgYvAbs;
		if (models["rhat1"]) {
			report["Headroom/Rhat Loss"] = avgRhatLoss.Get();
			report["Headroom/Rhat Max Obs"] = rhatMaxObserved;
		}
		if (archFill > 0) {
			report["Headroom/Archive Fill"] = (float)archFill;
			report["Headroom/Archive Live Frac"] = avgArchLive.Get();
		}
		if (models["geo_v"]) {
			// Geo/Residual is the HEALTH GATE for this rung. Offline it sat at ~1e-4 while the
			// mechanism worked and grew 100-250x once r_hat drifted under it — which is exactly
			// when every actuation variant stopped helping. A rising trend means the field is no
			// longer V_geo and the injection has become a persistent orthogonal push. Reservoir
			// Fill should saturate at geoReservoir; if it does not, the stationary fits are
			// effectively still on a sliding window and the residual will run away.
			report["Geo/Residual"] = dbgGeoResid;
			report["Geo/Rew Loss"] = dbgGeoRew;
			report["Geo/V Mean"] = dbgGeoMean;
			report["Geo/Reservoir Fill"] = (float)geoResFill;
		}
	}

	// Assemble and return report
	report["Policy Entropy"] = avgEntropy.Get();
	report["Mean KL Divergence"] = avgDivergence.Get();
	if (!isFirstIteration) {
		// These metrics give bad data on the first iteration, which will mess up graph scaling
		// So we'll just skip them for the first iteration
		report["Policy Loss"] = avgPolicyLoss.Get();
		report["Policy Relative Entropy Loss"] = avgRelEntropyLoss.Get();
		report["Critic Loss"] = avgCriticLoss.Get();
		if (avgGoalCriticLoss.count > 0)
			report["GoalCritic/Loss"] = avgGoalCriticLoss.Get();
		if (avgGoalCriticShortLoss.count > 0)
			report["GoalCriticShort/Loss"] = avgGoalCriticShortLoss.Get();

		if (config.useGuidingPolicy)
			report["Guiding Loss"] = avgGuidingLoss.Get();

		report["SB3 Clip Fraction"] = avgClip.Get();
		report["Policy Update Magnitude"] = policyUpdateMagnitude;
		report["Critic Update Magnitude"] = criticUpdateMagnitude;
		if (goalShortBefore.defined()) // must read > 0: a head left at lr = 0 never moves
			report["GoalCriticShort/Update Magnitude"] = (goalShortBefore - models["goal_critic_short"]->CopyParams()).norm().item<float>();
	{
		const char* hs[4] = { "ev", "ctl", "vb", "uerr" };
		for (int h = 0; h < 4; h++)
			if (headsBefore[h].defined())
				report[std::string("Heads/Update Magnitude ") + hs[h]] = (headsBefore[h] - models[HEAD_MODELS[h]]->CopyParams()).norm().item<float>();
		if (headsLossAcc.defined() && headsLossN > 0)
			report["Heads/Loss"] = headsLossAcc.cpu().item<float>() / headsLossN;
	}
	{
		// Must be > 0 for every head (the lr=0 trap): 0 means the side heads are inert and the paired EV panels read nothing.
		const char* suf[4] = { "src", "clk", "both", "nul" };
		for (int h = 0; h < 4; h++)
			if (ctxBefore[h].defined())
				report[std::string("GCO/Ctx Update Magnitude ") + suf[h]] = (ctxBefore[h] - models[CTX_HEADS[h]]->CopyParams()).norm().item<float>();
	}


		// PLASTICITY (promoted from the retired PSD subsystem, 2026-07-25). Weights-only, no data
		// batch, so it is cheap enough to run every iteration. Effective-rank decay is the
		// measurement that justified the residual architecture (45a59d5); keeping it means the
		// project can still check whether that change did what it was chosen to do.
		{
			auto lins = Plasticity::LinearLayers(models["policy"]);
			if (!lins.empty())
				report["Plasticity/Policy EffRank"] = Plasticity::EffectiveRank(lins.back()->weight);
			report["Plasticity/Policy Dead Units"] = Plasticity::DeadUnitFraction(models["policy"]);
			if (models["shared_head"]) {
				auto tl = Plasticity::LinearLayers(models["shared_head"]);
				if (!tl.empty())
					report["Plasticity/Trunk EffRank"] = Plasticity::EffectiveRank(tl.back()->weight);
			}
		}
	}

}

void GGL::PPOLearner::SaveTo(std::filesystem::path folderPath) {
	models.Save(folderPath);
}

void GGL::PPOLearner::LoadFrom(std::filesystem::path folderPath)  {
	if (!std::filesystem::is_directory(folderPath))
		RG_ERR_CLOSE("PPOLearner:LoadFrom(): Path " << folderPath << " is not a valid directory");

	models.Load(folderPath, true, true);

	SetLearningRates(config.policyLR, config.criticLR);
}

void GGL::PPOLearner::SetLearningRates(float policyLR, float criticLR) {
	config.policyLR = policyLR;
	config.criticLR = criticLR;

	models["policy"]->SetOptimLR(policyLR);
	models["critic"]->SetOptimLR(criticLR);

	if (models["shared_head"])
		models["shared_head"]->SetOptimLR(RS_MIN(policyLR, criticLR));

	// The critic trunk is value-side only (nothing but value heads read it), so it takes the
	// critic's LR rather than the shared trunk's min(policy, critic). Same trap as the V-dagger
	// twins below: omit it here and Model's ctor leaves its optimizer at lr = 0, which under Muon
	// is an exact no-op - the entire shared value body would sit frozen at random init while
	// every head trained on its output.
	if (models["critic_trunk"])
		models["critic_trunk"]->SetOptimLR(criticLR);

	if (models["goal_critic"])
		models["goal_critic"]->SetOptimLR(config.goalCritic.lr);

	if (models["goal_critic_short"])
		models["goal_critic_short"]->SetOptimLR(config.goalCriticShort.lr);

	// HEADROOM V-dagger twins. These were MISSING here from the day they were added
	// (9856813), and Model's ctor builds every optimizer at lr=0 (Util/Models.cpp) - under
	// Muon, which they inherit from the critic config, lr=0 is an exact no-op. So 16.1M
	// params (42% of the net) sat frozen at random init while H = relu(min(V1,V2) - V_real)
	// was still injected into advantages at vdagSeekBeta and still backpropagated into the
	// shared trunk. Found by the 2026-07-25 audit. Wiring this turns HEADROOM on for the
	// FIRST time - treat a regression here as a new deployment, not a fix gone wrong.
	// They mirror the critic's architecture and target scale, so they take criticLR.
	for (const char* n : { "vdag1", "vdag2" })
		if (models[n])
			models[n]->SetOptimLR(criticLR);

	// GEOMETRY nets. Same lr=0 trap as every head above (Model's ctor builds optimizers at
	// zero, which is an exact no-op under Muon) — the fault that left V-dagger frozen at random
	// init for 3.4B steps while its loss still reshaped the trunk. Named explicitly.
	for (const char* n : { "geo_sigma", "geo_rew", "geo_v" })
		if (models[n])
			models[n]->SetOptimLR(config.geoLR);

	// CRITIC CONTEXT Phase A heads: the same lr=0 trap as every head above. Named explicitly; "Ctx Update Magnitude" must read > 0.
	for (const char* n : { "critic_ctx_src", "critic_ctx_clk", "critic_ctx_both", "critic_ctx_nul" })
		if (models[n])
			models[n]->SetOptimLR(criticLR);

	// CRITIC HEADS: same lr=0 trap. Named explicitly; "Heads/Update Magnitude" must read > 0.
	for (const char* n : { "heads_ev", "heads_ctl", "heads_vb", "heads_uerr" })
		if (models[n])
			models[n]->SetOptimLR(criticLR);

	// THEORY r-hat twins: same trap (ctor builds optimizers at lr=0 = exact no-op under
	// Muon). They regress a REWARD, not a return, so they take criticLR as well.
	for (const char* n : { "rhat1", "rhat2" })
		if (models[n])
			models[n]->SetOptimLR(criticLR);

	RG_LOG("PPOLearner: " << RS_STR(std::scientific << "Set learning rate to [" << policyLR << ", " << criticLR << "]"));
}

GGL::ModelSet GGL::PPOLearner::GetPolicyModels() {
	ModelSet result = {};
	for (Model* model : models) {
		std::string name = model->modelName;
		// "critic_trunk" is the value-side shared body - value-only, like the heads that read it.
		// Eval/act paths never touch it (InferPolicyProbsFromModels reads shared_head + policy),
		// and at 4.76M params it would otherwise be cloned into all 32 archived versions.
		if (name == "critic" || name == "goal_critic" || name == "goal_critic_short" || name == "critic_trunk")
			continue;

		// HEADROOM V-dagger twins mirror the CRITIC head's config, so they are value heads and
		// belong with critic/goal_critic above. Policy versions and the render hot-swap only ever
		// ACT (InferPolicyProbsFromModels reads shared_head + policy; eval paths feed zero wire),
		// so cloning these into every version was pure waste: at the 5x1280 critic sizing they are
		// ~16.1M params = ~64MB of GPU *per version*, and maxOldVersions is 32 -> ~2.06GB of the
		// card held by value twins that are never evaluated. That is what was OOM-crashing the
		// residual cold start (2026-07-25, 3 crashes/9h, all CUDA OOM with <200MB free).
		// Old version dirs keep their now-unread vdag1/vdag2 files; Load() only requires the models
		// the template asks for, so this is backward-compatible.
		if (name.rfind("vdag", 0) == 0)
			continue;

		// Reachability heads are training-time-only; old policy versions don't carry them
		if (name.rfind("reach_", 0) == 0)
			continue;

		// The geometric critic (geo_sigma / geo_rew / geo_v) is three standalone VALUE-side nets on raw obs -
		// acting never reads them. Leaving them out also lets a checkpoint trained with geoEnabled = false (the
		// slimmed exploiter runs, docs/EXPLOITERS.md) load as an opponent. Old version dirs keep their now-unread
		// GEO_* files; Load() only requires the models the template asks for.
		if (name.rfind("geo_", 0) == 0)
			continue;

		// CRITIC CONTEXT Phase A heads are value-side measurement heads: never cloned into policy versions
		if (name.rfind("critic_ctx", 0) == 0)
			continue;
		if (name.rfind("heads_", 0) == 0) // critic-heads test: value-side measurement heads, never cloned into policy versions
			continue;

		result.Add(model);
	}
	return result;
}