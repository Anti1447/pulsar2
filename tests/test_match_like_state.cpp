#include "TestFramework.h"

#include <RLGymCPP/Framework.h>
#include <RLGymCPP/CommonValues.h>
#include <RLGymCPP/StateSetters/MatchLikeState.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

// MatchLikeState (docs/SMART_RANDOM_STATE.md section 7): validity in 1v1 / 2v2 / 3v3 for every family, colour symmetry, roles, kinematics,
// pads, F7 escorts, F8a/F8b pass geometry, the 1v1 fallback, and free goals with idle cars. Real arenas: run from the repo root (needs
// build/collision_meshes). Pass timing is checked against the setter's own gravity-only ballistic stand-in, not the engine (drag, spin).

namespace {
	using namespace RocketSim;
	using namespace RLGC;
	using ML = MatchLikeState;

	void InitOnce() {
		static bool inited = false;
		if (inited) return;
		for (const char* p : { "build/collision_meshes", "collision_meshes", "../collision_meshes" }) { try { RocketSim::Init(p); inited = true; break; } catch (...) {} }
	}

	Arena* MakeArena(int perTeam) {
		InitOnce();
		Arena* a = Arena::Create(GameMode::SOCCAR);
		for (int i = 0; i < perTeam; i++) { a->AddCar(Team::BLUE); a->AddCar(Team::ORANGE); }
		return a;
	}

	bool InPitch(const Vec& p, float radius, float zMin) {
		using namespace CommonValues;
		return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)
			&& fabsf(p.x) <= SIDE_WALL_X - radius && fabsf(p.y) <= BACK_WALL_Y - radius
			&& fabsf(p.x) + fabsf(p.y) <= 8064.f - radius
			&& p.z >= zMin && p.z <= CEILING_Z - radius;
	}

	Vec Flat(Vec v) { v.z = 0; return v; }
	// Attack frame: the attacking team attacks +y
	float CanonY(const ML& s, float y) { return s.info.attacker == Team::BLUE ? y : -y; }
	Car* ById(Arena* a, uint32_t id) { for (Car* c : a->_cars) if (c->id == id) return c; return nullptr; }

	const int FAMS[] = { ML::F1_NEUTRAL, ML::F2_COUNTER, ML::F3_DEFEND, ML::F4_OFFENCE, ML::F5_LOOSE, ML::F6_LOW_BOOST, ML::F7_ESCORT, ML::F8A_PASS_RECV, ML::F8B_PASS_MAKE };
}

TEST(MatchLike_states_are_valid_for_every_family_and_mode) {
	for (int fam : FAMS) for (int perTeam = 1; perTeam <= 3; perTeam++) {
		Arena* a = MakeArena(perTeam);
		ML s((ML::Family)fam);
		const int N = 1500;
		int hard = 0, overlapCars = 0, overlapBall = 0, fallbacks = 0, carryClose = 0;
		for (int n = 0; n < N; n++) {
			s.ResetArena(a);
			BallState b = a->ball->GetState();
			hard += !InPitch(b.pos, CommonValues::BALL_RADIUS - 1.f, CommonValues::BALL_RADIUS - 1.f) || !(b.vel.Length() <= CommonValues::BALL_MAX_SPEED);
			std::vector<CarState> cs; std::vector<uint32_t> ids;
			for (Car* c : a->_cars) { cs.push_back(c->GetState()); ids.push_back(c->id); }
			bool oc = false, ob = false;
			for (size_t i = 0; i < cs.size(); i++) {
				hard += !InPitch(cs[i].pos, 40.f, 16.f) || !(cs[i].boost >= 0.f && cs[i].boost <= 100.f) || !(cs[i].vel.Length() <= 2400.f);
				float db = (Flat(cs[i].pos) - Flat(b.pos)).Length();
				bool carrier = ids[i] == s.info.carrierId && s.info.carrierId != 0;
				ob |= db < (carrier ? 195.f : 245.f) && fabsf(cs[i].pos.z - b.pos.z) < 300.f;
				if (carrier) carryClose += db <= 400.f;
				for (size_t j = i + 1; j < cs.size(); j++) oc |= (Flat(cs[i].pos) - Flat(cs[j].pos)).Length() < 295.f && fabsf(cs[i].pos.z - cs[j].pos.z) < 200.f;
			}
			overlapCars += oc; overlapBall += ob; fallbacks += s.info.placementFallbacks > 0;
		}
		printf("  [match-like %s] %dv%d  hard %d  car-overlap %d  ball-overlap %d  fallback resets %.3f\n", ML::FamilyName(fam), perTeam, perTeam,
			hard, overlapCars, overlapBall, (double)fallbacks / N);
		CHECK_EQ(hard, 0);
		CHECK((double)overlapCars / N <= 0.01);
		CHECK((double)overlapBall / N <= 0.01);
		CHECK((double)fallbacks / N <= 0.10);
		delete a;
	}
}

