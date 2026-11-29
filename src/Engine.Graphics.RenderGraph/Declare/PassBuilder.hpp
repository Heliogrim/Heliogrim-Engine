#pragma once

#include "Declaration.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	class PassBuilder;

	/** Record-time multiview: the body sets the mask per rendering, up to `maxViews` views. */
	struct ViewRange {
		u32 maxViews;
	};

	/**
	 * The version a write produced; `pass()` continues the builder chain of the writing pass.
	 */
	struct Written;

	/**
	 * Value handle on one declared pass; copies address the same pass.
	 */
	class PassBuilder {
	public:
		using this_type = PassBuilder;

	public:
		PassBuilder(ref<Declaration> declaration_, const PassHandle pass_) noexcept;

	private:
		ptr<Declaration> _declaration;
		PassHandle _pass;

	public:
		[[nodiscard]] PassHandle handle() const noexcept;

		ref<this_type> kind(const PassKind kind_);

		ref<this_type> effect(EffectRef effect_);

		/** Reads the version before this pass's own writes, else the latest declared so far. */
		ref<this_type> reads(
			const ResourceView view_,
			const AccessFlags access_,
			const std::source_location where_ = std::source_location::current()
		);

		ref<this_type> reads(
			const ResourceHandle handle_,
			const AccessFlags access_,
			const std::source_location where_ = std::source_location::current()
		);

		ref<this_type> reads(
			const Version version_,
			const AccessFlags access_,
			const std::source_location where_ = std::source_location::current()
		);

		Written writes(
			const ResourceView view_,
			const AccessFlags access_,
			const std::source_location where_ = std::source_location::current()
		);

		Written writes(
			const ResourceHandle handle_,
			const AccessFlags access_,
			const std::source_location where_ = std::source_location::current()
		);

		ref<this_type> bind(
			const StringView id_,
			const ResourceView view_,
			const std::source_location where_ = std::source_location::current()
		);

		ref<this_type> bind(
			const StringView id_,
			const ResourceHandle handle_,
			const std::source_location where_ = std::source_location::current()
		);

		ref<this_type> provides(const StringView id_);

		/** Policies other than `eEveryFrame` reject transient outputs: a skipped pass must leave valid content. */
		ref<this_type> runs(
			const RunPolicy policy_,
			const Opt<ResourceHandle> trigger_ = None,
			const std::source_location where_ = std::source_location::current()
		);

		ref<this_type> queueHint(const QueueHint hint_);

		/** Fixed view mask, bit i renders view i. */
		ref<this_type> views(const u32 mask_);

		ref<this_type> views(const ViewRange range_);

		ref<this_type> raster(accel::RasterState state_);

		ref<this_type> in(const SlotId slot_, const std::source_location where_ = std::source_location::current());

		ref<this_type> before(const SlotId slot_, const std::source_location where_ = std::source_location::current());

		ref<this_type> after(const SlotId slot_, const std::source_location where_ = std::source_location::current());

	private:
		[[nodiscard]] ref<DeclaredPass> declared() const noexcept;

		void rejectTransientOutput(ref<const DeclaredAccess> write_) const;
	};

	struct Written : Version {
		PassBuilder owner;

		[[nodiscard]] PassBuilder pass() const noexcept;
	};
}
