#include "FuryOpponent.h"
#include "ExternalSampling.h"
#include "Fury/FuryOBSPadded200B.h"
#include "Fury/KickoffFunctions.h"
#include "PPO/PPOLearner.h"

#include <algorithm>
#include <cmath>
#include <set>

using namespace RLGC;

namespace {
	// AdvancedActionOld::make_lookup_table(4, 5, 5, 7, true), from Fury (MIT)
	std::vector<std::array<float, 8>> MakeTable() {
		auto bins = [](int n, bool endpoint = true) {
			std::vector<float> v(n);
			for (int i = 0; i < n; ++i) {
				const float t = (endpoint ? static_cast<float>(i) / (n - 1) : static_cast<float>(i) / n);
				v[i] = -1.f + 2.f * t;
			}
			return v;
		};
		constexpr int subdivisions = 5, flipBins = 7;
		std::vector<std::array<float, 8>> acts;
		const auto thr = bins(4), str = bins(5);
		for (float t : thr)
			for (float s : str)
				for (int b = 0; b < 2; ++b)
					for (int h = 0; h < 2; ++h) {
						if (b == 1 && t != 1.f) continue;
						acts.push_back({ t, s, 0.f, s, 0.f, 0.f, (float)b, (float)h });
					}
		const int count = 1 + static_cast<int>(std::pow(2, subdivisions / 2));
		const auto face1 = bins(count);
		const float delta = (face1.size() > 1 ? face1[1] - face1[0] : 2.f / count);
		std::vector<std::pair<float, float>> face;
		for (float x : face1) for (float y : face1) face.emplace_back(x, y);
		if (subdivisions % 2 == 1) {
			std::vector<float> db(face1.begin(), face1.end() - 1);
			for (auto& u : db) u += delta / 2.f;
			for (float x : db) for (float y : db) face.emplace_back(x, y);
		}
		std::set<std::array<float, 3>> uniques;
		std::vector<std::array<float, 3>> points;
		for (auto& [fst, snd] : face)
			for (int axis = 0; axis < 3; ++axis)
				for (const int side : { -1, 1 }) {
					std::array<float, 3> arr;
					for (int d = 0; d < 3; ++d)
						if (d == axis) arr[d] = static_cast<float>(side);
						else arr[d] = (d == 0 ? fst : snd);
					if (uniques.insert(arr).second) points.push_back(arr);
				}
		for (auto& p : points) {
			const float pitch = p[0], yaw = p[1], roll = p[2];
			if (pitch == 0 && roll == 0 && std::find(str.begin(), str.end(), yaw) != str.end()) continue;
			for (int b = 0; b < 2; ++b)
				acts.push_back({ (float)b, yaw, pitch, yaw, roll, 0.f, (float)b, 0.f });
		}
		auto flips = bins(flipBins, false);
		flips.insert(flips.begin(), std::nanf(""));
		for (const float ang : flips) {
			float p = 0.f, r = 0.f;
			if (!std::isnan(ang)) {
				p = std::sin(ang);
				r = std::cos(ang);
				const float mag = std::max(std::abs(p), std::abs(r));
				p /= mag;
				r /= mag;
			}
			for (int b = 0; b < 2; ++b)
				acts.push_back({ (float)b, 0.f, p, 0.f, r, 1.f, (float)b, 1.f });
		}
		acts.push_back({ 0, 0, 0, 1, -1, 1, 0, 1 });
		acts.push_back({ 0, 0, 0, -1, 1, 1, 0, 1 });
		return acts;
	}
}