TEST(MatchLike_does_not_favour_a_colour) {
	for (int fam : FAMS) {
		Arena* a = MakeArena(2);
		ML s((ML::Family)fam);
		const int N = 4000;
		int blueAtt = 0; double meanCanonBallY = 0, meanWorldBallY = 0;
		for (int n = 0; n < N; n++) {
			s.ResetArena(a);
			blueAtt += s.info.attacker == Team::BLUE;
			float y = a->ball->GetState().pos.y;
			meanCanonBallY += CanonY(s, y); meanWorldBallY += y;
		}
		double share = (double)blueAtt / N;
		meanCanonBallY /= N; meanWorldBallY /= N;
		printf("  [match-like %s] blue attacking %.3f  mean ball y: attack frame %.0f, world %.0f\n", ML::FamilyName(fam), share, meanCanonBallY, meanWorldBallY);
		CHECK(fabs(share - 0.5) <= 0.03);
		CHECK(fabs(meanWorldBallY) <= 150.0); // the world frame shows no side preference
		delete a;
	}
}

TEST(MatchLike_roles_and_caught_defenders) {
	{ // F1 in shape: each team's nearest car is 400..1200 uu from the ball (horizontal), and in 3v3 one car per team is near its own goal
		Arena* a = MakeArena(3);
		ML s(ML::F1_NEUTRAL);
		const int N = 1500; int firstOk = 0, lastBackOk = 0;
		for (int n = 0; n < N; n++) {
			s.ResetArena(a);
			Vec bp = a->ball->GetState().pos;
			for (int t = 0; t < 2; t++) {
				float best = 1e9f; bool back = false;
				for (Car* c : a->_cars) if ((int)c->team == t) {
					Vec p = c->GetState().pos;
					best = std::min(best, (Flat(p) - Flat(bp)).Length());
					float ownGoalY = t == 0 ? -5120.f : 5120.f;
					back |= fabsf(p.y - ownGoalY) <= 1000.f;
				}
				firstOk += best >= 395.f && best <= 1300.f;
				lastBackOk += back;
			}
		}
		printf("  [match-like F1] 1st man in range %.3f  3rd man at the back %.3f\n", firstOk / (2.0 * N), lastBackOk / (2.0 * N));
		CHECK(firstOk >= (int)(0.95 * 2 * N));
		CHECK(lastBackOk >= (int)(0.95 * 2 * N));
		delete a;
	}
	for (int fam : { (int)ML::F2_COUNTER, (int)ML::F3_DEFEND }) { // caught: a defender upfield of the ball (attack frame)
		Arena* a = MakeArena(2);
		ML s((ML::Family)fam);
		const int N = 2000; int caught = 0, caughtOk = 0;
		for (int n = 0; n < N; n++) {
			s.ResetArena(a);
			if (!s.info.caught) continue;
			caught++;
			float by = CanonY(s, a->ball->GetState().pos.y);
			bool up = false;
			for (Car* c : a->_cars) if (c->team != s.info.attacker) up |= CanonY(s, c->GetState().pos.y) < by - 400.f;
			caughtOk += up;
		}
		printf("  [match-like %s] caught share %.3f, caught defender upfield %.3f\n", ML::FamilyName(fam), (double)caught / N, (double)caughtOk / std::max(caught, 1));
		CHECK(caughtOk >= (int)(0.97 * caught));
		CHECK(fabs((double)caught / N - (fam == ML::F2_COUNTER ? 0.5 : 0.3)) <= 0.05);
		delete a;
	}
}

