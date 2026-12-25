#pragma once

#include <Engine.Common/__macro.hpp>

#include "Display.hpp"
#include "WindowFrame.hpp"
#include "Event/PlatformDisplayChangeEvent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
import Engine.Common;
import Engine.Core;
#endif

namespace hg::engine::async {
	class AffineThread;
}

namespace hg::engine::platform {
	class NativeWindow;

	// True while DoDragDrop runs on the platform thread; the platform waker then nudges the drag capture window.
	[[nodiscard]] std::atomic<bool>& dragActive() noexcept;
}

namespace hg::engine {
	class macro_novtable Platform :
		public core::RootModule {
	private:
		friend class ::hg::engine::core::ModuleSlotAccess;

	public:
		using this_type = Platform;

	public:
		Platform() noexcept;

		Platform(cref<this_type>) = delete;

		Platform(mref<this_type>) noexcept = delete;

		virtual ~Platform();

	public:
		ref<this_type> operator=(cref<this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) noexcept = delete;

	private:
		static constinit std::atomic<ptr<Platform>> _moduleSlot;

	public:
		[[nodiscard]] static Opt<ref<Platform>> get() noexcept {
			return engine::module<Platform>();
		}

	public:
		virtual void tidy() = 0;

		virtual void setup() = 0;

	public:
		[[nodiscard]] virtual ref<async::AffineThread> platformThread() const noexcept = 0;

	public:
		[[nodiscard]] virtual ::hg::Future<uptr<platform::NativeWindow>> makeNativeWindow(
			const string_view title_,
			cref<math::Extent2i32> extent_,
			const platform::WindowFrame frame_
		) = 0;

		[[nodiscard]] virtual ::hg::Future<bool> destroyNativeWindow(
			mref<uptr<platform::NativeWindow>> window_
		) = 0;

	public:
		[[nodiscard]] virtual Vector<platform::DisplayInfo> displays() const = 0;

	public:
		// UTF-8, empty if none
		[[nodiscard]] virtual String clipboardText() const = 0;

		virtual void setClipboardText(const StringView utf8_) = 0;

	public:
		// Drops the open IME composition, so it cannot commit later
		virtual void clearTextComposition() = 0;

	private:
		StatelessEventEmitter<platform::PlatformDisplayChangeEvent> _displayChangeEmitter;

	public:
		[[nodiscard]] ref<const decltype(_displayChangeEmitter)> displayChangeEmitter() const noexcept;

		[[nodiscard]] ref<decltype(_displayChangeEmitter)> displayChangeEmitter() noexcept;
	};
}
