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

	std::optional<int> toAspect(cIGZLua5Thread& lua) {
		const char* text = lua.Type(-1) == cIGZLua5Thread::LuaTypeString ? lua.ToString(-1) : nullptr;
		const std::string result = text ? text : "";
		if (result == "red") {
			return 0;
		} else if (result == "yellow") {
			return 1;
		} else if (result == "green") {
			return 2;
		}
		return std::nullopt;
	}

	// Leaves values on the stack.
	std::optional<int> callRule(cIGZLua5Thread& lua, const std::string& name, const SignalRules::Input& input, std::string& error) {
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
		const auto aspect = toAspect(lua);
		if (!aspect) {
			error = "it must return \"red\", \"yellow\" or \"green\"";
		}
		return aspect;
	}
}

std::optional<int> SignalRules::Call(cISC4City& city, const std::string& name, const Input& input) {
	std::string error = "the scripts of the city are not available";
	std::optional<int> aspect;
	if (auto* lua = getLua(city)) {
		const int top = lua->GetTop();
		aspect = callRule(*lua, name, input, error);
		lua->SetTop(top);
	}
	if (!aspect && sLoggedRules.insert(name).second) {
		auto& logger = Logger::GetInstance();
		logger.WriteLineFormatted(LogLevel::Error, "Railway signals with the rule \"%s\" show the standard aspects, because the rule failed: %s", name.c_str(), error.c_str());
		logger.Flush();
	}
	return aspect;
}

void SignalRules::ForgetLoggedErrors() {
	sLoggedRules.clear();
}
