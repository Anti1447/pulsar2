#include "RippleOpponent.h"
#include "ExternalSampling.h"

#include <cmath>
#include <limits>

using namespace RLGC;

namespace {
	constexpr int TICK_SKIP = 4;
	constexpr float GOAL_THRESHOLD = 5215.5f, DODGE_DEADZONE = 0.5f;
	// src/obs.py
	constexpr float NORM[32] = { 2300, 2300, 2300, 2300, 2300, 2300, 6, 6, 6, 1, 1, 1, 1, 1, 1, 1, 3, 1, 1, 1, 1, 12, 24, 150, 120, 1, 1, 1, 1, 1, 1, 1 };
	constexpr float INVERT_TEAM[32] = { -1, -1, 1, -1, -1, 1, -1, -1, 1, -1, -1, 1, -1, -1, 1, -1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
	constexpr float INVERT_SIDE[32] = { -1, 1, 1, -1, 1, 1, 1, -1, -1, -1, 1, 1, -1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
	constexpr float INVERT_REL[32] = { 1, -1, 1, 1, -1, 1, -1, 1, -1, 1, -1, 1, 1, -1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, 1, 1, 1, 1 };
	constexpr float INVERT_ACTIONS[8] = { 1, -1, 1, -1, -1, 1, 1, 1 };

	// src/act.py make_lookup_table([-1, 0, 0.5, 1], 5, 5, 16)
	std::vector<std::array<float, 8>> MakeTable() {
		const double throttle[4] = { -1, 0, 0.5, 1 }, five[5] = { -1, -0.5, 0, 0.5, 1 };
		std::vector<std::array<float, 8>> t;
		auto add = [&](double thr, double steer, double pitch, double yaw, double roll, double jump, double boost, double hb) {
			auto r = [](double v) { return (float)(std::nearbyint(v * 1000.0) / 1000.0); };
			t.push_back({ r(thr), r(steer), r(pitch), r(yaw), r(roll), r(jump), r(boost), r(hb) });
		};
		for (double thr : throttle)
			for (double steer : five)
				for (int boost = 0; boost < 2; boost++)
					for (int hb = 0; hb < 2; hb++) {
						if (boost == 1 && thr != 1) continue;
						add(thr, steer, 0, steer, 0, 0, boost, hb);
					}
		for (double pitch : five)
			for (double yaw : five)
				for (double roll : five) {
					if (pitch == 0 && roll == 0) continue; // every yaw bin is a steer bin: duplicates of the ground rows
					if (std::max({ std::abs(pitch), std::abs(yaw), std::abs(roll) }) < 1) continue;
					for (int boost = 0; boost < 2; boost++)
						add(boost, yaw, pitch, yaw, roll, 0, boost, 0);
				}
		for (int a = -1; a < 16; a++) { // -1 = the empty jump
			double pitch = 0, roll = 0;
			if (a >= 0) {
				const double angle = (-1.0 + 2.0 * a / 16.0 + 1.0) * 3.14159265358979323846;
				pitch = std::sin(angle);
				roll = std::cos(angle);
				const double m = std::max(std::abs(pitch), std::abs(roll));
				pitch /= m;
				roll /= m;
			}
			for (int boost = 0; boost < 2; boost++)
				add(boost, 0, pitch, 0, roll, 1, boost, 1);
		}
		return t;
	}

	inline void Put(float* at, const Vec& v) { at[0] = v.x; at[1] = v.y; at[2] = v.z; }
	// v @ rotation matrix: the vector in the car's frame (columns forward, right, up)
	inline void ToLocal(float* v, const RotMat& r) {
		const Vec w(v[0], v[1], v[2]);
		v[0] = w.Dot(r.forward);
		v[1] = w.Dot(r.right);
		v[2] = w.Dot(r.up);
	}
}

GGL::RippleOpponent::RippleOpponent(const std::string& modelPath, torch::Device device) : device(device), table(MakeTable()) {
	name = "Ripple";
	RG_ASSERT(table.size() == 276);
	if (modelPath.empty())
		return;
	try {
		model = torch::jit::load(modelPath, device);
		model.eval();
	} catch (const std::exception& e) {
		RG_ERR_CLOSE("RippleOpponent: cannot load " << modelPath << ": " << e.what());
	}
	hasModel = true;
	RG_LOG("RippleOpponent: model loaded from " << modelPath << " on " << device << ", " << table.size()
		<< " actions (Ripple by Rolv, CC BY-NC-SA 4.0)");
}

void GGL::RippleOpponent::BeginServe(int numPlayers) {
	for (auto& m : arenas)
		m.ready = false;
}

void GGL::RippleOpponent::Reset(ArenaMemory& m, const GameState& gs, const std::vector<int>& controlled) {
	m.ready = true;
	m.controlled = controlled;
	bool kickoff = gs.ball.pos.x == 0 && gs.ball.pos.y == 0;
	for (const Player& p : gs.players)
		kickoff = kickoff && std::abs(p.vel.x) < 10 && std::abs(p.vel.y) < 10 && std::abs(p.vel.z) < 10;
	Row8 fill = {};
	if (!kickoff)
		fill.fill(std::numeric_limits<float>::quiet_NaN());
	std::array<Row8, QUEUE> column;
	column.fill(fill);
	m.queue.assign(controlled.size(), column);
	m.current.assign(controlled.size(), Row8{});
	m.players.assign(gs.players.size(), PlayerMemory{});
	std::fill(m.padTimers, m.padTimers + PADS, 0.f);
	if (!m.predictor)
		m.predictor = std::make_unique<BallPredictor>(GameMode::SOCCAR, PRED_TICKS + 1);
}

void GGL::RippleOpponent::UpdateTimers(ArenaMemory& m, const GameState& gs) {
	const float dt = TICK_SKIP / 120.f;
	for (int b = 0; b < PADS; b++) {
		float& t = m.padTimers[b];
		const bool available = gs.boostPads[b];
		t -= dt;
		if (available)
			t = 0;
		if (!available && t <= 0)
			t = 6.f * (CommonValues::BOOST_LOCATIONS[b].z > 72) + 4.f;
		t = RS_CLAMP(t, 0.f, 10.f);
	}
	for (auto& p : m.players)
		p.demoTimer = RS_MAX(p.demoTimer - dt, 0.f);

	for (int i = 0; i < (int)gs.players.size(); i++) {
		PlayerMemory& s = m.players[i];
		const bool onGround = gs.players[i].isOnGround;
		Row8 last = {};
		for (int v = 0; v < (int)m.controlled.size(); v++)
			if (m.controlled[v] == i)
				for (int d = 0; d < 8; d++) {
					const float x = m.queue[v][QUEUE - 1][d];
					last[d] = std::isnan(x) ? 0.f : x;
				}
		const bool jumpPressed = last[5] != 0 && s.prevPrev[5] == 0;

		if (last[6] == 0 && s.boostTime == 12)
			s.boostTime = 0;
		else if (s.boostTime != 0 || last[6] != 0)
			s.boostTime = RS_MIN(s.boostTime + TICK_SKIP, 12);
		else
			s.boostTime = 0;

		if (s.prevOnGround && !s.isJumping)
			s.hasJumped = false;
		if (s.isJumping)
			s.isJumping = s.jumpTime < 3 || (last[5] != 0 && s.jumpTime < 24);
		else if (jumpPressed && s.prevOnGround) {
			s.isJumping = true;
			s.jumpTime = 0;
		}
		if (s.isJumping) {
			s.hasJumped = true;
			s.jumpTime = RS_MIN(s.jumpTime + TICK_SKIP, 24);
		} else
			s.jumpTime = 0;

		if (onGround) {
			s.hasDoubleJumped = s.hasFlipped = false;
			s.airTime = s.flipTime = 0;
			s.flipDir[0] = s.flipDir[1] = 0;
		} else {
			if (s.hasJumped && !s.isJumping)
				s.airTime = RS_MIN(s.airTime + TICK_SKIP, 150);
			else
				s.airTime = 0;
			if (s.hasJumped && jumpPressed && s.airTime < 150 && !s.hasDoubleJumped && !s.hasFlipped) {
				if (std::abs(last[2]) + std::abs(last[3]) + std::abs(last[4]) >= DODGE_DEADZONE) {
					s.flipTime = 0;
					s.hasFlipped = true;
					float x = -last[2], y = last[3] + last[4];
					if (x != 0 || y != 0) {
						const float n = std::sqrt(x * x + y * y);
						x /= n;
						y /= n;
					}
					s.flipDir[0] = x;
					s.flipDir[1] = y;
				} else
					s.hasDoubleJumped = true;
			}
		}
		if (s.hasFlipped)
			s.flipTime = RS_MIN(s.flipTime + TICK_SKIP, 120);

		// The original keeps this ramp in a BOOL array (src/obs.py), so both the rise and the decay store "non-zero": the feature
		// reads 1 from the first update on. Copied, because it is what the shipped bot feeds its net.
		s.handbrake = 1;
		s.prevOnGround = onGround;
	}
}

void GGL::RippleOpponent::Observe(int arena, const GameState& gs, const std::vector<int>& controlled, bool fresh, Obs* out) {
	if (arena >= (int)arenas.size())
		arenas.resize(arena + 1);
	ArenaMemory& m = arenas[arena];
	const int n = (int)gs.players.size();
	if (n > PLAYERS)
		RG_ERR_CLOSE("RippleOpponent: " << n << " players in one arena (at most " << PLAYERS << ")");
	if (fresh || !m.ready || m.controlled != controlled || (int)m.players.size() != n)
		Reset(m, gs, controlled);

	// Ball now and at 1..5 s; a predicted ball that has entered a goal is held there, on the original's 4-tick grid
	m.predictor->Update(gs.ball, gs.lastTickCount);
	const auto& pred = m.predictor->pred;
	int frozen = -1;
	for (int t = TICK_SKIP; t <= PRED_TICKS && frozen < 0; t += TICK_SKIP)
		if (std::abs(pred[t].pos.y) >= GOAL_THRESHOLD)
			frozen = t;
	float balls[BALLS][9];
	for (int k = 0; k < BALLS; k++) {
		const int t = k * 120;
		const BallState& b = k == 0 ? gs.ball : pred[(frozen >= 0 && t > frozen) ? frozen : t];
		Put(balls[k] + 0, b.pos);
		Put(balls[k] + 3, b.vel);
		Put(balls[k] + 6, b.angVel);
	}

	UpdateTimers(m, gs);

	const bool isKickoff = gs.ball.pos.x == 0 && gs.ball.pos.y == 0;
	float world[PLAYERS][MAIN_W] = {};
	for (int i = 0; i < n; i++) {
		const Player& p = gs.players[i];
		PlayerMemory& s = m.players[i];
		float* r = world[i];
		Put(r + 0, p.pos);
		Put(r + 3, p.vel);
		Put(r + 6, p.angVel);
		Put(r + 9, p.rotMat.forward);
		Put(r + 12, p.rotMat.up);
		r[15] = p.team == Team::ORANGE ? 1.f : -1.f;
		if (p.isDemoed && s.demoTimer <= 0)
			s.demoTimer = 3;
		r[16] = s.demoTimer;
		r[17] = p.isOnGround;
		r[18] = !p.hasJumped;
		r[19] = !p.hasFlipped && !p.hasDoubleJumped && p.airTimeSinceJump < 1.25f;
		r[20] = RS_MIN(p.boost / 100.f, 2.f);
		r[21] = (float)s.boostTime;
		r[22] = (float)s.jumpTime;
		r[23] = (float)s.airTime;
		r[24] = (float)s.flipTime;
		r[25] = s.handbrake;
		r[26] = s.flipDir[0];
		r[27] = s.flipDir[1];
		for (int v = 0; v < (int)controlled.size(); v++)
			if (controlled[v] == i)
				for (const Row8& row : m.queue[v])
					for (float x : row)
						if (std::isnan(x))
							r[28] = 1;
		r[29] = isKickoff;
	}

	for (int v = 0; v < (int)controlled.size(); v++) {
		const int self = controlled[v];
		const Player& me = gs.players[self];
		float rows[PLAYERS][MAIN_W];
		std::copy(&world[0][0], &world[0][0] + PLAYERS * MAIN_W, &rows[0][0]);
		for (int d = 0; d < MAIN_W; d++)
			std::swap(rows[0][d], rows[self][d]);
		Obs& o = out[v];
		float* mine = rows[0];
		for (int j = 1; j < PLAYERS; j++) {
			for (int d = 0; d < 6; d++)
				rows[j][d] -= mine[d];
			for (int d = 0; d < 15; d += 3)
				ToLocal(rows[j] + d, me.rotMat);
		}
		float b[BALLS][9];
		for (int k = 0; k < BALLS; k++) {
			for (int d = 0; d < 9; d++)
				b[k][d] = balls[k][d] - (d < 6 ? mine[d] : 0.f);
			for (int d = 0; d < 9; d += 3)
				ToLocal(b[k] + d, me.rotMat);
		}
		for (int p = 0; p < PADS; p++) {
			const Vec& loc = CommonValues::BOOST_LOCATIONS[p];
			o.boosts[p][0] = loc.x - mine[0];
			o.boosts[p][1] = loc.y - mine[1];
			o.boosts[p][2] = loc.z - mine[2];
			ToLocal(o.boosts[p], me.rotMat);
			o.boosts[p][3] = 0.12f + 0.88f * (loc.z > 72);
			o.boosts[p][4] = m.padTimers[p] / 10.f;
		}
		bool unknown = mine[28] != 0;
		for (int q = 0; q < QUEUE; q++)
			for (int d = 0; d < 8; d++)
				o.actions[q][d] = unknown ? 0.f : m.queue[v][q][d];

		if (me.team == Team::ORANGE) {
			for (int d = 0; d < MAIN_W; d++)
				mine[d] *= INVERT_TEAM[d];
			for (int j = 1; j < PLAYERS; j++)
				for (int d = 15; d < MAIN_W; d++)
					rows[j][d] *= INVERT_TEAM[d];
			mine[31] = 1;
		}
		if (mine[0] < 0) {
			for (int k = 0; k < BALLS; k++)
				for (int d = 0; d < 9; d++)
					b[k][d] *= INVERT_REL[d];
			for (int d = 0; d < MAIN_W; d++)
				mine[d] *= INVERT_SIDE[d];
			for (int j = 1; j < PLAYERS; j++)
				for (int d = 0; d < MAIN_W; d++)
					rows[j][d] *= INVERT_REL[d];
			for (int p = 0; p < PADS; p++)
				for (int d = 0; d < 3; d++)
					o.boosts[p][d] *= INVERT_REL[d];
			for (int q = 0; q < QUEUE; q++)
				for (int d = 0; d < 8; d++)
					o.actions[q][d] *= INVERT_ACTIONS[d];
			mine[29] *= -1;
			mine[30] = 1;
		}

		for (int d = 0; d < MAIN_W; d++)
			o.main[d] = mine[d] / NORM[d];
		for (int j = 1; j < PLAYERS; j++)
			for (int d = 0; d < OTHER_W; d++)
				o.others[j - 1][d] = rows[j][d] / NORM[d];
		for (int k = 0; k < BALLS; k++)
			for (int d = 0; d < 9; d++)
				o.ball[k][d] = b[k][d] / NORM[d];
		for (int p = 0; p < PADS; p++)
			for (int d = 0; d < 3; d++)
				o.boosts[p][d] /= NORM[d];
	}

	// As bot.py: after the timers, remember the action returned by the previous decision
	for (int v = 0; v < (int)controlled.size(); v++)
		m.players[controlled[v]].prevPrev = m.current[v];
}

GGL::RippleOpponent::Row8 GGL::RippleOpponent::Choose(int arena, int view, int actionIdx) {
	ArenaMemory& m = arenas[arena];
	auto& q = m.queue[view];
	const Row8& chosen = table[actionIdx];
	bool unknown = false;
	for (const Row8& row : q)
		for (float x : row)
			unknown = unknown || std::isnan(x);
	if (unknown)
		q.fill(chosen);
	const Row8 apply = q[QUEUE - 1];
	for (int i = QUEUE - 1; i > 0; i--)
		q[i] = q[i - 1];
	q[0] = chosen;
	m.current[view] = apply;
	return apply;
}

void GGL::RippleOpponent::Act(const std::vector<GameState>& states, const std::vector<bool>& isOld,
	const std::vector<uint8_t>& prevArenaTerminals, std::vector<int>& outActionIdx) {

	RG_NO_GRAD;
	RG_ASSERT(hasModel);
	rawActions.assign(isOld.size(), Action(0, 0, 0, 0, 0, 0, 0, 0));
	struct Slot { int arena, view, global; bool kickoff; };
	std::vector<Slot> slots;
	std::vector<Obs> obs;
	obs.reserve(isOld.size());
	int global = 0;
	for (int a = 0; a < (int)states.size(); a++) {
		const GameState& gs = states[a];
		const int n = (int)gs.players.size();
		std::vector<int> controlled;
		for (int i = 0; i < n; i++)
			if (isOld[global + i])
				controlled.push_back(i);
		if (!controlled.empty()) {
			const bool fresh = a < (int)prevArenaTerminals.size() && prevArenaTerminals[a] != 0;
			const size_t base = obs.size();
			obs.resize(base + controlled.size());
			Observe(a, gs, controlled, fresh, obs.data() + base);
			const bool kickoff = gs.ball.pos.x == 0 && gs.ball.pos.y == 0;
			for (int v = 0; v < (int)controlled.size(); v++)
				slots.push_back({ a, v, global + controlled[v], kickoff });
		}
		global += n;
	}
	if (slots.empty())
		return;

	const int64_t b = (int64_t)slots.size();
	std::vector<float> main, others, ball, actions, boosts;
	for (const Obs& o : obs) {
		main.insert(main.end(), o.main, o.main + MAIN_W);
		others.insert(others.end(), &o.others[0][0], &o.others[0][0] + (PLAYERS - 1) * OTHER_W);
		ball.insert(ball.end(), &o.ball[0][0], &o.ball[0][0] + BALLS * 9);
		actions.insert(actions.end(), &o.actions[0][0], &o.actions[0][0] + QUEUE * 8);
		boosts.insert(boosts.end(), &o.boosts[0][0], &o.boosts[0][0] + PADS * 5);
	}
	torch::Tensor picks, sampled;
	try {
		std::vector<torch::jit::IValue> in = {
			torch::from_blob(main.data(), { b, MAIN_W }, torch::kFloat32).to(device),
			torch::from_blob(others.data(), { b, PLAYERS - 1, OTHER_W }, torch::kFloat32).to(device),
			torch::from_blob(ball.data(), { b, BALLS, 9 }, torch::kFloat32).to(device),
			torch::from_blob(actions.data(), { b, QUEUE, 8 }, torch::kFloat32).to(device),
			torch::from_blob(boosts.data(), { b, PADS, 5 }, torch::kFloat32).to(device) };
		torch::Tensor logits = model.forward(in).toTensor();
		picks = PickFromLogits(logits, temperature).cpu();
		if (temperature <= 0.f)
			for (const Slot& s : slots)
				if (s.kickoff) {
					sampled = PickFromLogits(logits, 1.f).cpu();
					break;
				}
	} catch (const std::exception& e) {
		RG_ERR_CLOSE("RippleOpponent::Act: forward failed (batch " << b << ", device " << device << "): " << e.what());
	}
	for (int64_t i = 0; i < b; i++) {
		const Slot& s = slots[i];
		const torch::Tensor& from = (s.kickoff && sampled.defined()) ? sampled : picks;
		const Row8 row = Choose(s.arena, s.view, (int)from[i].item<int64_t>());
		rawActions[s.global] = Action(row[0], row[1], row[2], row[3], row[4], row[5], row[6], row[7]);
		outActionIdx[s.global] = 0; // unused: the raw action drives the car
	}
}