TEST(MatchLike_kinematics_and_air_flags) {
	Arena* a = MakeArena(3);
	int grounded = 0, alongHeading = 0, air = 0, airFlags = 0;
	for (int fam : FAMS) {
		ML s((ML::Family)fam);
		for (int n = 0; n < 600; n++) {
			s.ResetArena(a);
			for (Car* c : a->_cars) {
				CarState cs = c->GetState();
				if (cs.isOnGround) {
					grounded++;
					float sp = cs.vel.Length();
					Vec fwd = cs.rotMat.forward;
					alongHeading += sp < 1.f || (cs.vel.Dot(fwd) >= 0.98f * sp) || (cs.vel.Dot(fwd) <= -0.98f * sp); // F3 shadow backs up
				} else {
					air++;
					airFlags += cs.hasJumped;
				}
			}
		}
	}
	printf("  [match-like] grounded %d (along heading %.3f)  airborne %d (share %.3f, hasJumped %.3f)\n", grounded, (double)alongHeading / grounded,
		air, (double)air / (air + grounded), (double)airFlags / std::max(air, 1));
	CHECK(alongHeading >= (int)(0.99 * grounded));
	CHECK(airFlags == air);
	CHECK((double)air / (air + grounded) > 0.04 && (double)air / (air + grounded) < 0.15);
	delete a;
}

TEST(MatchLike_pads_partly_down) {
	Arena* a = MakeArena(1);
	ML s(ML::F1_NEUTRAL);
	int bigDown = 0, big = 0, smallDown = 0, small = 0; double maxBigCd = 0, maxSmallCd = 0, sumBigCd = 0;
	for (int n = 0; n < 2000; n++) {
		s.ResetArena(a);
		for (BoostPad* p : a->GetBoostPads()) {
			BoostPadState ps = p->GetState();
			if (p->config.isBig) { big++; if (!ps.isActive) { bigDown++; sumBigCd += ps.cooldown; maxBigCd = std::max(maxBigCd, (double)ps.cooldown); } }
			else { small++; if (!ps.isActive) { smallDown++; maxSmallCd = std::max(maxSmallCd, (double)ps.cooldown); } }
		}
	}
	printf("  [match-like pads] big down %.3f (max cd %.1f, mean %.1f)  small down %.3f (max cd %.1f)\n", (double)bigDown / big, maxBigCd,
		sumBigCd / std::max(bigDown, 1), (double)smallDown / small, maxSmallCd);
	CHECK(fabs((double)bigDown / big - 0.25) <= 0.02);
	CHECK(fabs((double)smallDown / small - 0.20) <= 0.015);
	CHECK(maxBigCd <= 10.01 && maxSmallCd <= 4.01);
	CHECK(sumBigCd / std::max(bigDown, 1) > 3.5 && sumBigCd / std::max(bigDown, 1) < 6.5); // spread over 0..10
	delete a;
}

TEST(MatchLike_F6_low_boost_and_pad_up) {
	Arena* a = MakeArena(2);
	ML s(ML::F6_LOW_BOOST);
	int ok = 0, padOk = 0; const int N = 1000;
	for (int n = 0; n < N; n++) {
		s.ResetArena(a);
		int low = 0;
		bool allPadsUp = true;
		for (Car* c : a->_cars) if (c->team != s.info.attacker) {
			CarState cs = c->GetState();
			low += cs.boost <= 20.f;
			BoostPad* best = nullptr; float bd = 1e9f;
			for (BoostPad* p : a->GetBoostPads()) if (p->config.isBig) { float d = (p->config.pos - cs.pos).Length(); if (d < bd) { bd = d; best = p; } }
			allPadsUp &= best && best->GetState().isActive;
		}
		ok += low == 2; padOk += allPadsUp;
	}
	printf("  [match-like F6] both defenders low %.3f  nearest big pad up %.3f\n", (double)ok / N, (double)padOk / N);
	CHECK(ok == N);
	CHECK(padOk == N);
	delete a;
}

