#include "MegabyteOpponent.h"
#include "PPO/PPOLearner.h"

#include <RLGymCPP/Gamestates/StateUtil.h>
#include <RLGymCPP/ObsBuilders/AdvancedObs.h>

#include <algorithm>
#include <cmath>
#include <random>

using namespace RLGC;

namespace {
	// ByteObs::AddPlayerToObs (SubparNova, MIT): AdvancedObs' 29 floats plus a constant 1 = 30
	void AddPlayer(FList& obs, const Player& player, bool inv, const PhysState& ball) {
		auto phys = InvertPhys(player, inv);
		obs += phys.pos * AdvancedObs::POS_COEF;
		obs += phys.rotMat.forward;
		obs += phys.rotMat.up;
		obs += phys.vel * AdvancedObs::VEL_COEF;
		obs += phys.angVel * AdvancedObs::ANG_VEL_COEF;
		obs += phys.rotMat.Dot(phys.angVel) * AdvancedObs::ANG_VEL_COEF;
		obs += phys.rotMat.Dot(ball.pos - phys.pos) * AdvancedObs::POS_COEF;
		obs += phys.rotMat.Dot(ball.vel - phys.vel) * AdvancedObs::VEL_COEF;
		obs += player.boost / 100;
		obs += player.isOnGround;
		obs += player.HasFlipOrJump();
		obs += player.isDemoed;
		obs += player.hasJumped;
		obs += 1.f;
	}

	void KeepClosestToBall(std::vector<const Player*>& players, int maxCount, const Vec& ballPos) {
		if ((int)players.size() <= maxCount) return;
		std::partial_sort(players.begin(), players.begin() + maxCount, players.end(), [&ballPos](const Player* l, const Player* r) {
			const float ld = l->pos.DistSq(ballPos), rd = r->pos.DistSq(ballPos);
			if (ld != rd) return ld < rd;
			return l->carId < r->carId;
		});
		players.resize(maxCount);
	}
}

// ByteAction's table (SubparNova, MIT): 24 ground rows, then the aerial rows
static void MakeByteTable(std::vector<std::array<float, 8>>& actions, std::vector<uint8_t>& groundMask, std::vector<uint8_t>& airMask,
	std::vector<uint8_t>& jumpMask, std::vector<uint8_t>& boostMask, size_t& numGround) {
	constexpr float R_B[] = { 0, 1 }, R_F[] = { -1, 0, 1 };
	actions.clear();
	for (float throttle : R_F) for (float steer : R_F) for (float boost : R_B) for (float handbrake : R_B) {
		if (boost == 1 && throttle != 1) continue;
		actions.push_back({ throttle, steer, 0, steer, 0, 0, boost, handbrake });
	}
	numGround = actions.size();
	for (float pitch : R_F) for (float yaw : R_F) for (float roll : R_F) for (float jump : R_B) for (float boost : R_B) {
		if (jump == 1 && yaw != 0) continue;
		if (pitch == roll && roll == jump && jump == 0) continue;
		const float handbrake = (jump == 1) && (pitch != 0 || yaw != 0 || roll != 0);
		actions.push_back({ boost, yaw, pitch, yaw, roll, jump, boost, handbrake });
	}
	const size_t n = actions.size();
	groundMask.assign(n, 0); airMask.assign(n, 0); jumpMask.assign(n, 0); boostMask.assign(n, 0);
	for (size_t i = 0; i < n; i++) {
		const auto& a = actions[i]; // throttle, steer, pitch, yaw, roll, jump, boost, handbrake
		if (a[5] != 0) jumpMask[i] = 1;
		if (a[6] != 0) boostMask[i] = 1;
		if (i < numGround) groundMask[i] = 1;
		// the legacy DefaultAction mask: the strict boundary skips the first aerial row while airborne (as trained)
		if (i > numGround && a[5] == 0) airMask[i] = 1;
		if (i < numGround && a[0] == a[6] && (a[3] != 0) == (a[7] != 0)) airMask[i] = 1;
	}
}

void GGL::MegabyteOpponent::BuildObs(const Player& player, const GameState& state, std::vector<float>& out, uint64_t shuffleSeed) {
	constexpr int maxPlayers = 3;
	FList obs;
	obs.reserve(OBS);
	const bool inv = player.team == Team::ORANGE;
	auto ball = InvertPhys(state.ball, inv);
	auto& pads = state.GetBoostPads(inv);
	auto& padTimers = state.GetBoostPadTimers(!inv); // the orientation the policy was trained with (ByteObs, useCorrectBoostPadTimers = false)
	obs += ball.pos * AdvancedObs::POS_COEF;
	obs += ball.vel * AdvancedObs::VEL_COEF;
	obs += ball.angVel * AdvancedObs::ANG_VEL_COEF;
	for (int i = 0; i < player.prevAction.ELEM_AMOUNT; i++) obs += player.prevAction[i];
	for (int i = 0; i < CommonValues::BOOST_LOCATIONS_AMOUNT; i++)
		obs += pads[i] ? 1.f : 1.f / (1.f + padTimers[i]);
	const int mateSlots = maxPlayers - 1, oppSlots = maxPlayers;
	std::vector<const Player*> mates, opps;
	for (auto& o : state.players) {
		if (o.carId == player.carId) continue;
		(o.team == player.team ? mates : opps).push_back(&o);
	}
	KeepClosestToBall(mates, mateSlots, state.ball.pos);
	KeepClosestToBall(opps, oppSlots, state.ball.pos);
	obs += mates.size() / 2.f;
	obs += opps.size() / 3.f;
	FList self;
	AddPlayer(self, player, inv, ball);
	obs += self;
	const int per = (int)self.size();
	std::vector<FList> mateObs, oppObs;
	for (auto* p : mates) { FList o; AddPlayer(o, *p, inv, ball); mateObs.push_back(std::move(o)); }
	for (auto* p : opps) { FList o; AddPlayer(o, *p, inv, ball); oppObs.push_back(std::move(o)); }
	while ((int)mateObs.size() < mateSlots) mateObs.emplace_back(per, 0.f);
	while ((int)oppObs.size() < oppSlots) oppObs.emplace_back(per, 0.f);
	// the original shuffles both lists with a thread-local engine; a seeded engine keeps the distribution and makes tests repeatable
	std::mt19937_64 eng(shuffleSeed);
	std::shuffle(mateObs.begin(), mateObs.end(), eng);
	std::shuffle(oppObs.begin(), oppObs.end(), eng);
	for (auto& o : mateObs) obs += o;
	for (auto& o : oppObs) obs += o;
	out.assign(obs.begin(), obs.end());
}

