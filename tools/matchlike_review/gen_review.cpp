// Records the MatchLikeState sign-off set (docs/SMART_RANDOM_STATE.md section 7) for the review page (tools/matchlike_review/README.md).
// For every mode and family it draws states with the real setter on a real arena, then records 4 s of the engine from each state with
// NO car inputs (cars coast; the ball follows physics), 30 frames per second, in the RocketSimVisWeb frame format.
// No GPU, no checkpoint, no trainer; run from the repo root (needs build/collision_meshes).
#include <RLGymCPP/Framework.h>
#include <RLGymCPP/CommonValues.h>
#include <RLGymCPP/StateSetters/MatchLikeState.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using namespace RocketSim;
using namespace RLGC;
using ML = MatchLikeState;
using json = nlohmann::json;

static float R1(float v) { return roundf(v * 10.f) / 10.f; }
static json V(const Vec& v) { return json::array({ R1(v.x), R1(v.y), R1(v.z) }); }
static json V3(const Vec& v) { return json::array({ roundf(v.x * 1000.f) / 1000.f, roundf(v.y * 1000.f) / 1000.f, roundf(v.z * 1000.f) / 1000.f }); }

static json Frame(Arena* a) {
	json f;
	BallState b = a->ball->GetState();
	f["ball_phys"] = { {"pos", V(b.pos)}, {"vel", V(b.vel)}, {"ang_vel", V3(b.angVel)} };
	json cars = json::array();
	for (Car* c : a->_cars) {
		CarState s = c->GetState();
		cars.push_back({ {"team_num", (int)c->team},
			{"phys", { {"pos", V(s.pos)}, {"vel", V(s.vel)}, {"ang_vel", V3(s.angVel)}, {"forward", V3(s.rotMat.forward)}, {"up", V3(s.rotMat.up)} }},
			{"boost_amount", R1(s.boost)}, {"on_ground", s.isOnGround}, {"is_demoed", s.isDemoed} });
	}
	f["cars"] = cars;
	json pads = json::array();
	for (BoostPad* p : a->GetBoostPads()) pads.push_back(p->GetState().isActive);
	f["boost_pad_states"] = pads;
	return f;
}

static const char* PassName(int k) {
	static const char* n[] = { "upfield receive", "cross / centre", "over-midfield lob", "backboard pass", "back pass", "wall pass" };
	return (k >= 0 && k < 6) ? n[k] : "";
}

static std::string Describe(const ML& s, int perTeam) {
	const auto& i = s.info;
	std::string d = std::string(i.attacker == Team::BLUE ? "blue" : "orange") + " attacking";
	switch (i.family) {
	case ML::F1_NEUTRAL: d += "; neutral midfield, both teams in shape"; break;
	case ML::F2_COUNTER: d += std::string("; counterattack") + (i.caught ? ", a defender caught upfield" : ", defenders recovering"); break;
	case ML::F3_DEFEND: d += std::string("; attacker has the ball in the defending third") + (i.caught ? ", a defender caught upfield" : ", defenders shadowing"); break;
	case ML::F4_OFFENCE: d += "; ball in an attacking corner / on a side wall"; break;
	case ML::F5_LOOSE: d += "; loose high ball around midfield"; break;
	case ML::F6_LOW_BOOST: d += "; defending 1st and 2nd man under 20 boost, nearest big pad up"; break;
	case ML::F7_ESCORT: d += "; escort counterattack, " + std::to_string(i.escortIds.size()) + " escort(s) clearing the lane"; break;
	case ML::F8A_PASS_RECV: d += std::string("; pass in flight: ") + PassName(i.passKind) + (i.contested ? ", a defender can contest" : ""); break;
	case ML::F8B_PASS_MAKE: d += std::string("; pass to make: ") + PassName(i.passKind) + (i.receiverOpen ? ", receiver open" : ", receiver marked"); break;
	}
	(void)perTeam;
	return d;
}