TEST(MatchLike_F7_escorts_on_the_lane) {
	for (int perTeam = 2; perTeam <= 3; perTeam++) {
		Arena* a = MakeArena(perTeam);
		ML s(ML::F7_ESCORT);
		const int N = 1500; int escorts = 0, ahead = 0, onLane = 0, twoEsc = 0, possession = 0;
		for (int n = 0; n < N; n++) {
			s.ResetArena(a);
			Car* carrier = ById(a, s.info.carrierId); Car* tgt = ById(a, s.info.targetDefId);
			if (!carrier || !tgt) continue;
			Vec c = Flat(carrier->GetState().pos), t = Flat(tgt->GetState().pos), bp = Flat(a->ball->GetState().pos);
			possession += (bp - c).Length() <= 400.f;
			Vec lane = t - c; float L = lane.Length(); Vec d = lane / std::max(L, 1.f);
			twoEsc += s.info.escortIds.size() == 2;
			for (uint32_t id : s.info.escortIds) {
				Vec e = Flat(ById(a, id)->GetState().pos) - c;
				float along = e.Dot(d), off = fabsf(e.x * d.y - e.y * d.x);
				escorts++; ahead += along >= 300.f; onLane += off <= 650.f;
			}
		}
		printf("  [match-like F7] %dv%d escorts %d  ahead %.3f  on lane %.3f  two escorts %.3f  ball at the carrier %.3f\n", perTeam, perTeam, escorts,
			(double)ahead / escorts, (double)onLane / escorts, (double)twoEsc / N, (double)possession / N);
		CHECK(ahead >= (int)(0.95 * escorts));
		CHECK(onLane >= (int)(0.95 * escorts));
		CHECK(possession >= (int)(0.98 * N));
		if (perTeam == 2) CHECK_EQ(twoEsc, 0);
		else CHECK(fabs((double)twoEsc / N - 0.5) <= 0.05);
		delete a;
	}
}

TEST(MatchLike_F8a_passes_are_reachable) {
	for (int perTeam = 2; perTeam <= 3; perTeam++) {
		Arena* a = MakeArena(perTeam);
		ML s(ML::F8A_PASS_RECV);
		const int N = 3000; int timeOk = 0, reachOk = 0, defCloser = 0, kinds[ML::PASS_N] = {}, contested = 0;
		for (int n = 0; n < N; n++) {
			s.ResetArena(a);
			kinds[s.info.passKind]++;
			contested += s.info.contested;
			const bool lob = s.info.passKind == ML::PASS_LOB;
			timeOk += s.info.passTime >= 0.7f && s.info.passTime <= (lob ? 3.0f : 2.0f);
			Vec R = Flat(s.info.receptionPoint);
			float dRecv = (Flat(ById(a, s.info.receiverId)->GetState().pos) - R).Length();
			reachOk += (dRecv - 150.f) / 2300.f <= s.info.passTime + 0.3f;
			float dDef = 1e9f;
			for (Car* c : a->_cars) if (c->team != s.info.attacker) dDef = std::min(dDef, (Flat(c->GetState().pos) - R).Length());
			defCloser += dDef < dRecv;
		}
		printf("  [match-like F8a] %dv%d time ok %.3f  receiver can arrive %.3f  a defender closer %.3f  contested %.3f  kinds", perTeam, perTeam,
			(double)timeOk / N, (double)reachOk / N, (double)defCloser / N, (double)contested / N);
		for (int k = 0; k < ML::PASS_N; k++) printf(" %.2f", (double)kinds[k] / N);
		printf("\n");
		CHECK(timeOk >= (int)(0.99 * N));
		CHECK(reachOk >= (int)(0.98 * N));
		CHECK((double)defCloser / N <= 0.40);
		CHECK(fabs((double)kinds[ML::PASS_UPFIELD] / N - 0.25) <= 0.04 && fabs((double)kinds[ML::PASS_CROSS] / N - 0.25) <= 0.04);
		delete a;
	}
}

TEST(MatchLike_F8a_ballistic_path_hits_the_reception_point) {
	// The launch is solved gravity-only; check the same model forward (independent of the setter's own maths) for the in-flight kinds.
	Arena* a = MakeArena(2);
	ML s(ML::F8A_PASS_RECV);
	int flights = 0, hits = 0;
	for (int n = 0; n < 2000; n++) {
		s.ResetArena(a);
		BallState b = a->ball->GetState();
		if (b.vel.z == 0 && b.pos.z < 95.f) continue; // ground pass: straight line
		flights++;
		float T = s.info.passTime;
		Vec p = b.pos + b.vel * T + Vec(0, 0, -0.5f * 650.f * T * T);
		hits += (p - s.info.receptionPoint).Length() <= 25.f;
	}
	printf("  [match-like F8a] in-flight passes %d, ballistic landing within 25 uu of the reception point %.3f\n", flights, (double)hits / std::max(flights, 1));
	CHECK(flights > 500);
	CHECK(hits >= (int)(0.99 * flights));
	delete a;
}

