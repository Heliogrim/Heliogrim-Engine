#pragma once

#include "Declaration.hpp"
#include "GroupBuilder.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	class SlotBuilder {
	public:
		using this_type = SlotBuilder;

	public:
		SlotBuilder(ref<Declaration> declaration_, const SlotId slot_) noexcept;

	private:
		ptr<Declaration> _declaration;
		SlotId _slot;

	public:
		/** One handle per call: a variadic pack cannot take the defaulted `source_location`. */
		ref<this_type> contributes(const ResourceHandle handle_, const std::source_location where_ = std::source_location::current()) {
			_declaration->contributions.push_back(DeclaredContribution { _slot, handle_, where_ });
			return *this;
		}
	};

	/**
	 * The top-level scope an `EffectBlock` declares into.
	 */
	class BlockBuilder :
		public GroupBuilder {
	public:
		using this_type = BlockBuilder;

	public:
		explicit BlockBuilder(ref<Declaration> declaration_);

		~BlockBuilder();

	public:
		template <std::convertible_to<FeatureId>... Features_>
		void provides(Features_... features_) {
			(_declaration->provides.push_back(features_), ...);
		}

		template <std::convertible_to<FeatureId>... Features_>
		void requires_(Features_... features_) {
			(_declaration->requires_.push_back(features_), ...);
		}

		/** Whether the compiled settings present the target; part of the graph key, so a block may branch its declaration on it. */
		[[nodiscard]] bool presentsTarget() const noexcept {
			return _declaration->presentTarget;
		}

		[[nodiscard]] ResourceHandle import(
			const StringView name_,
			ResourceDesc desc_,
			RestingState resting_,
			const std::source_location where_ = std::source_location::current()
		);

		/** Last frame's final version of a history resource; other lifetimes record a diagnostic. */
		[[nodiscard]] Version previous(const ResourceHandle handle_, const std::source_location where_ = std::source_location::current());

		void hostTask(
			const StringView name_,
			Vector<ResourceHandle> writes_,
			const std::source_location where_ = std::source_location::current()
		);

		[[nodiscard]] SlotBuilder slot(const SlotId slot_);
	};
}
