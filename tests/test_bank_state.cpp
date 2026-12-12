#include "TestFramework.h"

#include <RLGymCPP/Framework.h>
#include <RLGymCPP/StateSetters/BankState.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

// Drill bank (docs/DRILL_BANK_CYCLE.md): loading, exact restore, mirroring, fuzz bounds, car-count mismatch, fallback, hot reload.
// Runs REAL RocketSim arenas (needs build/collision_meshes, run from the repo root).
namespace {
	using namespace RLGC;

	void InitSim() {
		static bool inited = false;
		if (inited) return;
		for (const char* path : { "build/collision_meshes", "collision_meshes", "../collision_meshes" }) {
			try { RocketSim::Init(path); inited = true; break; } catch (...) {}
		}
	}

	// Two cars (1v1): the defender (ours=1) on the ground at (100,-2000,17) heading +y, the attacker in the air at (-500,-1500,600) pitched up.
	const char* kBank1v1 =
		"B,7,3,0\nL,200.00,-1800.00,300.00,100.00,-500.00,50.00,0.100,0.200,0.300\n"
		"C,1,100.00,-2000.00,17.00,0.00,800.00,0.00,0.000,0.000,0.000,ROT,0.0000,1.0000,0.0000,-1.0000,0.0000,0.0000,0.0000,0.0000,1.0000,55.0,1,0,0,0,0\n"
		"C,0,-500.00,-1500.00,600.00,0.00,-300.00,400.00,0.500,0.000,0.000,ROT,0.0000,0.8000,0.6000,-1.0000,0.0000,0.0000,0.0000,-0.6000,0.8000,80.0,0,1,0,0,0\n";
	const char* kBank2v2 =
		"B,9,4,1\nL,0.00,-3000.00,500.00,0.00,0.00,0.00,0.000,0.000,0.000\n"
		"C,1,0.00,-3500.00,17.00,0,0,0,0,0,0,ROT,0,1,0,-1,0,0,0,0,1,10.0,1,0,0,0,0\n"
		"C,1,500.00,-3500.00,17.00,0,0,0,0,0,0,ROT,0,1,0,-1,0,0,0,0,1,20.0,1,0,0,0,0\n"
		"C,0,0.00,-2500.00,17.00,0,0,0,0,0,0,ROT,0,-1,0,1,0,0,0,0,1,30.0,1,0,0,0,0\n"
		"C,0,500.00,-2500.00,17.00,0,0,0,0,0,0,ROT,0,-1,0,1,0,0,0,0,1,40.0,1,0,0,0,0\n";

	std::string TmpFile(const char* name, const std::string& text) {
		std::string p = (std::filesystem::temp_directory_path() / name).string();
		std::ofstream(p) << text;
		return p;
	}
	Arena* Make1v1() { Arena* a = Arena::Create(GameMode::SOCCAR); a->AddCar(Team::BLUE); a->AddCar(Team::ORANGE); return a; }
	struct CountSetter : StateSetter { int n = 0; void ResetArena(Arena*) override { n++; } };
}

TEST(bank_load_filters_and_counts) {
	std::string p = TmpFile("bank_t1.txt", std::string(kBank1v1) + kBank2v2);
	auto f = BankIO::Load(p);
	CHECK_EQ((int)f.size(), 2);
	CHECK_EQ((int)f[0].cars.size(), 2); CHECK_EQ((int)f[1].cars.size(), 4);
	CHECK_EQ(f[0].game, 7); CHECK_EQ(f[0].sec, 3);
	CHECK_EQ((int)BankIO::Load(p, 4).size(), 1); // minSec 4 keeps only the 4 s frame
	CHECK_EQ((int)BankIO::Load("/nonexistent/bank.txt").size(), 0);
}

