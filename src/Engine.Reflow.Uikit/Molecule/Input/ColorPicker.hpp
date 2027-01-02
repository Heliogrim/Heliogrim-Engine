#pragma once

#include "ColorPickerOptions.hpp"
#include "ColorPickerTab.hpp"
#include "PickedColor.hpp"
#include "RecentColors.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class ColorArea;
	class ColorSwatch;
	class InputFloat;
	class SegmentGroup;
	class SliderField;
	class SliderTrack;
	class VerticalLayout;

	/**
	 * Picks a linear colour, 0..1, with a colour area, a bar and tabs. Every change by the user sends eLive.
	 * Disabling and read-only do not reach the parts, the owner closes the picker instead.
	 */
	class ColorPicker :
		public InheritMeta<ColorPicker, engine::reflow::Input<math::dvec3>> {
	private:
		friend SharedPtr<ColorPicker> makeColorPicker(ColorPickerOptions);

	public:
		using this_type = ColorPicker;
		using value_type = math::dvec3;

	private:
		// Built at the first show of its tab
		struct Page {
			SharedPtr<ColorArea> area {};
			SharedPtr<SliderTrack> bar {};
			// R, G and B, each the owner of one of numbers
			std::array<SharedPtr<SliderField>, 3uz> sliders {};
			// R, G, B or H, S, V
			std::array<SharedPtr<InputFloat>, 3uz> numbers {};
		};

	public:
		ColorPicker(mref<SharedPtr<Widget>> content_, ColorPickerOptions options_);

		~ColorPicker() override;

	private:
		ColorPickerOptions _options;
		PickedColor _picked;
		math::dvec3 _before;
		// The colour of the first eLive of a part, which its eCancel puts back
		Opt<PickedColor> _kept;
		// The part which _kept belongs to
		ptr<const Widget> _keptBy;
		Signal<ColorPickerTab> _tab;
		SharedPtr<SegmentGroup> _tabs;
		// Indexed by ColorPickerTab
		std::array<Page, 3uz> _pages;
		SharedPtr<ColorSwatch> _beforeSwatch;
		SharedPtr<ColorSwatch> _nowSwatch;
		std::array<SharedPtr<ColorSwatch>, RecentColors::capacity> _recentSwatches;
		// The revision of the recent colours which the swatches show
		u32 _recentRevision;
		bool _focusWaits;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] math::dvec3 value() const noexcept override;

		/** A new colour, also as the one before, without an event. */
		void open(ref<const math::dvec3> linear_);

		/** Cancels a drag first. */
		void setTab(const ColorPickerTab tab_);

		[[nodiscard]] ColorPickerTab tab() const noexcept;

		// Of the page of the current tab, null while it is not built and in RGB
		[[nodiscard]] SharedPtr<ColorArea> area() const noexcept;

		[[nodiscard]] SharedPtr<SliderTrack> bar() const noexcept;

		// R, G, B or H, S, V of the current tab, null while it is not built and in Temperature
		[[nodiscard]] SharedPtr<InputFloat> number(const u32 index_) const noexcept;

		[[nodiscard]] SharedPtr<ColorSwatch> before() const noexcept;

		[[nodiscard]] SharedPtr<ColorSwatch> now() const noexcept;

		[[nodiscard]] ref<const std::array<SharedPtr<ColorSwatch>, RecentColors::capacity>> recents() const noexcept;

		// The part which takes the focus first, null while its page is not built
		[[nodiscard]] SharedPtr<Widget> entry() const noexcept;

		/** Focuses entry(), in a later tick if its page is not there yet. */
		void focusEntry();

		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<InputChangeEvent> listenFn_);

	public:
		EventReply invokeOnPreviewMouseButtonDown(ref<const MouseEvent> event_) override;

	private:
		void build(mref<SharedPtr<Widget>> layout_);

		[[nodiscard]] SharedPtr<Widget> buildPage(const ColorPickerTab tab_);

		// R, G and B, one above the other
		void buildSliders(ref<const SharedPtr<VerticalLayout>> layout_);

		// H, S and V in one row
		void buildNumbers(ref<const SharedPtr<VerticalLayout>> layout_);

		// Before and now, the recent colours and the eyedropper, below every page
		[[nodiscard]] SharedPtr<Widget> buildFooter();

		// Waits for the next tick while entry() is not there
		void focusNow();

		void onAreaMove(const ColorPickerTab tab_, const math::dvec2 position_, const InputChangePhase phase_);

		void onBarMove(const ColorPickerTab tab_, const f64 position_, const InputChangePhase phase_);

		// A key on a bar, which leaves the handle to its owner
		void keyBar(const ColorPickerTab tab_, const f64 position_);

		void onSliderField(const u32 index_, const InputChangePhase phase_);

		void onNumber(const u32 index_, const InputChangePhase phase_);

		void onRecent(const u32 index_, ref<const math::dvec3> color_);

		void change(const ptr<const Widget> part_, const InputChangePhase phase_, FnRef<void()> apply_);

		void cancelParts();

		// Shows the picked colour in every built part but skip_
		void writeParts(const ptr<const Widget> skip_);

		void writeRecents();

		void emit(const InputChangePhase phase_);
	};

	[[nodiscard]] extern SharedPtr<ColorPicker> makeColorPicker(ColorPickerOptions options_ = {});
}
