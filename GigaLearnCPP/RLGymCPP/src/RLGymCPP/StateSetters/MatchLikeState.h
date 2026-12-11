#pragma once
#include "StateSetter.h"
#include "../Math.h"
#include "../CommonValues.h"

#include <algorithm>
#include <vector>

namespace RLGC {
	// MATCH-LIKE STARTS (2026-12-07, user-directed, design docs/SMART_RANDOM_STATE.md v3). NOT REGISTERED in any mix until the user signs off
	// in the viewer. One instance = ONE situation family, so each family is its own child of the reset CombinedState and gets its own
	// per-slice telemetry and its own revert (weight 0).
	//
	// Every layout is built in the ATTACK FRAME (the attacking team attacks +y, so the defending team's goal is at +y), then randomly
	// mirrored left/right and, when the attacking team is orange, turned 180 degrees about z. The setter is colour-symmetric by construction.
	//
	// Families:
	//   F1 NEUTRAL      ball rolling/bouncing in the middle third, both teams in shape (1st man near, 2nd back, 3rd at the back post).
	//   F2 COUNTER      ball moving fast toward the defending goal; attacker chasing; defenders recovering, or one caught upfield.
	//   F3 DEFEND       ball in the defending third at the attacker's nose; defenders shadowing between ball and net, sometimes one caught.
	//   F4 OFFENCE      ball rolling in an attacking corner / along a side wall; attackers in offence shape; defenders in and around the box.
	//   F5 LOOSE        ball high and bouncing around midfield after a clear; everyone mid-rotation.
	//   F6 LOW_BOOST    an F1/F2/F3 layout whose defending 1st and 2nd man have under 20 boost, with the nearest big pad up.
	//   F7 ESCORT       (2v2/3v3) F2-like carry; teammates AHEAD of the carrier, on the lane to the nearest defender, driving at him.
	//   F8a PASS_RECV   (2v2/3v3) a pass already in flight to a reception point 0.8-2.0 s away (lob 1.2-3.0 s); receiver able to get there.
	//   F8b PASS_MAKE   (2v2/3v3) the same six passes 0.5-1.5 s BEFORE they are played: passer approaching the ball, receiver running into space;
	//                   in 30% of draws the receiver is marked (practise not passing).
	// F7/F8 in 1v1 fall back to F2 (they need a teammate; the mix gives them weight 0 there).
	//
	// Shared rules: cars 85% grounded (velocity along the heading, 0-2300 uu/s) / 15% airborne recovering (100-600 uu up, pitch and roll
	// within +-0.6 rad, hasJumped set, flip still available on half of them); boost by role (1st 20-80, 2nd 30-100, 3rd 40-100, 15% chance
	// of 0-15); after the kickoff reset each big pad is down with 25% chance (0-10 s left) and each small pad with 20% (0-4 s left);
	// cars stay inside the walls and corner planes, 300 uu from each other and 250 uu from the ball (200 for a car in possession).
	class MatchLikeState : public StateSetter {
	public:
		enum Family { F1_NEUTRAL = 0, F2_COUNTER, F3_DEFEND, F4_OFFENCE, F5_LOOSE, F6_LOW_BOOST, F7_ESCORT, F8A_PASS_RECV, F8B_PASS_MAKE, FAMILY_N };
		enum PassKind { PASS_UPFIELD = 0, PASS_CROSS, PASS_LOB, PASS_BACKBOARD, PASS_BACK, PASS_WALL, PASS_N };

		static const char* FamilyName(int f) {
			static const char* n[FAMILY_N] = { "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8a", "F8b" };
			return (f >= 0 && f < FAMILY_N) ? n[f] : "F?";
		}

		Family family;
		float bigPadDownChance = 0.25f, smallPadDownChance = 0.20f;
		float airborneChance = 0.15f;
		float receiverOpenChance = 0.70f;   // F8b
		float passContestChance = 0.30f;    // F8a: a defender able to contest the reception

		// What the last reset built, in the WORLD frame (for tests and the viewer). Car ids are RocketSim car ids.
		struct Info {
			int family = -1;          // the family actually built (F7/F8 in 1v1 report F2)
			Team attacker = Team::BLUE;
			bool caught = false;      // F2/F3: a defender placed upfield of the ball
			int passKind = -1;
			bool receiverOpen = true; // F8b
			bool contested = false;   // F8a
			Vec receptionPoint;       // F8a/F8b
			float passTime = 0;       // F8a: ballistic time to the reception point
			uint32_t carrierId = 0, passerId = 0, receiverId = 0, targetDefId = 0;
			std::vector<uint32_t> escortIds;
			int placementFallbacks = 0;
		} info;

		explicit MatchLikeState(Family family) : family(family) {}

		struct Ent { Vec pos, vel; float yaw = 0, pitch = 0, roll = 0, boost = 50; bool air = false; bool flipAvail = true; };