TEST(bank_apply_exact_and_mirrored) {
	InitSim();
	auto f = BankIO::Load(TmpFile("bank_t2.txt", kBank1v1));
	std::mt19937 rng(1);
	Arena* a = Make1v1();
	CHECK(BankIO::Apply(a, f[0], 0.f, false, rng));
	BallState b = a->ball->GetState();
	CHECK_NEAR(b.pos.x, 200, 0.01f); CHECK_NEAR(b.pos.y, -1800, 0.01f); CHECK_NEAR(b.vel.y, -500, 0.01f);
	CarState blue = a->_cars[0]->GetState(), orange = a->_cars[1]->GetState();
	CHECK_NEAR(blue.pos.y, -2000, 0.01f); CHECK_NEAR(blue.boost, 55, 0.01f); CHECK(blue.isOnGround);
	CHECK_NEAR(orange.pos.z, 600, 0.01f); CHECK(!orange.isOnGround); CHECK(orange.hasJumped);
	CHECK_NEAR(blue.rotMat.forward.y, 1.f, 1e-4f); // heading +y
	// mirrored: the defender becomes ORANGE and every x,y flips
	Arena* m = Make1v1();
	CHECK(BankIO::Apply(m, f[0], 0.f, true, rng));
	CarState ob = m->_cars[0]->GetState(), oo = m->_cars[1]->GetState();
	CHECK_NEAR(oo.pos.x, -100, 0.01f); CHECK_NEAR(oo.pos.y, 2000, 0.01f); CHECK_NEAR(oo.boost, 55, 0.01f); // ORANGE car = the defender
	CHECK_NEAR(oo.rotMat.forward.y, -1.f, 1e-4f);
	CHECK_NEAR(ob.pos.z, 600, 0.01f); CHECK_NEAR(m->ball->GetState().pos.x, -200, 0.01f);
	delete a; delete m;
}

TEST(bank_fuzz_bounds_and_orientation) {
	InitSim();
	auto f = BankIO::Load(TmpFile("bank_t3.txt", kBank1v1));
	std::mt19937 rng(5);
	bool moved = false;
	for (int i = 0; i < 100; i++) {
		Arena* a = Make1v1();
		CHECK(BankIO::Apply(a, f[0], 1.f, false, rng));
		CarState blue = a->_cars[0]->GetState(), orange = a->_cars[1]->GetState();
		CHECK(fabsf(blue.pos.x - 100) <= 40.01f); CHECK(fabsf(blue.pos.y + 2000) <= 40.01f);
		CHECK_NEAR(blue.pos.z, 17.f, 1e-3f);           // grounded car keeps its height
		CHECK(fabsf(orange.pos.z - 600) <= 20.01f);    // airborne car z moves
		CHECK(fabsf(blue.boost - 55) <= 4.01f);
		CHECK(fabsf(a->ball->GetState().vel.y + 500) <= 50.01f);
		for (CarState* cs : { &blue, &orange }) {
			const RotMat& r = cs->rotMat;
			CHECK_NEAR(r.forward.Length(), 1.f, 1e-3f); CHECK_NEAR(r.up.Length(), 1.f, 1e-3f);
			CHECK_NEAR(r.forward.Dot(r.up), 0.f, 1e-3f); CHECK_NEAR(r.forward.Dot(r.right), 0.f, 2e-2f);
			CHECK(r.right.Dot(r.up.Cross(r.forward)) > 0.9f); // handedness kept
		}
		if (fabsf(blue.pos.x - 100) > 1.f) moved = true;
		delete a;
	}
	CHECK(moved); // it actually fuzzes
}

TEST(bank_apply_rejects_wrong_car_count) {
	InitSim();
	auto f = BankIO::Load(TmpFile("bank_t4.txt", kBank2v2));
	std::mt19937 rng(1);
	Arena* a = Make1v1();
	CHECK(!BankIO::Apply(a, f[0], 1.f, false, rng)); // 4-car frame, 2-car arena
	delete a;
}

TEST(bank_state_fallback_and_hot_reload) {
	InitSim();
	std::string p = TmpFile("bank_t5.txt", kBank2v2); // only a 2v2 frame: a 1v1 arena must fall back
	auto* fb = new CountSetter();
	BankState s(p, fb);
	Arena* a = Make1v1();
	s.ResetArena(a);
	CHECK_EQ(fb->n, 1); CHECK_EQ(s.lastFrame, -1);
	// swap in a 1v1 frame: the store re-reads it (forced check; the mtime must differ, so bump it)
	std::ofstream(p) << kBank1v1;
	std::filesystem::last_write_time(p, std::filesystem::last_write_time(p) + std::chrono::seconds(5));
	BankStore::For(p)->Get(true);
	s.ResetArena(a);
	CHECK_EQ(fb->n, 1); CHECK_EQ(s.lastFrame, 0);
	CHECK(fabsf(fabsf(a->ball->GetState().pos.x) - 200) < 41.f); // a banked state (mirrored or not), fuzz at most 40
	// revert path: an emptied file sends every reset back to the fallback
	std::ofstream(p) << "";
	std::filesystem::last_write_time(p, std::filesystem::last_write_time(p) + std::chrono::seconds(5));
	BankStore::For(p)->Get(true);
	s.ResetArena(a);
	CHECK_EQ(fb->n, 2); CHECK_EQ(s.lastFrame, -1);
	// missing file: also the fallback
	BankState s2("/nonexistent/none.txt", new CountSetter());
	s2.ResetArena(a);
	CHECK_EQ(s2.lastFrame, -1);
	delete a;
}