TEST(MatchLike_F8b_passer_can_play_it_and_receiver_open) {
	for (int perTeam = 2; perTeam <= 3; perTeam++) {
		Arena* a = MakeArena(perTeam);
		ML s(ML::F8B_PASS_MAKE);
		const int N = 3000; int reach = 0, slow = 0, openDraws = 0, openOk = 0, markedOk = 0;
		for (int n = 0; n < N; n++) {
			s.ResetArena(a);
			BallState b = a->ball->GetState();
			CarState ps = ById(a, s.info.passerId)->GetState();
			float d = (Flat(ps.pos) - Flat(b.pos)).Length();
			float t = d / std::max(ps.vel.Length(), 1.f);
			reach += t >= 0.45f && t <= 1.55f;
			slow += Flat(b.vel).Length() <= 800.f;
			Vec rp = Flat(ById(a, s.info.receiverId)->GetState().pos);
			float nearest = 1e9f;
			for (Car* c : a->_cars) if (c->team != s.info.attacker) nearest = std::min(nearest, (Flat(c->GetState().pos) - rp).Length());
			if (s.info.receiverOpen) { openDraws++; openOk += nearest > 1200.f; }
			else markedOk += nearest <= 1000.f;
		}
		const int marked = N - openDraws;
		printf("  [match-like F8b] %dv%d passer arrives in 0.5-1.5 s %.3f  ball slow %.3f  open share %.3f (really open %.3f)  marked really marked %.3f\n",
			perTeam, perTeam, (double)reach / N, (double)slow / N, (double)openDraws / N, (double)openOk / std::max(openDraws, 1), (double)markedOk / std::max(marked, 1));
		CHECK(reach >= (int)(0.98 * N));
		CHECK(slow == N);
		CHECK(fabs((double)openDraws / N - 0.70) <= 0.03);
		CHECK(openOk >= (int)(0.90 * openDraws));
		CHECK(markedOk >= (int)(0.95 * marked));
		delete a;
	}
}

TEST(MatchLike_team_families_fall_back_in_1v1) {
	Arena* a = MakeArena(1);
	for (int fam : { (int)ML::F7_ESCORT, (int)ML::F8A_PASS_RECV, (int)ML::F8B_PASS_MAKE }) {
		ML s((ML::Family)fam);
		bool allF2 = true;
		for (int n = 0; n < 200; n++) { s.ResetArena(a); allF2 &= s.info.family == ML::F2_COUNTER; }
		CHECK(allF2);
	}
	delete a;
}

TEST(MatchLike_idle_cars_rarely_get_a_free_goal) {
	for (int fam : FAMS) {
		Arena* a = MakeArena(2);
		ML s((ML::Family)fam);
		const int N = 300; int scored = 0;
		for (int n = 0; n < N; n++) {
			s.ResetArena(a);
			for (Car* c : a->_cars) c->controls = {};
			bool sc = false;
			for (int t = 0; t < 15 && !sc; t++) { a->Step(8); sc = a->IsBallScored(); } // 1 s
			scored += sc;
		}
		printf("  [match-like %s] idle cars, goal within 1 s: %.3f\n", ML::FamilyName(fam), (double)scored / N);
		CHECK((double)scored / N <= 0.02);
		delete a;
	}
}

TEST(MatchLike_F8a_engine_landing_vs_ballistic_measurement) {
	// Measurement: the real engine (drag, bounces, wall/backboard contact) against the gravity-only stand-in. Distance of the ball from
	// the reception point at the predicted time, per pass kind, idle cars. Lenient check only: the median miss must stay under 500 uu.
	Arena* a = MakeArena(2);
	ML s(ML::F8A_PASS_RECV);
	std::vector<float> miss[ML::PASS_N];
	for (int n = 0; n < 1200; n++) {
		s.ResetArena(a);
		for (Car* c : a->_cars) c->controls = {};
		int ticks = (int)roundf(s.info.passTime * 120.f);
		a->Step(ticks);
		miss[s.info.passKind].push_back((a->ball->GetState().pos - s.info.receptionPoint).Length());
	}
	const char* names[ML::PASS_N] = { "upfield", "cross", "lob", "backboard", "back", "wall" };
	std::vector<float> all;
	printf("  [match-like F8a engine] median miss at the predicted time:");
	for (int k = 0; k < ML::PASS_N; k++) {
		if (miss[k].empty()) continue;
		std::sort(miss[k].begin(), miss[k].end());
		printf(" %s %.0f", names[k], miss[k][miss[k].size() / 2]);
		all.insert(all.end(), miss[k].begin(), miss[k].end());
	}
	std::sort(all.begin(), all.end());
	printf("  | all %.0f (n=%zu)\n", all[all.size() / 2], all.size());
	CHECK(all[all.size() / 2] < 500.f);
	delete a;
}
