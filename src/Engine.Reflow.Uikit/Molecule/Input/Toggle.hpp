#pragma once

#include "../Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class Surface;
	class HorizontalLayout;

	/**
	 * Track with a knob; click and Space flip it, the knob sits left when off and right when on. Mixed shows a thin line
	 * in the middle and goes to on, blank shows no knob.
	 */
	class Toggle :
		public InheritMeta<Toggle, Stack> {
	private:
		friend SharedPtr<Toggle> makeToggle(bool);

	public:
		using this_type = Toggle;

	public:
		explicit Toggle(const bool on_);

		~Toggle() override;

	public:
		std::function<void(bool)> onChange;

	private:
		bool _on;
		bool _mixed;
		bool _blank;
		SharedPtr<Surface> _track;
		SharedPtr<Surface> _knob;
		SharedPtr<HorizontalLayout> _row;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		void setOn(const bool on_);

		[[nodiscard]] bool isOn() const noexcept;

		void setMixed(const bool mixed_);

		void setBlank(const bool blank_);

		void setEnabled(const bool enabled_);

	public:
		void onStyleStatesChanged() override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

	private:
		void build();

		void apply();

		void refresh();

		void flip();
	};

	[[nodiscard]] extern SharedPtr<Toggle> makeToggle(const bool on_ = false);
}
