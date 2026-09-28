#pragma once
#include <functional>
#include <memory>
#include <type_traits>
#include "cIGZPersistResourceKeyList.h"
#include "cISCPropertyHolder.h"

namespace PropertyUtil {

	template<class F>
	concept PersistResourceKeyCallback = std::invocable<F&, const cGZPersistResourceKey&>;

	// wraps `EnumKeys` for use with lambda functions
	template<PersistResourceKeyCallback F>
	void EnumKeysWith(const cIGZPersistResourceKeyList &resources, F&& callback)
	{
		using Fn = std::remove_reference_t<F>;
		auto thunk = [](const auto& tgi, void* context) {
			auto* fn = static_cast<Fn*>(context);
			std::invoke(*fn, tgi);
		};
		auto& fn = callback;
		return resources.EnumKeys(thunk, std::addressof(fn));
	}

	template<class F>
	concept PropertyCallback = std::invocable<F&, cISCProperty*>;

	// wraps `EnumProperties` for use with lambda functions
	template<PropertyCallback F>
	bool EnumPropertiesWith(const cISCPropertyHolder& propHolder, F&& callback)
	{
		using Fn = std::remove_reference_t<F>;
		auto thunk = [](cISCProperty* property, void* context) {
			auto* fn = static_cast<Fn*>(context);
			std::invoke(*fn, property);
		};
		auto& fn = callback;
		return propHolder.EnumProperties(thunk, std::addressof(fn));
	}

}
