#include "SignalRules.h"
#include "Logger.h"
#include "cIGZLua5.h"
#include "cIGZLua5Thread.h"
#include "cISC4AdvisorSystem.h"
#include "cISC4City.h"
#include "cISCLua.h"
#include <set>

namespace
{
	constexpr const char* tableName = "rail_signals";
	constexpr int mostPictures = 7;  // the game has no more states for a prop

	std::set<std::string> sLoggedRules;

	// The scripts of the advisors run here. The game loads them from all packages.
	cIGZLua5Thread* getLua(cISC4City& city) {
		auto* advisorSystem = city.GetAdvisorSystem();
		auto* context = advisorSystem ? advisorSystem->GetScriptingContext() : nullptr;
		auto* lua = context ? context->AsIGZLua5() : nullptr;
		return lua ? lua->AsIGZLua5Thread() : nullptr;
	}

	void setField(cIGZLua5Thread& lua, const char* name, double value) {
		lua.PushString(name);
		lua.PushNumber(value);
		lua.RawSet(-3);
	}

	std::optional<int> toPicture(cIGZLua5Thread& lua) {
		if (lua.Type(-1) == cIGZLua5Thread::LuaTypeNumber) {
			const double number = lua.ToNumber(-1);
			for (int picture = 1; picture <= mostPictures; picture++) {
				if (number == picture) {
					return picture;
				}
			}
			return std::nullopt;
		}
		const char* text = lua.Type(-1) == cIGZLua5Thread::LuaTypeString ? lua.ToString(-1) : nullptr;
		const std::string result = text ? text : "";
		if (result == "off") {
			return 0;
		} else if (result == "red") {
			return 1;
		} else if (result == "yellow") {
			return 2;
		} else if (result == "green") {
			return 3;
		}
		return std::nullopt;
	}

	// Leaves values on the stack.
	std::optional<int> callRule(cIGZLua5Thread& lua, const std::string& name, const SignalRules::Input& input, int maxPicture, std::string& error) {
		lua.GetGlobal(tableName);
		if (lua.Type(-1) != cIGZLua5Thread::LuaTypeTable) {
			error = "no package has this rule";
			return std::nullopt;
		}
		lua.PushString(name.c_str());
		lua.RawGet(-2);
		if (lua.Type(-1) != cIGZLua5Thread::LuaTypeFunction) {
			error = "no package has this rule";
			return std::nullopt;
		}
		lua.PushNewTable();
		setField(lua, "free", input.free);
		setField(lua, "value", input.value);
		setField(lua, "next_value", input.nextValue);
		lua.PushString("approach");
		lua.PushBoolean(input.approach);
		lua.RawSet(-3);
		if (lua.CallProtected(1, 1, 0, false) != 0) {
			const char* text = lua.ToString(-1);
			error = text ? text : "unknown error";
			error = error.substr(0, error.find('\n'));  // the call stack follows
			return std::nullopt;
		}
		const auto picture = toPicture(lua);
		if (!picture) {
			error = "it must return \"off\", \"red\", \"yellow\", \"green\" or a whole number from 1 to 7";
		} else if (*picture > maxPicture) {
			error = "it returned " + std::to_string(*picture) + ", but this prop has effects only for 1 to " + std::to_string(maxPicture);
			return std::nullopt;
		}
		return picture;
	}
}

std::optional<int> SignalRules::Call(cISC4City& city, const std::string& name, const Input& input, int maxPicture) {
	std::string error = "the scripts of the city are not available";
	std::optional<int> picture;
	if (auto* lua = getLua(city)) {
		const int top = lua->GetTop();
		picture = callRule(*lua, name, input, maxPicture, error);
		lua->SetTop(top);
	}
	if (!picture && sLoggedRules.insert(name).second) {
		auto& logger = Logger::GetInstance();
		logger.WriteLineFormatted(LogLevel::Error, "A railway signal shows its standard aspect, because its rule \"%s\" failed: %s", name.c_str(), error.c_str());
		logger.Flush();
	}
	return picture;
}

void SignalRules::ForgetLoggedErrors() {
	sLoggedRules.clear();
}
