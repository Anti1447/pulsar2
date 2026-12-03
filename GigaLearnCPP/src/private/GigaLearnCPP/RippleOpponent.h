#pragma once
#include "ExternalOpponent.h"

#include <RLGymCPP/Gamestates/BallPredictor.h>
#include <torch/script.h>

#include <array>
#include <memory>

namespace GGL {

	// Ripple v1.1 by Rolv (https://github.com/Rolv-Arild/Ripple-RLBot, commit 7ca4273), CC BY-NC-SA 4.0: a C++ port of its
	// observation builder (src/obs.py), action table and six-slot action queue (src/act.py) and of its runtime order (src/bot.py).
	// The model file is made from the shipped ONNX by tools/convert_ripple.py. Ripple's quirks are copied as they are (self flip
	// direction is not mirrored, timers are estimated from its own actions), because it was trained with them.
	//
	// It decides every 4 ticks and its action takes effect six decisions later (its built-in reaction time), so the env MUST run
	// tickSkip 4 and it must not be wrapped in DecimatedOpponent. Its 276 actions include half throttle and steer, which the
	// DefaultAction table lacks: it answers through `rawActions` (see ExternalOpponent), not through outActionIdx.
	//
	// Selection: temperature <= 0 = argmax, except kickoffs (ball on the centre spot), which are sampled as the original does by
	// default; > 0 = sample. The original's adaptive bandit between four selection modes is not ported.
	class RippleOpponent : public ExternalOpponent {
	public:
		static constexpr int PLAYERS = 6, MAIN_W = 32, OTHER_W = 21, BALLS = 6, QUEUE = 6, PADS = 34;
		static constexpr int PRED_TICKS = (BALLS - 1) * 120;
		using Row8 = std::array<float, 8>;

		struct Obs { // one controlled player, as the net takes it
			float main[MAIN_W];
			float others[PLAYERS - 1][OTHER_W];
			float ball[BALLS][9];
			float actions[QUEUE][8];
			float boosts[PADS][5];
		};

		RippleOpponent(const std::string& modelPath, torch::Device device); // an empty path = no model (observation tests only)

		int MaxTeamSize() const override { return 3; }
		void BeginServe(int numPlayers) override;
		void Act(const std::vector<RLGC::GameState>& states, const std::vector<bool>& isOld,
			const std::vector<uint8_t>& prevArenaTerminals, std::vector<int>& outActionIdx) override;

		// The two halves of a decision for one arena (Act uses them; the parity test drives them with recorded action choices).
		// `controlled` = player indices in gs.players that this bot drives. `out` gets one Obs per controlled player.
		void Observe(int arena, const RLGC::GameState& gs, const std::vector<int>& controlled, bool fresh, Obs* out);
		// Queues the chosen action of controlled player number `view` and returns the action to apply now
		Row8 Choose(int arena, int view, int actionIdx);

		const std::vector<Row8>& Table() const { return table; }

	private:
		struct PlayerMemory { // indexed by player index in the arena
			int boostTime = 0, jumpTime = 0, airTime = 0, flipTime = 0;
			float handbrake = 0, flipDir[2] = {};
			bool prevOnGround = false, isJumping = false, hasJumped = false, hasDoubleJumped = false, hasFlipped = false;
			float demoTimer = 0;
			Row8 prevPrev = {};
		};
		struct ArenaMemory {
			bool ready = false;
			std::vector<int> controlled;
			std::vector<std::array<Row8, QUEUE>> queue; // per controlled player, newest first; NaN = unknown after a reset
			std::vector<Row8> current;                  // the action returned last, per controlled player
			std::vector<PlayerMemory> players;
			float padTimers[PADS] = {};
			std::unique_ptr<RLGC::BallPredictor> predictor;
		};

		torch::jit::script::Module model;
		torch::Device device;
		bool hasModel = false;
		std::vector<Row8> table;
		std::vector<ArenaMemory> arenas;

		void Reset(ArenaMemory& m, const RLGC::GameState& gs, const std::vector<int>& controlled);
		void UpdateTimers(ArenaMemory& m, const RLGC::GameState& gs);
	};
}
