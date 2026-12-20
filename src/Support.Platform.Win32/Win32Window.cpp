#include <Engine.Common/SDL3.hpp>
#include <Engine.Common/stdafx.h>

/**/

#include "Win32Window.hpp"

import Engine.Async;
import Engine.Core;

using namespace hg::engine::platform;
using namespace hg;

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
