// Offline check (2026-12-06, user-requested): which real wavedashes does the 30 Hz decision-step sampler (tickSkip 4) miss?
// Drives a real RocketSim v3 car on the ground at speed v0: jump (held h ticks), release, then a dodge pressed at grid tick p (multiple of 4,
// exactly as the bot's actions are applied). Ground truth = every tick; the 30 Hz rule = WavedashReward::Condition on the state after each
// 4-tick step (cur on ground, previous sample flipping and airborne). Reports, by ticks from the dodge press to landing (T): how many
// dodges the sampler sees, and the speed the dash adds. Run from the repo root (needs build/collision_meshes).
#include <RLGymCPP/Framework.h>
#include <cstdio>
#include <cmath>
#include <vector>
#include <map>
using namespace RocketSim;
struct T { bool g, f; float sp; };
static bool inited = false;
static std::vector<T> Run(float v0, int hold, int press, float pitch, float yaw, int total = 400) {
	if (!inited) { for (const char* p : { "build/collision_meshes", "collision_meshes" }) { try { RocketSim::Init(p); inited = true; break; } catch (...) {} } }
	Arena* a = Arena::Create(GameMode::SOCCAR);
	Car* c = a->AddCar(Team::BLUE);
	CarState s = c->GetState(); s.pos = Vec(0, -3000, 17); s.vel = Vec(v0, 0, 0); s.angVel = Vec(0, 0, 0); c->SetState(s);
	std::vector<T> out;
	for (int t = 0; t < total; t++) {
		CarControls k = {}; k.throttle = 1;
		if (t < hold) k.jump = true;
		if (t == press) { k.jump = true; k.pitch = pitch; k.yaw = yaw; }
		c->controls = k; a->Step(1);
		CarState cs = c->GetState();
		out.push_back({ cs.isOnGround, cs.isFlipping, Vec(cs.vel.x, cs.vel.y, 0).Length() });
	}
	delete a; return out;
}
int main() {
	struct B { int n = 0, seen = 0; double gain = 0, gainSeen = 0; };
	std::map<int, B> by;
	int total = 0, seen = 0;
	for (float v0 : { 300.f, 800.f, 1300.f })
	for (int hold : { 1, 2, 3, 5, 8, 12 })
	for (auto dir : { std::make_pair(-1.f, 0.f), std::make_pair(-1.f, 1.f), std::make_pair(-1.f, -1.f) })
	for (int press = 4; press < 120; press += 4) {
		if (press <= hold) continue;
		auto r = Run(v0, hold, press, dir.first, dir.second);
		int air = -1; for (int t = 1; t < (int)r.size(); t++) if (!r[t].g) { air = t; break; }
		if (air < 0 || press <= air) continue;
		if (r[press].g) continue; // already landed before the press: no dodge happened
		int L = -1; for (int t = press + 1; t < (int)r.size(); t++) if (r[t].g) { L = t; break; }
		if (L < 0 || !r[press + 1].f) continue; // no dodge took
		if (!r[L - 1].f) continue; // the flip ended before the landing: not a wavedash at any rate
		// ground truth: dodge landing; 30 Hz rule on samples after ticks 3, 7, 11, ...
		bool seen30 = false;
		for (int t = 7; t < (int)r.size(); t += 4) { const T& cur = r[t]; const T& prv = r[t - 4]; if (cur.g && prv.f && !prv.g && t >= press) { seen30 = true; break; } if (cur.g && t > L) break; }
		int dt = L - press; int Tt = dt <= 3 ? dt : dt <= 8 ? 4 : dt <= 16 ? 9 : dt <= 40 ? 17 : 41;
		float gain = r[L].sp - r[press - 1].sp;
		B& b = by[Tt]; b.n++; b.gain += gain; if (seen30) { b.seen++; b.gainSeen += gain; }
		total++; seen += seen30;
	}
	printf("bucket = ticks from dodge press to landing (1-3 exact, 4 = 4-8, 9 = 9-16, 17 = 17-40, 41 = 41+) | dodges | seen by 30 Hz | mean speed gain uu/s (all | seen)\n");
	for (auto& kv : by) printf("bucket %d%s | %d | %d (%.0f%%) | %.0f | %.0f\n", kv.first, "", kv.second.n, kv.second.seen, 100.0 * kv.second.seen / kv.second.n, kv.second.gain / kv.second.n, kv.second.seen ? kv.second.gainSeen / kv.second.seen : 0.0);
	printf("total dodges %d seen %d (%.0f%%)\n", total, seen, 100.0 * seen / std::max(total, 1));
}
