#pragma once

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "RouterFixture.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace ReflowModule {
	using namespace hg;

	/**
	 * A slider under a theme: a track of 112 x 28 with handles of 12 px, so 1 px is 0.01 of the travel.
	 * Sent is what the listener of a suite notes, with a member phase.
	 */
	template <class Sent>
	class SliderFixture :
		public RouterFixture {
	public:
		sptr<engine::reflow::uikit::ThemeProvider> provider = make_sptr<engine::reflow::uikit::ThemeProvider>();
		Vector<Sent> sent {};
		// Filled by a test, run by the listener
		std::function<void(engine::reflow::InputChangePhase)> then {};

		// The track the pointer acts on
		[[nodiscard]] virtual sptr<engine::reflow::uikit::SliderTrack> sliderTrack() const = 0;

		[[nodiscard]] static engine::reflow::theming::ComponentStyle sized(const f32 width_, const f32 height_) {

			using namespace engine::reflow;

			auto style = theming::ComponentStyle {};
			style.box.with<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, width_ });
			style.box.with<attr::BoxLayout::maxWidth>(ReflowUnit { ReflowUnitType::eAbsolute, width_ });
			style.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, height_ });
			style.box.with<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, height_ });
			return style;
		}

		[[nodiscard]] static engine::reflow::theming::ComponentStyle handleStyle() {

			using namespace engine::reflow;

			auto style = theming::ComponentStyle {};
			style.box.with<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 12.F });
			style.box.with<attr::BoxLayout::maxWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 12.F });
			style.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, 16.F });
			return style;
		}

		[[nodiscard]] static engine::reflow::theming::Theme sliderTheme(
			const f32 width_ = 112.F,
			const f32 padding_ = 0.F
		) {

			using namespace engine::reflow;
			using engine::reflow::uikit::UikitComponentNames;

			auto track = sized(width_, 28.F);
			track.box.with<attr::BoxLayout::padding>(math::vec4 { padding_, 0.F, padding_, 0.F });

			auto theme = theming::Theme {};
			theme.addComponentStyle(UikitComponentNames::sliderTrack, ::hg::move(track));
			theme.addComponentStyle(UikitComponentNames::sliderHandle, handleStyle());
			// A mixed handle swaps the component, its size stays
			theme.addComponentStyle(UikitComponentNames::sliderHandleMixed, handleStyle());
			return theme;
		}

		// For a test which is not interested in the state of the track itself
		[[nodiscard]] static std::function<bool()> trackDisabled(sptr<engine::reflow::uikit::SliderTrack> track_) {
			return [track = ::hg::move(track_)] {
				return static_cast<bool>(track->styleStates() & engine::reflow::InteractiveStateFlagBits::eDisable);
			};
		}

		void useTheme(engine::reflow::theming::Theme theme_) {
			auto themes = Vector<engine::reflow::theming::Theme> {};
			themes.emplace_back(::hg::move(theme_));
			provider->setProviderThemes(::hg::move(themes));
		}

		void mountThemed(sptr<engine::reflow::Widget> content_, engine::reflow::theming::Theme theme_) {
			provider->setChild(::hg::move(content_));
			useTheme(::hg::move(theme_));
			provider->cascadeContextChange(false);
			mount(provider);
			tick(window);
		}

		// The pointer over the handle centre at a position, moved by offset_ px, for a track without padding
		[[nodiscard]] s32 xAt(const f64 position_, const s32 offset_ = 0) const {
			const auto offset = sliderTrack()->getLayoutState().layoutOffset;
			return static_cast<s32>(offset.x) + 6 + static_cast<s32>(100. * position_ + 0.5) + offset_;
		}

		[[nodiscard]] s32 midY() const {
			return static_cast<s32>(sliderTrack()->getLayoutState().layoutOffset.y) + 14;
		}

		void pressAt(const s32 x_) {
			::hg::discard = mouse(x_, midY(), true, ::hg::engine::input::mouse::left);
		}

		void dragAt(const s32 x_, const u16 modifier_ = 0u) {
			::hg::discard = move(
				static_cast<float>(x_),
				static_cast<float>(midY()),
				::hg::engine::input::mouse::left,
				modifier_
			);
		}

		void releaseAt(const s32 x_) {
			::hg::discard = mouse(x_, midY(), false, ::hg::engine::input::mouse::left);
		}

		void press(const f64 position_, const s32 offset_ = 0) {
			pressAt(xAt(position_, offset_));
		}

		void drag(const f64 position_, const s32 offset_ = 0) {
			dragAt(xAt(position_, offset_));
		}

		void release(const f64 position_, const s32 offset_ = 0) {
			releaseAt(xAt(position_, offset_));
		}

		void tap(const u32 keycode_, const u16 modifier_ = 0u) {
			::hg::discard = key(keycode_, modifier_);
			tick(window);
		}

		[[nodiscard]] s32 count(const engine::reflow::InputChangePhase phase_) const {
			return static_cast<s32>(std::ranges::count(sent, phase_, &Sent::phase));
		}
	};
}
