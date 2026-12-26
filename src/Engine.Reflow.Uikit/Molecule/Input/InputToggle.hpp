#pragma once

#include "../../Atom/Atom.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct InputToggleDataAttributes final :
		public engine::reflow::DataAttributes<
			engine::reflow::NamedAttribute<engine::reflow::attr::InputData::value, engine::reflow::DataAttribute<bool>>
		> {
		using DataAttributes::DataAttributes;
	};
}

namespace hg::engine::reflow::uikit {
	class InputToggle :
		public engine::reflow::Input<bool>,
		public engine::reflow::uikit::Atom<InputToggleDataAttributes, void, void> {
	public:
		using this_type = InputToggle;
		using value_type = bool;

	public:
		InputToggle();

		~InputToggle() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		[[nodiscard]] bool shouldTick() const noexcept override;

		void tick() override;

	private:
		engine::reflow::ReflowEventEmitter::handle_type _activeToggleListener;
		SharedPtr<Widget> _activeContent;
		engine::reflow::ReflowEventEmitter::handle_type _inactiveToggleListener;
		SharedPtr<Widget> _inactiveContent;

	public:
		void setActiveContent(mref<SharedPtr<Widget>> active_);

		void setInactiveContent(mref<SharedPtr<Widget>> inactive_);

		[[nodiscard]] value_type value() const noexcept override;

		void setValue(bool enabled_);

	public:
		void updateValueAndValidity(bool propagate_, bool emit_) override;

	public:
		[[nodiscard]] listen_handle_type onInputChange(listen_fn_type<engine::reflow::InputChangeEvent> listenFn_);

	public:
		void onAttachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) override;

		void onDetachDataWatcher(ref<engine::reflow::DataWatcher> watcher_) override;

	private:
		// Puts the content of value() in place of the shown child
		void showContent();
	};

	/**/

	[[nodiscard]] extern SharedPtr<InputToggle> makeInputToggle(
		mref<SharedPtr<engine::reflow::Widget>> active_,
		mref<SharedPtr<engine::reflow::Widget>> inactive_,
		bool value_ = false
	);
}