std::vector<uint8_t> GGL::MegabyteOpponent::Mask(const Player& player) const {
	std::vector<uint8_t> result = player.isOnGround ? groundMask : airMask;
	if (player.boost <= 0.f)
		for (size_t i = 0; i < table.size(); i++) if (boostMask[i]) result[i] = 0;
	const bool turtled = player.worldContact.hasContact && player.worldContact.contactNormal.z > 0.9f;
	if (player.HasFlipOrJump() || turtled)
		for (size_t i = 0; i < table.size(); i++) if (jumpMask[i]) result[i] = 1;
	return result;
}

GGL::MegabyteOpponent::MegabyteOpponent(const std::string& modelFolder, torch::Device device) : device(device) {
	name = "Megabyte";
	MakeByteTable(table, groundMask, airMask, jumpMask, boostMask, numGround);
	PartialModelConfig sharedHead, policy;
	sharedHead.layerSizes = { 1024, 1024 };
	sharedHead.addOutputLayer = false;
	policy.layerSizes = { 1024, 1024, 512, 512 };
	sharedHead.activationType = policy.activationType = ModelActivationType::RELU;
	sharedHead.addLayerNorm = policy.addLayerNorm = true;
	try {
		PPOLearner::MakeModels(false, OBS, (int)table.size(), sharedHead, policy, {}, {}, device, models);
		models.Load(modelFolder, false, false);
	} catch (const std::exception& e) {
		RG_ERR_CLOSE("MegabyteOpponent: failed to load SHARED_HEAD.lt/POLICY.lt from " << modelFolder << " (" << table.size() << " actions): " << e.what());
	}
	RG_LOG("MegabyteOpponent: model loaded from " << modelFolder << ", " << table.size() << " actions (Megabyte by SubparNova, MIT)");
}

GGL::MegabyteOpponent::~MegabyteOpponent() {
	for (Model* model : models) delete model;
}

void GGL::MegabyteOpponent::BeginServe(int numPlayers) {
	prev.assign(numPlayers, Row8{});
}

void GGL::MegabyteOpponent::Act(const std::vector<GameState>& states, const std::vector<bool>& isOld,
	const std::vector<uint8_t>& prevArenaTerminals, std::vector<int>& outActionIdx) {

	RG_NO_GRAD;
	if (rawActions.size() != isOld.size())
		rawActions.assign(isOld.size(), Action(0, 0, 0, 0, 0, 0, 0, 0));
	if (prev.size() != isOld.size())
		prev.assign(isOld.size(), Row8{});
	std::vector<float> obs, one;
	std::vector<uint8_t> masks;
	std::vector<int> who;
	int global = 0;
	for (int a = 0; a < (int)states.size(); a++) {
		const GameState& gs = states[a];
		const int n = (int)gs.players.size();
		const bool fresh = a < (int)prevArenaTerminals.size() && prevArenaTerminals[a] != 0;
		for (int i = 0; i < n; i++) {
			if (fresh) prev[global + i] = Row8{};
			if (!isOld[global + i]) continue;
			Player p = gs.players[i];
			const Row8& r = prev[global + i];
			p.prevAction = Action(r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
			BuildObs(p, gs, one, 0x9E3779B97F4A7C15ull * (++calls));
			if ((int)one.size() != OBS)
				RG_ERR_CLOSE("MegabyteOpponent: observation is " << one.size() << " floats, the net expects " << OBS);
			obs.insert(obs.end(), one.begin(), one.end());
			const auto m = Mask(p);
			masks.insert(masks.end(), m.begin(), m.end());
			who.push_back(global + i);
		}
		global += n;
	}
	if (who.empty()) return;
	const int64_t b = (int64_t)who.size();
	std::vector<int> picks;
	try {
		auto tObs = torch::from_blob(obs.data(), { b, OBS }, torch::kFloat32).to(device);
		auto tMask = torch::from_blob(masks.data(), { b, (int64_t)table.size() }, torch::kUInt8).to(device);
		torch::Tensor t;
		PPOLearner::InferActionsFromModels(models, tObs, tMask, true, 1.f, false, &t, nullptr);
		picks = TENSOR_TO_VEC<int>(t.cpu());
	} catch (const std::exception& e) {
		RG_ERR_CLOSE("MegabyteOpponent::Act: inference failed (batch " << b << "): " << e.what());
	}
	for (int64_t i = 0; i < b; i++) {
		const Row8& r = table[picks[i]];
		prev[who[i]] = r;
		rawActions[who[i]] = Action(r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
		outActionIdx[who[i]] = 0;
	}
}
