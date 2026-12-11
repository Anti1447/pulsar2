// 2026-12-10: the flip-reset-ready reset slice = AirPlayState(900, 1, 1500, 3000, 0). Every reset must give one airborne car per team with its jump spent.
#include "TestFramework.h"
#include <RLGymCPP/StateSetters/AirPlayState.h>
using namespace RLGC;

TEST(FlipResetReadySlice_always_gives_a_flip_spent_airborne_car) {
	static bool init = false;
	if (!init) { RocketSim::Init("build/collision_meshes", true); init = true; }
	Arena* arena = Arena::Create(GameMode::SOCCAR);
	for (int i = 0; i < 2; i++) arena->AddCar(i ? Team::ORANGE : Team::BLUE);
	AirPlayState setter(900, 1.f, 1500, 3000, 0.f);
	int ready = 0;
	for (int n = 0; n < 500; n++) {
		setter.ResetArena(arena);
		for (Car* car : arena->_cars) {
			const CarState cs = car->GetState();
			ready += !cs.isOnGround && cs.hasJumped && cs.pos.z > 300 && (arena->ball->GetState().pos - cs.pos).Length() < 600;
		}
	}
	CHECK_EQ(ready, 1000);
	delete arena;
}
