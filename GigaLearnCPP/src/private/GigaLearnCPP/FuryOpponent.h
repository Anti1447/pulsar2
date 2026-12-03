#pragma once
#include "ExternalOpponent.h"
#include "Util/Models.h"

#include <array>
#include <memory>

namespace GGLFury { class FuryOBSPadded200B; }

namespace GGL {

	// Fury 200B by HappyBavarian07 (https://github.com/HappyBavarian07/FuryBotpack), MIT: its own observation and kickoff code (Fury/),
	// its 380-row action table, and the shipped POLICY.lt / SHARED_HEAD.lt (shared head 1536x2, policy 1024x3, ReLU + LayerNorm, no mask).
	// Trained at 8 ticks with a 7-tick delay: wrap it in DecimatedOpponent. Answers through `rawActions`.
	// Boost pad timers are the sim's remaining cooldown (what it trained on); the packaged RLBot client passes the game's packet timer.
	// Tried both on 2026-11-30 (128 games each against Nexto and Ripple): win rates 77/68% against 82/69%, no clear difference.
	class FuryOpponent : public ExternalOpponent {
	public:
		static constexpr int OBS = 318;
		using Row8 = std::array<float, 8>;

		FuryOpponent(const std::string& modelFolder, torch::Device device);
		~FuryOpponent() override;

		int MaxTeamSize() const override { return 3; }
		void BeginServe(int numPlayers) override;
		void Act(const std::vector<RLGC::GameState>& states, const std::vector<bool>& isOld,
			const std::vector<uint8_t>& prevArenaTerminals, std::vector<int>& outActionIdx) override;

		const std::vector<Row8>& Table() const { return table; }

	private:
		torch::Device device;
		ModelSet models;
		std::vector<Row8> table;
		std::vector<std::unique_ptr<GGLFury::FuryOBSPadded200B>> builders; // per arena
		std::vector<Row8> prev;                                            // per global player
		std::vector<uint8_t> started;                                      // per arena
	};
}
