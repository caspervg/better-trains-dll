#pragma once
#include <cstdint>
#include <optional>
#include <string>

class cISC4City;

// Calls the Lua functions of the global table rail_signals. Any package can add functions to it.
namespace SignalRules
{
	// What a rule gets as fields of its argument.
	struct Input {
		int free = 0;
		uint32_t value = 0;
		uint32_t nextValue = 0;
		bool approach = false;
		bool operator==(const Input&) const = default;
	};

	// The result is a picture of the prop: 1 to maxPicture, or 0 for no lamps. It is empty if the rule failed, and the log file says why.
	std::optional<int> Call(cISC4City& city, const std::string& name, const Input& input, int maxPicture);
	void ForgetLoggedErrors();
}
