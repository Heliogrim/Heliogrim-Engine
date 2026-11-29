#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	struct FeatureId {
		StringView name;

		[[nodiscard]] bool operator==(ref<const FeatureId> other_) const noexcept = default;
	};

	/**
	 * Interns the name, so the returned id stays valid after the caller's characters are gone.
	 */
	[[nodiscard]] FeatureId feature(const StringView name_);
}

namespace std {
	template <>
	struct hash<::hg::engine::render::graph::FeatureId> {
		[[nodiscard]] size_t operator()(::hg::ref<const ::hg::engine::render::graph::FeatureId> val_) const noexcept {
			return hash<::hg::StringView> {}(val_.name);
		}
	};
}
