#pragma once
#include "ExternalOpponent.h"
#include "Util/Models.h"

#include <array>
#include <memory>

namespace GGL {

	// Megabyte by SubparNova (https://github.com/SubparN0va/ByteBotpack, commit c13cf55, MIT): its own 233-float observation (ByteObs, 3 players per side,
	// the legacy boost-pad timer orientation its policy was trained with, random slot order for teammates and opponents), its 90-row action table with
	// ByteAction's masks, and the shipped POLICY.lt / SHARED_HEAD.lt (shared head 1024x2, policy 1024,1024,512,512, ReLU + LayerNorm).
	// Trained at 8 ticks with a 7-tick delay: wrap it in DecimatedOpponent. Plays argmax (the full-strength profile samples nothing and has no scripted kickoff).
	// Answers through `rawActions`.
	class MegabyteOpponent : public ExternalOpponent {
	public:
		static constexpr int OBS = 233;
		using Row8 = std::array<float, 8>;

		MegabyteOpponent(const std::string& modelFolder, torch::Device device);
		~MegabyteOpponent() override;

		int MaxTeamSize() const override { return 3; }
		void BeginServe(int numPlayers) override;
		void Act(const std::vector<RLGC::GameState>& states, const std::vector<bool>& isOld,
			const std::vector<uint8_t>& prevArenaTerminals, std::vector<int>& outActionIdx) override;

		const std::vector<Row8>& Table() const { return table; }
		// the observation for one player, exposed for tests
		static void BuildObs(const RLGC::Player& player, const RLGC::GameState& state, std::vector<float>& out, uint64_t shuffleSeed);
		// ByteAction's mask for one player, exposed for tests
		std::vector<uint8_t> Mask(const RLGC::Player& player) const;

	private:
		torch::Device device;
		ModelSet models;
		std::vector<Row8> table;
		std::vector<uint8_t> groundMask, airMask, jumpMask, boostMask;
		size_t numGround = 0;
		std::vector<Row8> prev; // per global player
		uint64_t calls = 0;
	};
}
