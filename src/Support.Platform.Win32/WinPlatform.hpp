#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
import Engine.Common;
import Engine.Platform;
#endif

union SDL_Event;
struct HWND__;

namespace hg::engine {
	class WinPlatform final :
		public Platform {
	public:
		using this_type = WinPlatform;

	public:
		WinPlatform();

		~WinPlatform() override;

	private:
		void setupThread();

	public:
		void tidy() override;

		void setup() override;

	private:
		// Mutable: platformThread() is const but hands out the thread for posting.
		mutable async::AffineThread _platformThread;

		Vector<ptr<platform::NativeWindow>> _windows;

	public:
		[[nodiscard]] ref<async::AffineThread> platformThread() const noexcept override;

		[[nodiscard]] hg::Future<uptr<platform::NativeWindow>> makeNativeWindow(
			const string_view title_,
			cref<math::Extent2i32> extent_,
			const platform::WindowFrame frame_
		) override;

		[[nodiscard]] hg::Future<bool> destroyNativeWindow(
			mref<uptr<platform::NativeWindow>> window_
		) override;

		// Returns the snapshot rebuilt on the platform thread; never touches SDL itself.
		[[nodiscard]] Vector<platform::DisplayInfo> displays() const override;

	private:
		// The drain window, set on the platform thread and read by clipboard callers on any thread.
		std::atomic<ptr<HWND__>> _clipboardOwner { nullptr };

	public:
		// Win32 clipboard on the calling thread; a clipboard held by another process makes these no-ops.
		[[nodiscard]] String clipboardText() const override;

		void setClipboardText(const StringView utf8_) override;

	public:
		void clearTextComposition() override;

	private:
		mutable concurrent::SpinMutex _displaysLock;
		Vector<platform::DisplayInfo> _displays;

	private:
		static bool eventWatch(ptr<void> self_, ptr<SDL_Event> event_);

		void translateEvent(ref<const SDL_Event> event_);

		void refreshDisplays();
	};
}
