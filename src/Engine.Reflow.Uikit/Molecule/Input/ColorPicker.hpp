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
	class InputText;
	class SegmentGroup;
	class SliderField;
	class SliderTrack;
	class Text;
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
		// The picked colour as "#RRGGBB"
		SharedPtr<InputText> _hexField;
		// Its temperature as "5600 K", empty away from the curve
		SharedPtr<InputText> _kelvinField;
		// Holds _messageLine while a field has a message
		SharedPtr<VerticalLayout> _messageSlot;
		SharedPtr<Text> _message;
		SharedPtr<Widget> _messageLine;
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

		[[nodiscard]] SharedPtr<InputText> hexField() const noexcept;

		[[nodiscard]] SharedPtr<InputText> kelvinField() const noexcept;

		// The part which takes the focus first, null while its page is not built
		[[nodiscard]] SharedPtr<Widget> entry() const noexcept;

		/** Focuses entry(), in a later tick if its page is not there yet. */
		void focusEntry();

		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

		// A part is held, scrubbed or has text which is not applied
		[[nodiscard]] bool isEditing() const noexcept override;

		/** Cancels a drag, applies valid text and drops invalid text. */
		void settleEdit() override;

		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<InputChangeEvent> listenFn_);

	public:
		EventReply invokeOnPreviewMouseButtonDown(ref<const MouseEvent> event_) override;

		// A press which no part takes leaves the focus in the picker
		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		// Enter commits and Escape cancels the picker, unless a part has something of its own to end
		EventReply invokeOnPreviewKeyDown(ref<const KeyboardEvent> event_) override;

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

		// What was typed, before a press on a part of the shown page acts
		void commitTyped();

		void onAreaMove(const ColorPickerTab tab_, const math::dvec2 position_, const InputChangePhase phase_);

		void onBarMove(const ColorPickerTab tab_, const f64 position_, const InputChangePhase phase_);

		// A key on a bar, which leaves the handle to its owner
		void keyBar(const ColorPickerTab tab_, const f64 position_);

		void onSliderField(const u32 index_, const InputChangePhase phase_);

		void onNumber(const u32 index_, const InputChangePhase phase_);

		void onRecent(const u32 index_, ref<const math::dvec3> color_);

		void onHex();

		void onKelvin();

		void change(const ptr<const Widget> part_, const InputChangePhase phase_, FnRef<void()> apply_);

		// A track or the area is held
		[[nodiscard]] bool isHeld() const noexcept;

		// Shows the picked colour in every built part but skip_
		void writeParts(const ptr<const Widget> skip_);

		// The hex and the Kelvin text
		void writeTexts();

		void writeRecents();

		// The first of hex, Kelvin and the numbers of the shown page which is not empty
		[[nodiscard]] StringView wantedMessage() const noexcept;

		[[nodiscard]] bool showsMessage() const noexcept;

		void writeMessage();

		void emit(const InputChangePhase phase_);
	};

	[[nodiscard]] extern SharedPtr<ColorPicker> makeColorPicker(ColorPickerOptions options_ = {});
}