		virtual void ResetArena(Arena* arena) override {
			using RocketSim::Math::RandFloat;
			info = Info();
			arena->ResetToRandomKickoff();

			std::vector<Car*> cars[2];
			for (Car* c : arena->_cars) cars[(int)c->team].push_back(c);
			const int perTeam = (int)std::min(cars[0].size(), cars[1].size());

			Family fam = family;
			if ((fam == F7_ESCORT || fam == F8A_PASS_RECV || fam == F8B_PASS_MAKE) && perTeam < 2) fam = F2_COUNTER;
			info.family = fam;
			info.attacker = RandFloat(0, 1) < 0.5f ? Team::BLUE : Team::ORANGE;
			const int att = (int)info.attacker, def = 1 - att;

			Build b;
			b.nAtt = (int)cars[att].size(); b.nDef = (int)cars[def].size();
			b.att.assign(b.nAtt, Ent()); b.def.assign(b.nDef, Ent());
			b.attSet.assign(b.nAtt, false); b.defSet.assign(b.nDef, false);

			Family layout = fam;
			if (fam == F6_LOW_BOOST) layout = (Family)(int)RandFloat(0, 2.999f); // F1/F2/F3
			BuildFamily(b, layout);
			if (fam == F6_LOW_BOOST)
				for (int i = 0; i < std::min(2, b.nDef); i++) b.def[i].boost = RandFloat(0, 20);

			// Anything a family did not place: support spots on its own side of the ball
			for (int i = 0; i < b.nAtt; i++) if (!b.attSet[i]) PlaceSupport(b, b.att[i], -1);
			for (int i = 0; i < b.nDef; i++) if (!b.defSet[i]) PlaceSupport(b, b.def[i], +1);

			// Left/right mirror, then the colour turn
			const bool mirrorX = RandFloat(0, 1) < 0.5f;
			const bool turn = info.attacker == Team::ORANGE;
			auto fnWorldVec = [&](Vec v) { if (mirrorX) v.x = -v.x; if (turn) { v.x = -v.x; v.y = -v.y; } return v; };
			auto fnWorldEnt = [&](Ent e) {
				e.pos = fnWorldVec(e.pos); e.vel = fnWorldVec(e.vel);
				if (mirrorX) { e.yaw = (float)M_PI - e.yaw; e.roll = -e.roll; }
				if (turn) e.yaw += (float)M_PI;
				return e;
			};

			BallState bs = {};
			bs.pos = fnWorldVec(b.ballPos); bs.vel = fnWorldVec(b.ballVel);
			arena->ball->SetState(bs);
			info.receptionPoint = fnWorldVec(b.reception);
			info.placementFallbacks = b.fallbacks;

			auto fnSet = [&](Car* car, const Ent& local) {
				Ent e = fnWorldEnt(local);
				CarState cs = {};
				cs.pos = e.pos; cs.vel = e.vel;
				cs.rotMat = Angle(e.yaw, e.pitch, e.roll).ToRotMat();
				cs.boost = RS_CLAMP(e.boost, 0.f, 100.f);
				if (e.air) {
					cs.isOnGround = false;
					cs.hasJumped = true;
					cs.airTime = RandFloat(0.2f, 1.2f);
					cs.airTimeSinceJump = e.flipAvail ? RandFloat(0.1f, 1.0f) : RandFloat(0.3f, 2.0f);
					cs.hasDoubleJumped = !e.flipAvail;
				}
				car->SetState(cs);
			};
			for (int i = 0; i < b.nAtt; i++) fnSet(cars[att][i], b.att[i]);
			for (int i = 0; i < b.nDef; i++) fnSet(cars[def][i], b.def[i]);

			auto fnId = [&](int side, int idx) -> uint32_t { return idx >= 0 && idx < (int)cars[side].size() ? cars[side][idx]->id : 0; };
			info.carrierId = fnId(att, b.carrier); info.passerId = fnId(att, b.passer); info.receiverId = fnId(att, b.receiver);
			info.targetDefId = fnId(def, b.targetDef);
			for (int e : b.escorts) info.escortIds.push_back(fnId(att, e));

			// Pads: some down, at random remaining timers
			std::vector<BoostPad*>& pads = arena->GetBoostPads();
			for (BoostPad* pad : pads) {
				const bool big = pad->config.isBig;
				if (RandFloat(0, 1) < (big ? bigPadDownChance : smallPadDownChance)) {
					BoostPadState ps; ps.isActive = false; ps.cooldown = RandFloat(0.05f, big ? 10.f : 4.f);
					pad->SetState(ps);
				}
			}
			if (fam == F6_LOW_BOOST) { // the nearest big pad to each low-boost car is up
				for (int i = 0; i < std::min(2, b.nDef); i++) {
					Vec p = fnWorldVec(b.def[i].pos);
					BoostPad* best = nullptr; float bestD = 1e9f;
					for (BoostPad* pad : pads) if (pad->config.isBig) {
						float d = (pad->config.pos - p).Length();
						if (d < bestD) { bestD = d; best = pad; }
					}
					if (best) { BoostPadState ps; ps.isActive = true; ps.cooldown = 0; best->SetState(ps); }
				}
			}
		}

