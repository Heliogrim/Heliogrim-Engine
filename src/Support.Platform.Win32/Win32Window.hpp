#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Platform;
#endif

struct SDL_Window;

namespace hg::engine::platform {
	class Win32Window final :
		public NativeWindow {
	public:
		Win32Window(
			const ptr<SDL_Window> sdlWnd_,
			const NativeWindowFlags flags_,
			const math::ivec2 offset_,
			const math::ivec2 size_,
			const string_view title_
		);

		~Win32Window() noexcept override;

	private:
		ptr<SDL_Window> _sdlWnd;

	public:
		[[nodiscard]] const non_owning_rptr<SDL_Window> sdl() const noexcept;

	private:
		NativeWindowFlags _flags;

	public:
		[[nodiscard]] NativeWindowFlags flags() const noexcept override;

	private:
		math::ivec2 _offset;
		math::ivec2 _size;
		std::atomic<bool> _maximized { false };

	public:
		[[nodiscard]] math::ivec2 offset() const noexcept override;

		[[nodiscard]] math::ivec2 size() const noexcept override;

		void setOffset(ref<const math::ivec2> offset_) override;

		void setSize(ref<const math::ivec2> size_) override;

		void setMinimumSize(ref<const math::ivec2> size_) override;

		void minimize() override;

		void setMaximized(const bool maximized_) override;

		[[nodiscard]] bool maximized() const noexcept override;

		// Platform thread only: refreshes the cached maximized state from the SDL window flags.
		void refreshMaximized() noexcept;

	private:
		string _title;

	public:
		[[nodiscard]] string_view title() const noexcept override;

		void setTitle(const string_view title_) override;

	public:
		void raise() override;

		void requestClose() override;

	private:
		// Platform thread only (setter posts, hit test runs there), hence no lock.
		WindowDragAreas _dragAreas;

	public:
		void setDragAreas(mref<WindowDragAreas> areas_) override;

		// Platform thread only: SDL asks this window which part of its custom frame a point hits.
		void installHitTest() noexcept;
	};
}
