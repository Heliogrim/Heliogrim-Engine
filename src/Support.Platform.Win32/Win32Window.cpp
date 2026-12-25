#include <Engine.Common/SDL3.hpp>
#include <Engine.Common/stdafx.h>

/**/

#include "Win32Window.hpp"

import Engine.Async;
import Engine.Core;
import std;

using namespace hg::engine::platform;
using namespace hg;

namespace {
	[[nodiscard]] HWND handleOf(const ptr<SDL_Window> sdlWnd_) noexcept;

	SDL_HitTestResult SDLCALL hitTest(ptr<SDL_Window> sdlWnd_, ptr<const SDL_Point> point_, ptr<void> areas_);
}

Win32Window::Win32Window(
	const ptr<SDL_Window> sdlWnd_,
	const NativeWindowFlags flags_,
	const math::ivec2 offset_,
	const math::ivec2 size_,
	const string_view title_
) :
	NativeWindow(),
	_sdlWnd(sdlWnd_),
	_flags(flags_),
	_offset(offset_),
	_size(size_),
	_title(title_) {}

Win32Window::~Win32Window() noexcept = default;

const non_owning_rptr<SDL_Window> Win32Window::sdl() const noexcept {
	return _sdlWnd;
}

NativeWindowFlags Win32Window::flags() const noexcept {
	return _flags;
}

math::ivec2 Win32Window::offset() const noexcept {
	//return _offset;

	math::ivec2 tmp {};
	SDL_GetWindowPosition(_sdlWnd, &tmp.x, &tmp.y);
	return tmp;
}

math::ivec2 Win32Window::size() const noexcept {
	//return _size;

	math::ivec2 tmp {};
	SDL_GetWindowSize(_sdlWnd, &tmp.x, &tmp.y);
	return tmp;
}

void Win32Window::setOffset(ref<const math::ivec2> offset_) {
	hg::engine::Platform::get()->platformThread().postDetached(
		[this, offset_]() {
			SDL_SetWindowPosition(_sdlWnd, offset_.x, offset_.y);
		}
	);
}

void Win32Window::setSize(ref<const math::ivec2> size_) {
	hg::engine::Platform::get()->platformThread().postDetached(
		[this, size_]() {
			SDL_SetWindowSize(_sdlWnd, size_.x, size_.y);
		}
	);
}

void Win32Window::setMinimumSize(ref<const math::ivec2> size_) {
	hg::engine::Platform::get()->platformThread().postDetached(
		[this, size_]() { SDL_SetWindowMinimumSize(_sdlWnd, size_.x, size_.y); }
	);
}

void Win32Window::minimize() {
	hg::engine::Platform::get()->platformThread().postDetached(
		[this]() { SDL_MinimizeWindow(_sdlWnd); }
	);
}

void Win32Window::setMaximized(const bool maximized_) {
	hg::engine::Platform::get()->platformThread().postDetached(
		[this, maximized_]() {
			if (maximized_) {
				SDL_MaximizeWindow(_sdlWnd);

			} else {
				SDL_RestoreWindow(_sdlWnd);
			}
		}
	);
}

bool Win32Window::maximized() const noexcept {
	return _maximized.load(std::memory_order::relaxed);
}

void Win32Window::refreshMaximized() noexcept {
	_maximized.store((SDL_GetWindowFlags(_sdlWnd) & SDL_WINDOW_MAXIMIZED) != 0, std::memory_order::relaxed);
}

string_view Win32Window::title() const noexcept {
	return _title;
}

void Win32Window::setTitle(const string_view title_) {
	_title = title_;
	SDL_SetWindowTitle(_sdlWnd, _title.data());
}

void Win32Window::raise() {
	SDL_RaiseWindow(_sdlWnd);
}

void Win32Window::requestClose() {
	hg::engine::Platform::get()->platformThread().postDetached(
		[this]() {
			// Same path as Alt+F4: SDL turns it into the close request, and into the quit for the last window.
			PostMessageW(handleOf(_sdlWnd), WM_CLOSE, 0, 0);
		}
	);
}

void Win32Window::setDragAreas(mref<WindowDragAreas> areas_) {
	hg::engine::Platform::get()->platformThread().postDetached(
		[this, areas = std::move(areas_)]() mutable { _dragAreas = std::move(areas); }
	);
}

void Win32Window::installHitTest() noexcept {
	SDL_SetWindowHitTest(_sdlWnd, hitTest, &_dragAreas);
}

/**/

namespace {
	HWND handleOf(const ptr<SDL_Window> sdlWnd_) noexcept {
		return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(sdlWnd_), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
	}

	SDL_HitTestResult SDLCALL hitTest(ptr<SDL_Window> sdlWnd_, ptr<const SDL_Point> point_, ptr<void> areas_) {
		auto size = math::ivec2 {};
		SDL_GetWindowSizeInPixels(sdlWnd_, &size.x, &size.y);

		auto border = s32 { 0 };
		if ((SDL_GetWindowFlags(sdlWnd_) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) == 0) {
			const auto dpi = GetDpiForWindow(handleOf(sdlWnd_));
			border = GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
		}

		const auto& areas = *static_cast<ptr<const WindowDragAreas>>(areas_);
		switch (hitWindowFrame(math::ivec2 { point_->x, point_->y }, size, border, areas)) {
			case WindowFrameHit::eClient: return SDL_HITTEST_NORMAL;
			case WindowFrameHit::eDrag: return SDL_HITTEST_DRAGGABLE;
			case WindowFrameHit::eTopLeft: return SDL_HITTEST_RESIZE_TOPLEFT;
			case WindowFrameHit::eTop: return SDL_HITTEST_RESIZE_TOP;
			case WindowFrameHit::eTopRight: return SDL_HITTEST_RESIZE_TOPRIGHT;
			case WindowFrameHit::eRight: return SDL_HITTEST_RESIZE_RIGHT;
			case WindowFrameHit::eBottomRight: return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
			case WindowFrameHit::eBottom: return SDL_HITTEST_RESIZE_BOTTOM;
			case WindowFrameHit::eBottomLeft: return SDL_HITTEST_RESIZE_BOTTOMLEFT;
			case WindowFrameHit::eLeft: return SDL_HITTEST_RESIZE_LEFT;
		}
		std::unreachable();
	}
}