		// ---------------------------------------------------------------- internals (attack frame) ----------------------------------------------------------------
		struct Build {
			int nAtt = 0, nDef = 0;
			std::vector<Ent> att, def;
			std::vector<bool> attSet, defSet;
			Vec ballPos, ballVel, reception;
			std::vector<Vec> placed;
			float possessionClear = 250;
			int carrier = -1, passer = -1, receiver = -1, targetDef = -1;
			std::vector<int> escorts;
			int fallbacks = 0;
		};

		static constexpr float CAR_Z = 17.f;
		static constexpr float WALL_MARGIN = 300.f;
		static constexpr float CAR_SEP = 300.f;
		static constexpr float BALL_CLEAR = 250.f;
		static constexpr float POSSESSION_CLEAR = 200.f;
		static constexpr float GRAV = 650.f;

		static float U(float lo, float hi) { return RocketSim::Math::RandFloat(lo, hi); }
		static bool Chance(float p) { return U(0, 1) < p; }
		static float YawTo(const Vec& from, const Vec& to) { return atan2f(to.y - from.y, to.x - from.x); }
		static Vec Dir(float yaw) { return Vec(cosf(yaw), sinf(yaw), 0); }
		static Vec Flat(const Vec& v) { return Vec(v.x, v.y, 0); }

		static bool InField(const Vec& p) {
			return fabsf(p.x) <= CommonValues::SIDE_WALL_X - WALL_MARGIN && fabsf(p.y) <= CommonValues::BACK_WALL_Y - WALL_MARGIN && InsideCorners(p);
		}
		static Vec ClampField(Vec p) {
			p.x = RS_CLAMP(p.x, -(CommonValues::SIDE_WALL_X - WALL_MARGIN), CommonValues::SIDE_WALL_X - WALL_MARGIN);
			p.y = RS_CLAMP(p.y, -(CommonValues::BACK_WALL_Y - WALL_MARGIN), CommonValues::BACK_WALL_Y - WALL_MARGIN);
			return ClampToCorners(p);
		}

		bool Clear(const Build& b, const Vec& p, float ballClear) const {
			if (!InField(p)) return false;
			if ((Flat(p) - Flat(b.ballPos)).Length() < ballClear) return false;
			for (const Vec& o : b.placed) if ((Flat(p) - Flat(o)).Length() < CAR_SEP) return false;
			return true;
		}

		// Rejection-sample a spot from gen(); falls back to a clamped draw (counted in info.placementFallbacks).
		// `extra` is an optional family rule (e.g. "not near the open receiver"); it is kept in the fallback too.
		template <typename G>
		Vec Place(Build& b, G gen, float ballClear = BALL_CLEAR) { return PlaceIf(b, gen, [](const Vec&) { return true; }, ballClear); }
		template <typename G, typename P>
		Vec PlaceIf(Build& b, G gen, P extra, float ballClear = BALL_CLEAR) {
			Vec p;
			for (int attempt = 0; attempt < 60; attempt++) {
				p = gen(); p.z = CAR_Z;
				if (Clear(b, p, ballClear) && extra(p)) { b.placed.push_back(p); return p; }
			}
			b.fallbacks++;
			for (int attempt = 0; attempt < 120; attempt++) { // around the last draw, clear
				Vec q = ClampField(Vec(p.x + U(-1500, 1500), p.y + U(-1500, 1500), CAR_Z));
				if (Clear(b, q, ballClear) && extra(q)) { b.placed.push_back(q); return q; }
			}
			p = ClampField(p); p.z = CAR_Z; b.placed.push_back(p);
			return p;
		}

		// Kinematics: heading yaw, ground speed; 15% airborne unless noAir
		void Moving(Ent& e, float yaw, float speedLo, float speedHi, bool noAir = false) const {
			e.yaw = yaw;
			float sp = U(speedLo, speedHi);
			e.air = !noAir && Chance(airborneChance);
			if (e.air) {
				e.pos.z = U(100, 600);
				e.pitch = U(-0.6f, 0.6f); e.roll = U(-0.6f, 0.6f);
				sp = std::min(sp, 1400.f);
				e.vel = Dir(yaw) * sp + Vec(0, 0, U(-400, 300));
				e.flipAvail = Chance(0.5f);
			} else {
				e.pos.z = CAR_Z;
				e.vel = Dir(yaw) * sp;
			}
		}
		static float RoleBoost(int role) {
			if (Chance(0.15f)) return U(0, 15);
			return role == 0 ? U(20, 80) : (role == 1 ? U(30, 100) : U(40, 100));
		}