int main(int argc, char** argv) {
	std::string out = argc > 1 ? argv[1] : "tools/matchlike_review/out/review_data.json";
	const float SECONDS = argc > 2 ? (float)atof(argv[2]) : 4.f;
	bool inited = false;
	for (const char* p : { "build/collision_meshes", "collision_meshes" }) { try { RocketSim::Init(p); inited = true; break; } catch (...) {} }
	if (!inited) { fprintf(stderr, "collision meshes not found (run from the repo root)\n"); return 2; }

	// States per family: 1v1 has F1-F6 (20), 2v2/3v3 add F7, F8a, F8b (22)
	const int per1v1[] = { 3, 4, 4, 3, 3, 3, 0, 0, 0 };
	const int perTeam[] = { 2, 3, 3, 2, 2, 2, 2, 3, 3 };

	json doc;
	doc["schema"] = 1;
	doc["seconds"] = SECONDS;
	doc["fps"] = 30;
	doc["note"] = "MatchLikeState sign-off set; cars have NO inputs after the start (they coast), the ball follows engine physics";
	json states = json::array();
	for (int mode = 1; mode <= 3; mode++) {
		Arena* a = Arena::Create(GameMode::SOCCAR);
		for (int i = 0; i < mode; i++) { a->AddCar(Team::BLUE); a->AddCar(Team::ORANGE); }
		int idxInMode = 0;
		for (int fam = 0; fam < ML::FAMILY_N; fam++) {
			const int n = mode == 1 ? per1v1[fam] : perTeam[fam];
			ML s((ML::Family)fam);
			std::set<int> kindsUsed;
			for (int k = 0; k < n; k++) {
				// Pass families: one state per distinct pass kind where possible
				for (int tries = 0; tries < 200; tries++) {
					s.ResetArena(a);
					if (s.info.passKind < 0 || !kindsUsed.count(s.info.passKind)) break;
				}
				if (s.info.passKind >= 0) kindsUsed.insert(s.info.passKind);
				json st;
				st["id"] = std::to_string(mode) + "v" + std::to_string(mode) + "-" + ML::FamilyName(fam) + "-" + std::to_string(k + 1);
				st["mode"] = mode;
				st["family"] = ML::FamilyName(fam);
				st["index"] = ++idxInMode;
				st["description"] = Describe(s, mode);
				st["attacker"] = s.info.attacker == Team::BLUE ? 0 : 1;
				// Car labels (index = position in "cars"): team and role
				json labels = json::array();
				Vec bp = a->ball->GetState().pos;
				for (Car* c : a->_cars) {
					std::string role;
					if (c->id == s.info.carrierId && s.info.carrierId) role = "carrier";
					else if (c->id == s.info.passerId && s.info.passerId) role = "passer";
					else if (c->id == s.info.receiverId && s.info.receiverId) role = "receiver";
					for (uint32_t e : s.info.escortIds) if (c->id == e) role = "escort";
					float d = (c->GetState().pos - bp).Length();
					labels.push_back({ {"team", (int)c->team}, {"attacking", c->team == s.info.attacker}, {"role", role}, {"ballDist", (int)d} });
				}
				st["cars"] = labels;
				json pads = json::array();
				for (BoostPad* p : a->GetBoostPads()) pads.push_back(V(p->config.pos));
				st["boost_pad_locations"] = pads;
				json frames = json::array();
				for (Car* c : a->_cars) c->controls = {};
				const int nFrames = (int)(SECONDS * 30.f);
				for (int f = 0; f <= nFrames; f++) {
					frames.push_back(Frame(a));
					a->Step(4);
				}
				st["frames"] = frames;
				states.push_back(st);
			}
		}
		delete a;
	}
	doc["states"] = states;
	std::ofstream(out) << doc.dump();
	printf("wrote %zu states to %s\n", states.size(), out.c_str());
	return 0;
}
