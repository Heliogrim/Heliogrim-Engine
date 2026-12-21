#pragma once

#include "Atom.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets.Type;
import Engine.Reflow;
#endif

namespace hg::engine::reflow {
	class Font;
}

namespace hg::engine::reflow::uikit {
	class Text :
		public InheritMeta<Text, LeafWidget>,
		public Atom<TextDataAttributes, BoxLayoutAttributes, TextStyleAttributes> {
	public:
		using this_type = Text;

	public:
		Text();

		Text(mref<ReflowClassList> classList_, mref<SharedPtr<Widget>> parent_);

		~Text() override;

	public:
		/**
		 * When set, the text style resolves with this widget's states merged in. The host calls onStyleStatesChanged itself.
		 */
		wptr<const Widget> stateHost {};

	public:
		[[nodiscard]] string getTag() const noexcept override;

	public:
		[[nodiscard]] string getText() const noexcept;

		void setText(cref<string> text_);

	private:
		mutable struct TextMeasureCache {
			std::uintptr_t textRef;
			size_t textHash;
			std::uintptr_t fontRef;
			f32 fontSizeRef;
			f32 lineSizeRef;
			f32 chunkLimitRef;

			f32 minExtend;
			f32 freeExtend;
			f32 chunkSum;
		} _measureCache;

		[[nodiscard]] bool isBreakPoint(char ch_) const noexcept;

		[[nodiscard]] math::fvec2 measure1DimText(ref<const reflow::Font> font_) const;

		[[nodiscard]] f32 measure1CrossDimChunked(ref<const reflow::Font> font_, f32 chunkLimit_) const;

	public:
		void onAttachDataWatcher(ref<DataWatcher> watcher_) override;

		void onDetachDataWatcher(ref<DataWatcher> watcher_) override;

	public:
		void render(const ptr<ReflowCommandBuffer> cmd_) override;

	public:
		void onStyleStatesChanged() override;

		void cascadeContextChange(bool invalidate_) override;

		PrefetchSizing prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const override;

		PassPrefetchSizing passPrefetchSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) const override;

		math::fvec2 getGrowFactor() const noexcept override;

		math::fvec2 getShrinkFactor() const noexcept override;

	private:
		void resolveTextStyle();

	public:
		[[nodiscard]] static f32 verticalAlignOffset(const TextAlign align_, const f32 space_, const f32 content_) noexcept;

		[[nodiscard]] static f32 descenderOverflow(
			const f32 space_,
			const f32 alignVertical_,
			const f32 lastBaseline_,
			const f32 descent_
		) noexcept;
	};
}