		// side -1 = attacking team (own goal at -y), +1 = defending team (own goal at +y)
		void PlaceSupport(Build& b, Ent& e, int side) {
			const float ownY = (float)side; // direction of the own goal: attackers (-1) -y, defenders (+1) +y
			e.pos = Place(b, [&] { return Vec(U(-2800, 2800), b.ballPos.y + ownY * U(1200, 3500), 0); });
			Moving(e, YawTo(e.pos, b.ballPos), 0, 1400);
			e.boost = RoleBoost(1);
		}
		// In-shape team around the ball: 1st man near, 2nd back and offset, 3rd at the back post. side as above.
		void PlaceInShape(Build& b, std::vector<Ent>& team, std::vector<bool>& set, int side, int firstIdx = 0) {
			const float own = side > 0 ? +1.f : -1.f; // own goal is at y = own * 5120
			const Vec ownGoal(0, own * CommonValues::BACK_WALL_Y, 0);
			for (int i = firstIdx; i < (int)team.size(); i++) {
				Ent& e = team[i];
				if (i == 0) {
					float base = YawTo(b.ballPos, ownGoal);
					e.pos = Place(b, [&] { return b.ballPos + Dir(base + U(-1.05f, 1.05f)) * U(400, 1200); });
					Moving(e, YawTo(e.pos, b.ballPos), 300, 1800);
				} else if (i == 1) {
					float sideX = Chance(0.5f) ? 1.f : -1.f;
					e.pos = Place(b, [&] { return Vec(b.ballPos.x * 0.5f + sideX * U(500, 1800), b.ballPos.y + own * U(1500, 3000), 0); });
					Moving(e, YawTo(e.pos, b.ballPos), 0, 1500);
				} else {
					float postX = (b.ballPos.x >= 0 ? -1.f : 1.f) * U(500, 1100); // far (back) post side
					e.pos = Place(b, [&] { return Vec(postX + U(-300, 300), own * U(4200, 4800), 0); });
					Moving(e, YawTo(e.pos, b.ballPos), 0, 800, true);
				}
				e.boost = RoleBoost(std::min(i, 2));
				set[i] = true;
			}
		}

