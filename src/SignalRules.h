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

	// The result is 0 to 2 for red, yellow and green. It is empty if the rule failed, and the log file says why.
	std::optional<int> Call(cISC4City& city, const std::string& name, const Input& input);
	void ForgetLoggedErrors();
}
