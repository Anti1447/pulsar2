#include "Player.h"

namespace RLGC {
	void Player::ResetBeforeStep() {
		this->eventState = {};
		tickDodgeLandings = 0;
		tickDodgeGain = 0;
		tickDashValue = tickDashAim = 0;
		tickDashTick = -1;
		tickTouches = tickBigJumpTouches = tickResetEdges = tickResetAfterTouch = tickResetUsedFast = tickDodgeStarts = 0;
		tickDodgeSoonAfterTouch = tickTouchThenDodge = tickDodgeThenTouch = 0;
		tickPinches = tickGoodPinches = tickPinchTowardNet = tickTeamTouches = tickTeamPinches = 0;
		tickSqueezeTouches = tickSqueezePinches = tickJump1000 = tickJump2500 = 0;
		for (int k = 0; k < 6; k++) tickPinchSurf[k] = 0;
		tickPinchSpeedSum = tickPinchMaxSpeed = 0;
		tickTeamTouches4 = tickTeamPinches4 = tickSqzOwnPinches = tickSqzOwnGood = 0;
		for (int k = 0; k < 6; k++) tickSqzOwnSurf[k] = 0;
	}

	void Player::UpdateFromCar(Car* car, uint64_t tickCount, int tickSkip, const Action& prevAction, Player* prev) {

		this->prev = prev;
		if (prev)
			prev->prev = NULL;

		carId = car->id;
		team = car->team;
		*(CarState*)this = car->GetState();

		if (ballHitInfo.isValid) {
			ballTouchedStep = ballHitInfo.tickCountWhenHit >= (tickCount - tickSkip);
			ballTouchedTick = ballHitInfo.tickCountWhenHit == (tickCount - 1);
		} else {
			ballTouchedStep = ballTouchedTick = false;
		}

		this->prevAction = prevAction;
	}
}