		void BuildFamily(Build& b, Family f) {
			switch (f) {
			case F1_NEUTRAL: {
				b.ballPos = Vec(U(-2500, 2500), U(-1500, 1500), Chance(0.5f) ? CommonValues::BALL_RADIUS : U(150, 900));
				float th = U(0, 2 * (float)M_PI);
				b.ballVel = Dir(th) * U(0, b.ballPos.z > 100 ? 1500.f : 2000.f) + Vec(0, 0, b.ballPos.z > 100 ? U(-800, 800) : 0.f);
				PlaceInShape(b, b.att, b.attSet, -1);
				PlaceInShape(b, b.def, b.defSet, +1);
				break;
			}
			case F2_COUNTER: {
				const bool loft = Chance(0.4f);
				b.ballPos = Vec(U(-2500, 2500), U(-1000, 1500), loft ? U(300, 900) : CommonValues::BALL_RADIUS);
				float th = (float)M_PI / 2 + U(-0.5f, 0.5f);
				b.ballVel = Dir(th) * U(1200, 2800) + Vec(0, 0, loft ? U(-200, 500) : 0.f);
				// Attacker 1st man chasing / level
				if (b.nAtt > 0) {
					Ent& c = b.att[0];
					c.pos = Place(b, [&] { return Vec(b.ballPos.x + U(-700, 700), b.ballPos.y - U(300, 1200), 0); });
					Moving(c, (float)M_PI / 2 + U(-0.4f, 0.4f), 1200, 2300, true);
					c.boost = RoleBoost(0); b.attSet[0] = true;
				}
				PlaceInShape(b, b.att, b.attSet, -1, 1);
				// Defenders: caught (1st man upfield past the ball) or all recovering
				info.caught = Chance(0.5f);
				for (int i = 0; i < b.nDef; i++) {
					Ent& e = b.def[i];
					if (i == 0 && info.caught) {
						e.pos = Place(b, [&] { return Vec(b.ballPos.x + U(-1500, 1500), b.ballPos.y - U(500, 2000), 0); });
						Moving(e, -(float)M_PI / 2 + U(-1.2f, 1.2f), 500, 2000);
					} else {
						e.pos = Place(b, [&] { return Vec(U(-2500, 2500), b.ballPos.y + U(500, 3200), 0); });
						Moving(e, (float)M_PI / 2 + U(-0.5f, 0.5f), 800, 2000); // retreating toward their own goal (+y)
					}
					e.boost = RoleBoost(std::min(i, 2)); b.defSet[i] = true;
				}
				break;
			}
			case F3_DEFEND: {
				b.ballPos = Vec(U(-3000, 3000), U(2200, 3800), CommonValues::BALL_RADIUS);
				const Vec goal(0, CommonValues::BACK_WALL_Y, 0);
				float th = YawTo(b.ballPos, goal) + U(-0.6f, 0.6f);
				float sp = U(300, 1500);
				b.ballVel = Dir(th) * sp;
				if (b.nAtt > 0) { // carrier: ball on his nose
					Ent& c = b.att[0];
					c.pos = Place(b, [&] { return b.ballPos - Dir(th + U(-0.2f, 0.2f)) * U(200, 340); }, POSSESSION_CLEAR);
					Moving(c, YawTo(c.pos, b.ballPos), sp * 0.9f, sp * 1.1f, true);
					c.boost = RoleBoost(0); b.attSet[0] = true; b.carrier = 0;
				}
				if (b.nAtt > 1) { // 2nd man pushing up
					Ent& e = b.att[1];
					e.pos = Place(b, [&] { return Vec(U(-2000, 2000), b.ballPos.y - U(800, 2000), 0); });
					Moving(e, (float)M_PI / 2 + U(-0.6f, 0.6f), 600, 1800);
					e.boost = RoleBoost(1); b.attSet[1] = true;
				}
				if (b.nAtt > 2) { // 3rd man around midfield
					Ent& e = b.att[2];
					e.pos = Place(b, [&] { return Vec(U(-1500, 1500), U(-1500, 500), 0); });
					Moving(e, YawTo(e.pos, b.ballPos), 0, 1200);
					e.boost = RoleBoost(2); b.attSet[2] = true;
				}
				info.caught = Chance(0.3f);
				for (int i = 0; i < b.nDef; i++) {
					Ent& e = b.def[i];
					if (i == 0 && info.caught) {
						e.pos = Place(b, [&] { return Vec(b.ballPos.x + U(-1500, 1500), b.ballPos.y - U(500, 2000), 0); });
						Moving(e, (float)M_PI / 2 + U(-0.8f, 0.8f), 800, 2200); // racing back
					} else if (i == 0 || (i == 1 && info.caught)) { // shadow: on the ball-goal line, backing up
						Vec dir = (Flat(goal) - Flat(b.ballPos)).Normalized();
						e.pos = Place(b, [&] { return b.ballPos + dir * U(800, 2000) + Vec(U(-300, 300), 0, 0); });
						Moving(e, YawTo(e.pos, b.ballPos), 0, 800, true);
						e.vel = dir * U(0, 800); // backing up toward the goal while facing the ball
					} else {
						float postX = (i % 2 ? 1.f : -1.f) * U(300, 1100);
						e.pos = Place(b, [&] { return Vec(postX, U(4300, 4800), 0); });
						Moving(e, YawTo(e.pos, b.ballPos), 0, 600, true);
					}
					e.boost = RoleBoost(std::min(i, 2)); b.defSet[i] = true;
				}
				break;
			}
			case F4_OFFENCE: {
				const float sx = Chance(0.5f) ? 1.f : -1.f;
				const bool onWall = Chance(0.4f);
				if (onWall) {
					b.ballPos = Vec(sx * (CommonValues::SIDE_WALL_X - CommonValues::BALL_RADIUS - 5), U(1500, 3800), U(200, 800));
					b.ballVel = Vec(0, U(300, 1500) * (Chance(0.7f) ? 1.f : -1.f), U(-300, 300));
				} else {
					b.ballPos = Vec(sx * U(2600, 3500), U(3000, 4300), CommonValues::BALL_RADIUS);
					b.ballPos = ClampToCorners(b.ballPos);
					float th = Chance(0.5f) ? YawTo(b.ballPos, Vec(sx * 4096, b.ballPos.y + 500, 0)) : YawTo(b.ballPos, Vec(sx * 3500, 5120, 0));
					b.ballVel = Dir(th) * U(300, 1500);
				}
				if (b.nAtt > 0) {
					Ent& c = b.att[0];
					Vec back = Vec(-sx * 0.6f, -0.8f, 0).Normalized();
					c.pos = Place(b, [&] { return Flat(b.ballPos) + Dir(atan2f(back.y, back.x) + U(-0.6f, 0.6f)) * U(500, 1000); });
					Moving(c, YawTo(c.pos, b.ballPos), 500, 1800);
					c.boost = RoleBoost(0); b.attSet[0] = true;
				}
				if (b.nAtt > 1) { // top of the box
					Ent& e = b.att[1];
					e.pos = Place(b, [&] { return Vec(U(-1500, 1500), U(2300, 3200), 0); });
					Moving(e, YawTo(e.pos, b.ballPos), 0, 1200);
					e.boost = RoleBoost(1); b.attSet[1] = true;
				}
				if (b.nAtt > 2) { // safety at midfield
					Ent& e = b.att[2];
					e.pos = Place(b, [&] { return Vec(U(-1500, 1500), U(-800, 800), 0); });
					Moving(e, YawTo(e.pos, b.ballPos), 0, 1000);
					e.boost = RoleBoost(2); b.attSet[2] = true;
				}
				for (int i = 0; i < b.nDef; i++) {
					Ent& e = b.def[i];
					if (i == 0) { // challenger, goal-side of the ball
						e.pos = Place(b, [&] { return Vec(b.ballPos.x * 0.6f + U(-500, 500), b.ballPos.y + U(-300, 900), 0); });
						Moving(e, YawTo(e.pos, b.ballPos), 300, 1500);
					} else {
						e.pos = Place(b, [&] { return Vec(U(-1200, 1200), U(3800, 4800), 0); });
						Moving(e, YawTo(e.pos, b.ballPos), 0, 800, true);
					}
					e.boost = RoleBoost(std::min(i, 2)); b.defSet[i] = true;
				}
				break;
			}
			case F5_LOOSE: {
				b.ballPos = Vec(U(-2500, 2500), U(-2500, 2500), U(600, 1400));
				b.ballVel = Dir(U(0, 2 * (float)M_PI)) * U(500, 1500) + Vec(0, 0, U(-300, 600));
				for (int s = 0; s < 2; s++) {
					std::vector<Ent>& team = s == 0 ? b.att : b.def;
					std::vector<bool>& set = s == 0 ? b.attSet : b.defSet;
					const float own = s == 0 ? -1.f : 1.f;
					for (int i = 0; i < (int)team.size(); i++) {
						Ent& e = team[i];
						e.pos = Place(b, [&] { return Vec(U(-3200, 3200), b.ballPos.y + own * U(300, 3500), 0); });
						Moving(e, YawTo(e.pos, b.ballPos) + U(-0.8f, 0.8f), 300, 2000);
						e.boost = RoleBoost(std::min(i, 2)); set[i] = true;
					}
				}
				break;
			}
			case F7_ESCORT: {
				b.ballPos = Vec(U(-2000, 2000), U(-1500, 1000), CommonValues::BALL_RADIUS);
				float th = (float)M_PI / 2 + U(-0.35f, 0.35f);
				float sp = U(1200, 2200);
				b.ballVel = Dir(th) * sp;
				// Defenders first (the escorts aim at them): one stepping up toward the carrier, the rest retreating
				for (int i = 0; i < b.nDef; i++) {
					Ent& e = b.def[i];
					if (i == 0) {
						e.pos = Place(b, [&] { return Vec(b.ballPos.x + U(-1200, 1200), b.ballPos.y + U(1500, 3000), 0); });
						Moving(e, YawTo(e.pos, b.ballPos), 500, 1500, true);
					} else {
						e.pos = Place(b, [&] { return Vec(U(-2500, 2500), b.ballPos.y + U(1000, 3500), 0); });
						Moving(e, (float)M_PI / 2 + U(-0.5f, 0.5f), 800, 2000);
					}
					e.boost = RoleBoost(std::min(i, 2)); b.defSet[i] = true;
				}
				Ent& c = b.att[0];
				c.pos = Place(b, [&] { return b.ballPos - Dir(th) * U(200, 340); }, POSSESSION_CLEAR);
				Moving(c, th, sp * 0.95f, std::min(2300.f, sp * 1.05f), true);
				c.boost = RoleBoost(0); b.attSet[0] = true; b.carrier = 0;
				// Nearest defender to the carrier
				int tgt = 0; float best = 1e9f;
				for (int i = 0; i < b.nDef; i++) { float d = (Flat(b.def[i].pos) - Flat(c.pos)).Length(); if (d < best) { best = d; tgt = i; } }
				b.targetDef = tgt;
				const int nEsc = (b.nAtt >= 3 && Chance(0.5f)) ? 2 : 1;
				const Vec lane = Flat(b.def[tgt].pos) - Flat(c.pos);
				const float laneLen = lane.Length();
				const Vec laneDir = lane / std::max(laneLen, 1.f);
				const Vec perp(-laneDir.y, laneDir.x, 0);
				for (int k = 0; k < nEsc && 1 + k < b.nAtt; k++) {
					Ent& e = b.att[1 + k];
					float aheadMax = std::max(600.f, std::min(1500.f, laneLen - 350.f));
					e.pos = Place(b, [&] { return Flat(c.pos) + laneDir * U(500, aheadMax) + perp * U(-600, 600); });
					Moving(e, YawTo(e.pos, b.def[tgt].pos), 1400, 2300, true);
					e.boost = U(40, 100); b.attSet[1 + k] = true; b.escorts.push_back(1 + k);
				}
				if (b.nAtt >= 3 && nEsc == 1) { // 3rd man stays back
					Ent& e = b.att[2];
					e.pos = Place(b, [&] { return Vec(U(-1200, 1200), U(-4500, -3000), 0); });
					Moving(e, YawTo(e.pos, b.ballPos), 0, 800, true);
					e.boost = RoleBoost(2); b.attSet[2] = true;
				}
				break;
			}
			case F8A_PASS_RECV:
			case F8B_PASS_MAKE:
				BuildPass(b, f == F8B_PASS_MAKE);
				break;
			default:
				BuildFamily(b, F1_NEUTRAL);
			}
		}

