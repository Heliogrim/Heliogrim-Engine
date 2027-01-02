#pragma once

#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class Surface;

	/**
	 * A colour field, drawn as the sRGB bytes of its linear colour, so it equals the hex. Without a colour it is an
	 * empty well. With a handler it is a button.
	 */
	class ColorSwatch :
		public InheritMeta<ColorSwatch, Stack> {
	private:
		friend SharedPtr<ColorSwatch> makeColorSwatch(const StringView component_);

	public:
		using this_type = ColorSwatch;

	public:
		explicit ColorSwatch(const StringView component_);

		~ColorSwatch() override;

	private:
		String _component;
		Opt<math::dvec3> _color;
		SharedPtr<Surface> _surface;

	public:
		std::function<void(ref<const math::dvec3> linear_)> onPick;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		void setColor(ref<const Opt<math::dvec3>> linear_);

		[[nodiscard]] Opt<math::dvec3> color() const noexcept;

	public:
		void onStyleStatesChanged() override;

	public:
		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

	private:
		void build();

		void paint();

		[[nodiscard]] bool isPickable() const noexcept;

		void pick();
	};

	[[nodiscard]] extern SharedPtr<ColorSwatch> makeColorSwatch(const StringView component_);

}
