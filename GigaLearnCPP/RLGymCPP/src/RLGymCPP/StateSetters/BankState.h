#pragma once
#include "StateSetter.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace RLGC {
	// DRILL BANK (2026-12-12, docs/DRILL_BANK_CYCLE.md). A STATIC bank of full game states, mined offline from conceded goals (the state
	// 2/3/4 s before the goal; tools/concede_study/concede.cpp writes it, bank_replay.cpp validates it, bank_build.py filters it). A reset
	// picks one banked state, FUZZES it a little (the FuzzedKickoffState idea: a given state never repeats exactly) and, half the time,
	// mirrors it so the other team is the one defending.
	//
	// NOT adaptive and NOT live-fed: the trainer never writes the bank and never reads its own results into it (the proposer that did so cost
	// the 9uz761ua run 10x). The bank file is swapped BY HAND between cycles; it is re-read when its modification time changes (checked at
	// most every 30 s), so a swap needs no restart. Revert = delete or empty the file (every reset then goes to `fallback`) or set the slice
	// weight to 0 in ExampleMain.
	//
	// Frame convention in the file: WE (`ours` = 1) defend -y, i.e. the BLUE goal; x,y of every vector are in that frame.

	struct BankCar { int ours = 0; float v[9] = {}; float rot[9] = {}; float boost = 0; int onGround = 1, hasJumped = 0, hasDoubleJumped = 0, hasFlipped = 0, demoed = 0; };
	struct BankFrame { int game = 0, sec = 0; float ball[9] = {}; std::vector<BankCar> cars; };

	namespace BankIO {
		inline std::vector<std::string> Split(const std::string& s) {
			std::vector<std::string> out; std::string t; std::istringstream is(s);
			while (std::getline(is, t, ',')) out.push_back(t);
			return out;
		}

		// File format (text): "B,<game>,<sec before goal>,<ours team>" then "L,<ball pos3 vel3 angvel3>" then one "C,..." line per car:
		// C,ours,pos3,vel3,angvel3,ROT,forward3,right3,up3,boost,onGround,hasJumped,hasDoubleJumped,hasFlipped,demoed
		// Keeps frames with an equal number of cars on both sides and at least minSec seconds of rewind.
		inline std::vector<BankFrame> Load(const std::string& path, int minSec = 0) {
			std::vector<BankFrame> out;
			std::ifstream in(path); std::string line; BankFrame cur; bool open = false;
			auto flush = [&]() {
				if (open && cur.cars.size() >= 2 && cur.cars.size() % 2 == 0 && cur.sec >= minSec) {
					int ours = 0; for (auto& c : cur.cars) ours += c.ours;
					if (ours * 2 == (int)cur.cars.size()) out.push_back(cur);
				}
				cur = BankFrame(); open = false;
			};
			while (std::getline(in, line)) {
				auto t = Split(line);
				if (t.empty()) continue;
				if (t[0] == "B" && t.size() >= 3) { flush(); cur.game = std::atoi(t[1].c_str()); cur.sec = std::atoi(t[2].c_str()); open = true; }
				else if (t[0] == "L" && t.size() >= 10) for (int i = 0; i < 9; i++) cur.ball[i] = (float)std::atof(t[1 + i].c_str());
				else if (t[0] == "C" && t.size() >= 27) {
					BankCar c; c.ours = std::atoi(t[1].c_str());
					for (int i = 0; i < 9; i++) c.v[i] = (float)std::atof(t[2 + i].c_str());
					for (int i = 0; i < 9; i++) c.rot[i] = (float)std::atof(t[12 + i].c_str()); // t[11] == "ROT"
					c.boost = (float)std::atof(t[21].c_str());
					c.onGround = std::atoi(t[22].c_str()); c.hasJumped = std::atoi(t[23].c_str()); c.hasDoubleJumped = std::atoi(t[24].c_str());
					c.hasFlipped = std::atoi(t[25].c_str()); c.demoed = std::atoi(t[26].c_str());
					cur.cars.push_back(c);
				}
			}
			flush();
			return out;
		}

		inline Vec Normalized(Vec v) { float l = v.Length(); return l > 1e-6f ? v / l : Vec(1, 0, 0); }

		// Puts `fr` into `arena`. scale = fuzz multiplier (0 = exact). Fuzz at scale 1, every value uniform +-: ball and car x,y 40 uu, z 20 uu
		// (ball and AIRBORNE cars only: a grounded car keeps its height), velocity 50 uu/s, angular velocity 0.2 rad/s, orientation noise 0.03 on
		// the basis vectors (about 1.7 deg; grounded cars only yaw), boost 4. mirror = the defenders become the ORANGE team (x,y of every vector
		// negated, a proper 180 deg turn about the vertical axis). Returns false (arena untouched) when the car counts do not match.
		inline bool Apply(Arena* arena, const BankFrame& fr, float scale, bool mirror, std::mt19937& rng) {
			if (arena->_cars.size() != fr.cars.size()) return false;
			int blueNeeded = 0, orangeNeeded = 0;
			for (Car* c : arena->_cars) (c->team == Team::BLUE ? blueNeeded : orangeNeeded)++;
			int ours = 0; for (auto& c : fr.cars) ours += c.ours;
			if (blueNeeded != ours || orangeNeeded != (int)fr.cars.size() - ours) return false;

			const float m = mirror ? -1.f : 1.f;
			auto U = [&](float a) { return scale > 0 ? std::uniform_real_distribution<float>(-a * scale, a * scale)(rng) : 0.f; };
			arena->ResetToRandomKickoff(); // boost pads and everything
			BallState bs = {};
			bs.pos = Vec(m * fr.ball[0] + U(40), m * fr.ball[1] + U(40), fr.ball[2] + U(20));
			bs.vel = Vec(m * fr.ball[3] + U(50), m * fr.ball[4] + U(50), fr.ball[5] + U(50));
			bs.angVel = Vec(m * fr.ball[6] + U(.2f), m * fr.ball[7] + U(.2f), fr.ball[8] + U(.2f));
			bs.pos.x = RS_CLAMP(bs.pos.x, -3900.f, 3900.f); bs.pos.y = RS_CLAMP(bs.pos.y, -5000.f, 5000.f); bs.pos.z = std::max(bs.pos.z, 93.f);
			arena->ball->SetState(bs);

			// Defenders ("ours" in the file) are BLUE unless mirrored, then ORANGE.
			const Team defTeam = mirror ? Team::ORANGE : Team::BLUE;
			std::vector<const BankCar*> def, atk;
			for (const BankCar& c : fr.cars) (c.ours ? def : atk).push_back(&c);
			size_t di = 0, ai = 0;
			for (Car* car : arena->_cars) {
				const BankCar* c = car->team == defTeam ? def[di++] : atk[ai++];
				CarState cs = {};
				const bool air = !c->onGround;
				cs.pos = Vec(m * c->v[0] + U(40), m * c->v[1] + U(40), c->v[2] + (air ? U(20) : 0.f));
				cs.pos = ClampToCorners(cs.pos);
				cs.vel = Vec(m * c->v[3] + U(50), m * c->v[4] + U(50), c->v[5] + (air ? U(50) : 0.f));
				cs.angVel = Vec(m * c->v[6] + U(.2f), m * c->v[7] + U(.2f), c->v[8] + U(.2f));
				Vec f(m * c->rot[0], m * c->rot[1], c->rot[2]), r(m * c->rot[3], m * c->rot[4], c->rot[5]), u(m * c->rot[6], m * c->rot[7], c->rot[8]);
				f = f + Vec(U(.03f), U(.03f), air ? U(.03f) : 0.f);
				if (air) u = u + Vec(U(.03f), U(.03f), U(.03f));
				f = Normalized(f);
				u = Normalized(u - f * u.Dot(f));
				Vec r2 = u.Cross(f); if (r2.Dot(r) < 0) r2 = r2 * -1.f; // keep the original handedness
				cs.rotMat = RotMat(f, r2, u);
				cs.boost = RS_CLAMP(c->boost + U(4), 0.f, 100.f);
				cs.isOnGround = c->onGround; cs.hasJumped = c->hasJumped; cs.hasDoubleJumped = c->hasDoubleJumped; cs.hasFlipped = c->hasFlipped;
				cs.isDemoed = c->demoed;
				car->SetState(cs);
			}
			return true;
		}
	}

	// One loaded bank per path, shared by every arena's BankState (the file is read once, not once per arena).
	class BankStore {
	public:
		struct Bank { std::vector<BankFrame> frames; std::map<size_t, std::vector<int>> byCars; };

		static std::shared_ptr<BankStore> For(const std::string& path) {
			static std::mutex mu; static std::map<std::string, std::shared_ptr<BankStore>> reg;
			std::lock_guard<std::mutex> lk(mu);
			auto& p = reg[path];
			if (!p) p = std::shared_ptr<BankStore>(new BankStore(path));
			return p;
		}

		// The current bank; re-reads the file when its modification time changed (at most one check per `checkEverySec`, one thread loads).
		std::shared_ptr<const Bank> Get(bool forceCheck = false) {
			const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
			if (forceCheck || now - lastCheck.load() >= checkEverySec) {
				std::unique_lock<std::mutex> lk(mu, std::try_to_lock);
				if (lk.owns_lock()) {
					lastCheck = now;
					std::error_code ec;
					auto t = std::filesystem::last_write_time(path, ec);
					const int64_t stamp = ec ? -1 : (int64_t)t.time_since_epoch().count();
					if (stamp != lastStamp || !bank) {
						lastStamp = stamp;
						auto nb = std::make_shared<Bank>();
						if (!ec) nb->frames = BankIO::Load(path);
						for (int i = 0; i < (int)nb->frames.size(); i++) nb->byCars[nb->frames[i].cars.size()].push_back(i);
						std::atomic_store(&bank, std::shared_ptr<const Bank>(nb));
					}
				}
			}
			auto b = std::atomic_load(&bank);
			if (!b) { std::lock_guard<std::mutex> lk(mu); if (!bank) std::atomic_store(&bank, std::shared_ptr<const Bank>(std::make_shared<Bank>())); b = std::atomic_load(&bank); }
			return b;
		}

		int64_t checkEverySec = 30;
	private:
		explicit BankStore(std::string p) : path(std::move(p)) {}
		std::string path;
		std::mutex mu;
		std::atomic<int64_t> lastCheck{ -1000000 };
		int64_t lastStamp = -2;
		std::shared_ptr<const Bank> bank;
	};

	class BankState : public StateSetter {
	public:
		// fallback is owned. scale = fuzz multiplier (1 was validated offline by tools/concede_study/bank_replay.cpp).
		BankState(const std::string& path, StateSetter* fallback, float fuzzScale = 1.f)
			: store(BankStore::For(path)), fallback(fallback), fuzzScale(fuzzScale) {}
		~BankState() { delete fallback; }

		int lastFrame = -1; // index of the banked state used at the last reset, -1 = fallback (telemetry/tests)

		void ResetArena(Arena* arena) override {
			static thread_local std::mt19937 rng((uint32_t)std::chrono::steady_clock::now().time_since_epoch().count()
				^ (uint32_t)std::hash<std::thread::id>()(std::this_thread::get_id()));
			auto bank = store->Get();
			auto it = bank->byCars.find(arena->_cars.size());
			if (it != bank->byCars.end() && !it->second.empty()) {
				const int idx = it->second[std::uniform_int_distribution<size_t>(0, it->second.size() - 1)(rng)];
				const bool mirror = (rng() & 1) != 0;
				if (BankIO::Apply(arena, bank->frames[idx], fuzzScale, mirror, rng)) { lastFrame = idx; return; }
			}
			lastFrame = -1;
			fallback->ResetArena(arena);
		}
	private:
		std::shared_ptr<BankStore> store;
		StateSetter* fallback;
		float fuzzScale;
	};
}