		// Pass geometry in the attack frame: start S, reception point R, and for F8a the ballistic launch.
		struct Pass { int kind; Vec S, R; bool ground; float T; Vec v; };

		static bool Launch(const Vec& S, const Vec& R, float T, Vec& v) { // gravity only, no drag
			if (T <= 0) return false;
			v = Vec((R.x - S.x) / T, (R.y - S.y) / T, (R.z - S.z + 0.5f * GRAV * T * T) / T);
			return v.Length() <= 4000.f;
		}

		Pass DrawPass(bool make) {
			Pass p{};
			// The kind is drawn once (so the shares are exact); only its geometry is resampled.
			const float r = U(0, 1);
			p.kind = r < 0.25f ? PASS_UPFIELD : r < 0.50f ? PASS_CROSS : r < 0.65f ? PASS_LOB : r < 0.80f ? PASS_BACKBOARD : r < 0.90f ? PASS_BACK : PASS_WALL;
			for (int attempt = 0; attempt < 80; attempt++) {
				const float sx = Chance(0.5f) ? 1.f : -1.f;
				const float br = CommonValues::BALL_RADIUS;
				float tLo = 0.8f, tHi = 2.0f, gLo = 1200, gHi = 2000;
				switch (p.kind) {
				case PASS_UPFIELD: p.S = Vec(U(-2500, 2500), U(-3500, -1500), br); p.R = Vec(U(-2500, 2500), U(-300, 1000), br); p.ground = Chance(0.6f); gHi = 2600; break;
				case PASS_CROSS: p.S = ClampToCorners(Vec(sx * U(2800, 3500), U(3500, 4400), br)); p.R = Vec(-sx * U(0, 1500), U(3000, 4300), U(br, 500)); p.ground = false; break;
				case PASS_LOB: p.S = Vec(U(-2500, 2500), U(-2500, -500), br); p.R = Vec(U(-2500, 2500), U(1000, 3000), br); p.ground = false; tLo = 1.2f; tHi = 3.0f; break;
				case PASS_BACKBOARD: p.S = Vec(U(-3000, 3000), U(1500, 3500), br); p.R = Vec(sx * U(1000, 2500), CommonValues::BACK_WALL_Y - br, U(800, 1500)); p.ground = false; break;
				case PASS_BACK: p.S = ClampToCorners(Vec(sx * U(2800, 3500), U(3500, 4400), br)); p.R = Vec(U(-1500, 1500), U(-500, 1000), br); p.ground = true; gLo = 1800; gHi = 3000; break;
				default: p.S = Vec(sx * U(1500, 2500), U(-1500, 1500), br); p.R = Vec(sx * U(2200, 3200), p.S.y + U(1500, 2800), br); p.ground = true; break; // wall pass
				}
				const float d = (Flat(p.R) - Flat(p.S)).Length();
				if (p.ground) {
					p.T = d / U(gLo, gHi);
					p.v = (Flat(p.R) - Flat(p.S)) / std::max(p.T, 0.01f);
				} else {
					p.T = U(tLo, tHi);
					if (!Launch(p.S, p.R, p.T, p.v)) continue;
					if (p.v.z < 0) continue; // a pass is struck upward or flat, not driven into the floor
				}
				if (p.T < tLo || p.T > tHi) continue;
				if (!InsideCorners(p.S) || !InsideCorners(p.R)) continue;
				(void)make;
				return p;
			}
			// Fallback (should not happen; counted by the tests through the kind shares): a plain upfield ground pass
			p.kind = PASS_UPFIELD; p.S = Vec(0, -2500, CommonValues::BALL_RADIUS); p.R = Vec(0, 0, CommonValues::BALL_RADIUS);
			p.ground = true; p.T = 1.5f; p.v = (Flat(p.R) - Flat(p.S)) / p.T;
			return p;
		}

