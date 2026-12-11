#pragma once

#include "StateSetter.h"

#include "../Math.h"

namespace RLGC {
	// Combine state setters with weights
	// On env reset, one of the child state setters will be chosen at random, weighted by their corresponding weight
	class CombinedState : public StateSetter {
	private:
		std::vector<StateSetter*> setters = {};
		std::vector<float> cumulativeWeights = {};
		float totalWeight;

	public:
		// 2026-12-07 per-slice telemetry (measurement only): the child chosen at the last reset, and optional display names.
		// One CombinedState per arena, so lastChoice is that arena's current episode. Read by StepCallback ("Slice <name>/...").
		int lastChoice = -1;
		std::vector<std::string> names;
		CombinedState* WithNames(std::vector<std::string> n) { names = std::move(n); return this; }
		std::string ChoiceName(int i) const {
			if (i >= 0 && i < (int)names.size() && !names[i].empty()) return names[i];
			return "Slice" + std::to_string(i);
		}
		int NumChoices() const { return (int)setters.size(); }

		CombinedState(const std::vector<std::pair<StateSetter*, float>>& setters) {

			RG_ASSERT(!setters.empty());

			totalWeight = 0;
			for (auto& pair : setters) {
				this->setters.push_back(pair.first);

				if (pair.second < 0 || isnan(pair.second) || isinf(pair.second)) {
					RG_ERR_CLOSE("CombinedState: State setter \"" << typeid(*pair.first).name() << "\" has a negative or invalid weight of " << pair.second);
				}

				totalWeight += pair.second;
				cumulativeWeights.push_back(totalWeight);
			}
		}

		void ResetArena(Arena* arena) override {
			float f = RocketSim::Math::RandFloat(0, totalWeight);

			for (int i = 0; i < setters.size(); i++) {
				if (f <= cumulativeWeights[i]) {
					lastChoice = i;
					setters[i]->ResetArena(arena);
					return;
				}
			}

			RG_ERR_CLOSE("CombinedState ran out of setters before the matching cumulative weight was found (this should never happen)");
		}
	};
}