GGL::FuryOpponent::FuryOpponent(const std::string& modelFolder, torch::Device device) : device(device), table(MakeTable()) {
	name = "Fury";
	PartialModelConfig sharedHead, policy;
	sharedHead.layerSizes = { 1536, 1536 };
	sharedHead.addOutputLayer = false;
	policy.layerSizes = { 1024, 1024, 1024 };
	sharedHead.activationType = policy.activationType = ModelActivationType::RELU;
	sharedHead.addLayerNorm = policy.addLayerNorm = true;
	try {
		PPOLearner::MakeModels(false, OBS, (int)table.size(), sharedHead, policy, {}, {}, device, models);
		models.Load(modelFolder, false, false);
	} catch (const std::exception& e) {
		RG_ERR_CLOSE("FuryOpponent: failed to load SHARED_HEAD.lt/POLICY.lt from " << modelFolder << " (" << table.size() << " actions): " << e.what());
	}
	RG_LOG("FuryOpponent: model loaded from " << modelFolder << ", " << table.size() << " actions (Fury by HappyBavarian07, MIT)");
}

GGL::FuryOpponent::~FuryOpponent() {
	for (Model* model : models)
		delete model;
}

void GGL::FuryOpponent::BeginServe(int numPlayers) {
	prev.assign(numPlayers, Row8{});
	std::fill(started.begin(), started.end(), 0);
}

void GGL::FuryOpponent::Act(const std::vector<GameState>& states, const std::vector<bool>& isOld,
	const std::vector<uint8_t>& prevArenaTerminals, std::vector<int>& outActionIdx) {

	RG_NO_GRAD;
	if (rawActions.size() != isOld.size())
		rawActions.assign(isOld.size(), Action(0, 0, 0, 0, 0, 0, 0, 0));
	if (prev.size() != isOld.size())
		prev.assign(isOld.size(), Row8{});
	if (builders.size() < states.size()) {
		builders.resize(states.size());
		started.resize(states.size(), 0);
	}
	std::vector<float> obs;
	std::vector<int> who;
	int global = 0;
	for (int a = 0; a < (int)states.size(); a++) {
		const GameState& gs = states[a];
		const int n = (int)gs.players.size();
		bool any = false;
		for (int i = 0; i < n; i++)
			any = any || isOld[global + i];
		if (any) {
			const bool fresh = !started[a] || (a < (int)prevArenaTerminals.size() && prevArenaTerminals[a] != 0);
			if (!builders[a])
				builders[a] = std::make_unique<GGLFury::FuryOBSPadded200B>(3,
					Vec(1 / CommonValues::SIDE_WALL_X, 1 / CommonValues::BACK_NET_Y, 1 / CommonValues::CEILING_Z));
			if (fresh) {
				started[a] = 1;
				builders[a]->Reset(gs);
				GGLFury::KickoffFunctions::ResetArenaCache(gs.lastArena);
				for (int i = 0; i < n; i++)
					prev[global + i] = Row8{};
			}
			for (int i = 0; i < n; i++) {
				if (!isOld[global + i])
					continue;
				Player p = gs.players[i];
				const Row8& r = prev[global + i];
				p.prevAction = Action(r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
				FList o = builders[a]->BuildObs(p, gs);
				if ((int)o.size() != OBS)
					RG_ERR_CLOSE("FuryOpponent: observation is " << o.size() << " floats, the net expects " << OBS);
				obs.insert(obs.end(), o.begin(), o.end());
				who.push_back(global + i);
			}
		}
		global += n;
	}
	if (who.empty())
		return;
	const int64_t b = (int64_t)who.size();
	std::vector<int> picks;
	try {
		auto tObs = torch::from_blob(obs.data(), { b, OBS }, torch::kFloat32).to(device);
		auto tMask = torch::ones({ b, (int64_t)table.size() }, torch::TensorOptions().dtype(torch::kUInt8).device(device));
		torch::Tensor t;
		PPOLearner::InferActionsFromModels(models, tObs, tMask, temperature <= 0.f, temperature > 0.f ? temperature : 1.f, false, &t, nullptr);
		picks = TENSOR_TO_VEC<int>(t.cpu());
	} catch (const std::exception& e) {
		RG_ERR_CLOSE("FuryOpponent::Act: inference failed (batch " << b << "): " << e.what());
	}
	for (int64_t i = 0; i < b; i++) {
		const Row8& r = table[picks[i]];
		prev[who[i]] = r;
		rawActions[who[i]] = Action(r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
		outActionIdx[who[i]] = 0; // unused: the raw action drives the car
	}
}