		void BuildPass(Build& b, bool make) {
			Pass p = DrawPass(make);
			info.passKind = p.kind;
			b.reception = p.R;
			const Vec passDir = (Flat(p.R) - Flat(p.S)).Normalized();
			const float passYaw = atan2f(passDir.y, passDir.x);
			b.passer = 0; b.receiver = 1;

			if (!make) {
				// F8a: the ball has just left the passer
				const float dt = 0.05f;
				if (p.ground) { b.ballPos = p.S + p.v * dt; b.ballVel = p.v; }
				else { b.ballPos = p.S + p.v * dt + Vec(0, 0, -0.5f * GRAV * dt * dt); b.ballVel = p.v + Vec(0, 0, -GRAV * dt); }
				b.ballPos.z = std::max(b.ballPos.z, CommonValues::BALL_RADIUS);
				info.passTime = p.T - dt;
				Ent& ps = b.att[0];
				ps.pos = Place(b, [&] { return Flat(p.S) - passDir * U(200, 500) + Vec(U(-150, 150), U(-150, 150), 0); });
				Moving(ps, passYaw + U(-0.3f, 0.3f), 500, 1400, true);
				ps.boost = RoleBoost(0); b.attSet[0] = true;
				// Receiver: able to arrive in time (distance / 2300 <= T + 0.3)
				Ent& rc = b.att[1];
				const float reach = std::min(1600.f, std::max(500.f, 2300.f * (info.passTime + 0.3f) - 150.f));
				rc.pos = Place(b, [&] {
					float a = passYaw + (float)M_PI + U(-1.3f, 1.3f);
					return Flat(p.R) + Dir(a) * U(std::min(800.f, reach * 0.6f), reach);
				});
				Moving(rc, YawTo(rc.pos, p.R), 800, 1800, true);
				rc.boost = RoleBoost(1); b.attSet[1] = true;
			} else {
				// F8b: the ball is still at the passer's end, slow
				b.ballPos = p.S;
				if (p.kind == PASS_LOB) { b.ballPos.z = U(150, 500); b.ballVel = passDir * U(0, 500) + Vec(0, 0, U(-200, 300)); }
				else b.ballVel = passDir * U(0, 800);
				Ent& ps = b.att[0];
				ps.pos = Place(b, [&] { return Flat(b.ballPos) - Dir(passYaw + U(-0.6f, 0.6f)) * U(400, 900); });
				const float dist = (Flat(ps.pos) - Flat(b.ballPos)).Length();
				const float sp = std::min(2300.f, std::max(dist / U(0.5f, 1.5f), dist / 1.5f + 1.f));
				Moving(ps, YawTo(ps.pos, b.ballPos), sp, sp, true);
				ps.boost = RoleBoost(0); b.attSet[0] = true;
				Ent& rc = b.att[1];
				rc.pos = Place(b, [&] { return Flat(p.R) - Dir(passYaw + U(-1.0f, 1.0f)) * U(800, 2000); });
				Moving(rc, YawTo(rc.pos, p.R), 800, 1800, true);
				rc.boost = RoleBoost(1); b.attSet[1] = true;
				info.receiverOpen = Chance(receiverOpenChance);
			}

			// Defenders. Rules: in F8a only the contesting defender may be nearer the reception point than the receiver; in an open F8b no
			// defender comes within 1250 uu of the receiver.
			const Vec goal(0, CommonValues::BACK_WALL_Y, 0);
			const Vec rcv = Flat(b.att[1].pos);
			const float rcvToR = (rcv - Flat(p.R)).Length();
			auto fnRule = [&](const Vec& q) {
				if (!make) return (Flat(q) - Flat(p.R)).Length() >= rcvToR + 100.f;
				if (info.receiverOpen) return (Flat(q) - rcv).Length() > 1250.f;
				return true;
			};
			int next = 0;
			if (b.nDef > next) { // pressure on the passer
				Ent& e = b.def[next];
				Vec tgt = Flat(b.att[0].pos);
				e.pos = PlaceIf(b, [&] { return tgt + Dir(YawTo(tgt, goal) + U(-0.9f, 0.9f)) * U(1000, 2000); }, fnRule);
				Moving(e, YawTo(e.pos, tgt), 400, 1600);
				e.boost = RoleBoost(0); b.defSet[next] = true; next++;
			}
			if (make && !info.receiverOpen && b.nDef > next) { // marking the receiver, goal-side
				Ent& e = b.def[next];
				e.pos = Place(b, [&] { return rcv + Dir(YawTo(rcv, goal) + U(-0.8f, 0.8f)) * U(400, 900); });
				Moving(e, YawTo(e.pos, rcv), 0, 1200, true);
				e.boost = RoleBoost(1); b.defSet[next] = true; next++;
			}
			if (!make) {
				info.contested = Chance(passContestChance);
				if (info.contested && b.nDef > next) { // able to contest the reception
					Ent& e = b.def[next];
					e.pos = Place(b, [&] { return Flat(p.R) + Dir(U(0, 2 * (float)M_PI)) * U(600, 1200); });
					Moving(e, YawTo(e.pos, p.R), 600, 1600, true);
					e.boost = RoleBoost(1); b.defSet[next] = true; next++;
				}
			}
			for (int i = next; i < b.nDef; i++) { // covering: goal-side
				Ent& e = b.def[i];
				const float yLo = std::min(std::max(p.R.y, 1500.f) + 600.f, 4000.f);
				e.pos = PlaceIf(b, [&] { return Vec(U(-2000, 2000), U(yLo, 4800), 0); }, fnRule);
				Moving(e, YawTo(e.pos, b.ballPos), 0, 1000, true);
				e.boost = RoleBoost(2); b.defSet[i] = true;
			}
			if (b.nAtt > 2) { // 3rd attacker back
				Ent& e = b.att[2];
				e.pos = Place(b, [&] { return Vec(U(-1500, 1500), std::min(b.ballPos.y, p.R.y) - U(1500, 3000), 0); });
				Moving(e, YawTo(e.pos, b.ballPos), 0, 1200, true);
				e.boost = RoleBoost(2); b.attSet[2] = true;
			}
		}
	};
}
