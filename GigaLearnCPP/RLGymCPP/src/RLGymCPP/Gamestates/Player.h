#pragma once
#include "../Framework.h"
#include "../BasicTypes/Action.h"

namespace RLGC {
	struct PlayerEventState {
		bool goal, save, assist, shot, shotPass, bump, bumped, demo, demoed;
		bool shotVerified; // a shot whose credited shooter was also the last car to touch the ball (GameEventTracker verified-shot event)
		bool teamBump, teamBumped; // 2026-12-01: this car bumped / was bumped by a TEAMMATE (never a demo; enemy hits stay in bump/bumped)

		PlayerEventState() {
			memset(this, 0, sizeof(*this));
		}
	};

	// https://github.com/AechPro/rocket-league-gym-sim/blob/main/rlgym_sim/utils/gamestates/player_data.py
	struct Player : CarState {

		Player* prev = NULL;

		int index = -1; // Index in the gamestate players array
		uint32_t carId;
		Team team;

		PlayerEventState eventState = {};

		bool ballTouchedStep; // True if the player touched the ball during any of tick of the step
		bool ballTouchedTick; // True if the player is touching the ball on the final tick of the step

		Action prevAction = {};

		// 2026-12-06 (measurement only, Telemetry/WavedashTickProbe.h): dodge landings seen on EVERY tick of the step (120 Hz) and the speed they added.
		// Filled only for the probed arenas; zero otherwise. The 30 Hz detectors (WavedashReward::Condition) never read these.
		int tickDodgeLandings = 0;
		float tickDodgeGain = 0;
		// 2026-12-06: the landing's WavedashGainReward value (at the landing tick), its tick index within the step (0..tickSkip-1, -1 = none) and the
		// cosine of velocity to the ball (>= 0). Read by WavedashGainReward / WavedashChainReward in useTick mode.
		float tickDashValue = 0, tickDashAim = 0;
		int tickDashTick = -1;
		// 2026-12-06 mechanic probe (measurement only, Telemetry/WavedashTickProbe.h MechTick): counts over the ticks of the step
		int tickTouches = 0, tickBigJumpTouches = 0, tickResetEdges = 0, tickResetAfterTouch = 0, tickResetUsedFast = 0, tickDodgeStarts = 0;
		int tickDodgeSoonAfterTouch = 0, tickTouchThenDodge = 0, tickDodgeThenTouch = 0;
		// 2026-12-06 pinch probe (measurement only, WavedashTickProbe.h PinchTick/PinchPair); pinchSurf indexed by PinchSurface
		int tickPinches = 0, tickPinchSurf[6] = {}, tickGoodPinches = 0, tickPinchTowardNet = 0, tickTeamTouches = 0, tickTeamPinches = 0;
		int tickSqueezeTouches = 0, tickSqueezePinches = 0, tickJump1000 = 0, tickJump2500 = 0;
		int tickTeamTouches4 = 0, tickTeamPinches4 = 0, tickSqzOwnPinches = 0, tickSqzOwnGood = 0, tickSqzOwnSurf[6] = {};
		float tickPinchSpeedSum = 0, tickPinchMaxSpeed = 0;

		// Called before updating to reset the per-step state
		void ResetBeforeStep();

		void UpdateFromCar(Car* car, uint64_t tickCount, int tickSkip, const Action& prevAction, Player* prev);
	};
}