#include <ole2.h>
#include <Engine.Common/__macro.hpp>
#include <Engine.Common/SDL3.hpp>
#include <Engine.Common/stdafx.h>

/**/

#include "WinPlatform.hpp"

#include "Win32Window.hpp"

import Engine.Asserts;
import Engine.Async;
import Engine.Core;
import Engine.Event;
import Engine.Input;
import Engine.Logging;
import Engine.Scheduler;

using namespace hg::engine::scheduler;
using namespace hg::engine::platform;
using namespace hg::engine;
using namespace hg;

static_assert(input::key::enter == SDLK_RETURN);
static_assert(input::key::escape == SDLK_ESCAPE);
static_assert(input::key::tab == SDLK_TAB);
static_assert(input::key::space == SDLK_SPACE);
static_assert(input::key::backspace == SDLK_BACKSPACE);
static_assert(input::key::del == SDLK_DELETE);
static_assert(input::key::home == SDLK_HOME);
static_assert(input::key::end == SDLK_END);
static_assert(input::key::pageUp == SDLK_PAGEUP);
static_assert(input::key::pageDown == SDLK_PAGEDOWN);
static_assert(input::key::f6 == SDLK_F6);
static_assert(input::key::a == SDLK_A);
static_assert(input::key::c == SDLK_C);
static_assert(input::key::v == SDLK_V);
static_assert(input::key::w == SDLK_W);
static_assert(input::key::s == SDLK_S);
static_assert(input::key::x == SDLK_X);
static_assert(input::key::y == SDLK_Y);
static_assert(input::key::z == SDLK_Z);
static_assert(input::key::right == SDLK_RIGHT);
static_assert(input::key::left == SDLK_LEFT);
static_assert(input::key::down == SDLK_DOWN);
static_assert(input::key::up == SDLK_UP);
static_assert(input::key::kpDivide == SDLK_KP_DIVIDE);
static_assert(input::key::kpMultiply == SDLK_KP_MULTIPLY);
static_assert(input::key::kpMinus == SDLK_KP_MINUS);
static_assert(input::key::kpPlus == SDLK_KP_PLUS);
static_assert(input::key::kpEnter == SDLK_KP_ENTER);
static_assert(input::key::kp1 == SDLK_KP_1);
static_assert(input::key::kp2 == SDLK_KP_2);
static_assert(input::key::kp3 == SDLK_KP_3);
static_assert(input::key::kp4 == SDLK_KP_4);
static_assert(input::key::kp5 == SDLK_KP_5);
static_assert(input::key::kp6 == SDLK_KP_6);
static_assert(input::key::kp7 == SDLK_KP_7);
static_assert(input::key::kp8 == SDLK_KP_8);
static_assert(input::key::kp9 == SDLK_KP_9);
static_assert(input::key::kp0 == SDLK_KP_0);
static_assert(input::key::kpPeriod == SDLK_KP_PERIOD);
static_assert(input::key::kpEquals == SDLK_KP_EQUALS);
static_assert(input::mod::shift == SDL_KMOD_SHIFT);
static_assert(input::mod::ctrl == SDL_KMOD_CTRL);
static_assert(input::mod::alt == SDL_KMOD_ALT);
static_assert(input::mod::num == SDL_KMOD_NUM);

namespace {
	constexpr UINT WM_APP_DRAIN = WM_APP + 1u;
	constexpr auto drain_class_name = L"Heliogrim Platform Drain";

	LRESULT CALLBACK drainWindowProc(HWND hwnd_, UINT msg_, WPARAM wParam_, LPARAM lParam_);

	void nudgeDragCapture(const DWORD platformThreadId_);

	[[nodiscard]] ptr<Win32Window> windowOf(ref<const Vector<ptr<NativeWindow>>> windows_, const SDL_WindowID id_) noexcept;
}

WinPlatform::WinPlatform() :
	_platformThread("Platform Thread", {}, engine::scheduler::thread::priority::eHigh) {}

WinPlatform::~WinPlatform() = default;

void WinPlatform::setupThread() {

	_platformThread.start(
		[this](ref<async::AffineThread> self_) {

			// Each context which interacts with ole requires this init
			const auto oleInitRes = OleInitialize(nullptr);
			::hg::assertrt(oleInitRes == S_OK);

			const auto instance = GetModuleHandleW(nullptr);
			const WNDCLASSEXW windowClass {
				.cbSize = sizeof(WNDCLASSEXW),
				.lpfnWndProc = drainWindowProc,
				.hInstance = instance,
				.lpszClassName = drain_class_name
			};
			::hg::assertrt(RegisterClassExW(&windowClass) != 0);

			const auto hwnd = CreateWindowExW(0, drain_class_name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
			::hg::assertrt(hwnd != nullptr);
			_clipboardOwner.store(hwnd, std::memory_order_release);

			self_.setWaker(
				[hwnd, threadId = GetCurrentThreadId()]() {
					PostMessageW(hwnd, WM_APP_DRAIN, 0, 0);
					nudgeDragCapture(threadId);
				}
			);

			::hg::assertrt(SDL_AddEventWatch(&WinPlatform::eventWatch, this));

			for (;;) {
				self_.drain();
				if (self_.stopping()) {
					self_.drain();
					break;
				}

				MsgWaitForMultipleObjectsEx(0, nullptr, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);

				// The event watch already translated everything; polling only pumps (and dispatches WM_APP_DRAIN).
				SDL_Event event;
				while (SDL_PollEvent(&event)) {}
			}

			SDL_RemoveEventWatch(&WinPlatform::eventWatch, this);
			// An in-flight stop() wake must not post to a destroyed (or reused) handle; an empty waker is a no-op.
			self_.setWaker({});
			_clipboardOwner.store(nullptr, std::memory_order_release);
			DestroyWindow(hwnd);
			UnregisterClassW(drain_class_name, instance);
			OleUninitialize();
		}
	);

}

void WinPlatform::tidy() {

	_platformThread.stop();

	/**/

	if (not
		_windows.empty()
	) {
		IM_CORE_ERROR("Tidy up platform interface failed due to undestructed windows.");
		#ifdef _DEBUG
		::hg::breakpoint();
		#endif
	}

	/**/

	SDL_Quit();
}

void WinPlatform::setup() {

	const auto oleInitRes = OleInitialize(NULL);
	::hg::assertrt(oleInitRes == S_OK);
	::hg::assertd(not SDL_WasInit(SDL_INIT_VIDEO));

	/**/

	// Without it SDL never sends composition events; the candidate list stays with the OS, nothing here draws one
	SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");

	const auto sdlInitSuccess = SDL_InitSubSystem(SDL_INIT_VIDEO);
	if (not sdlInitSuccess) {
		IM_CORE_ERROR("SDL could not initialize correctly.");
		IM_CORE_ERROR(SDL_GetError());
		throw std::runtime_error("Could not initialize SDL.");
	}

	// Attention: Configure SDL3 events to prevent registration of drag-drop handler
	SDL_SetEventEnabled(SDL_EVENT_DROP_FILE, false);
	SDL_SetEventEnabled(SDL_EVENT_DROP_TEXT, false);

	/**/

	refreshDisplays();

	setupThread();
}

ref<async::AffineThread> WinPlatform::platformThread() const noexcept {
	return _platformThread;
}

hg::Future<uptr<NativeWindow>> WinPlatform::makeNativeWindow(
	const string_view title_,
	cref<math::Extent2i32> extent_,
	const WindowFrame frame_
) {
	// Copy the title, the view must not dangle until the platform thread runs.
	return _platformThread.post(
		[this, title = std::string { title_ }, extent = extent_, frame = frame_]() -> uptr<NativeWindow> {

			/**/

			auto sdlFlags = SDL_WindowFlags { SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE };
			auto flags = NativeWindowFlags { NativeWindowFlagBits::eMovable } | NativeWindowFlagBits::eResizable | NativeWindowFlagBits::eShown;
			if (frame == WindowFrame::eCustom) {
				sdlFlags |= SDL_WINDOW_BORDERLESS;
				flags |= NativeWindowFlagBits::eBorderless;
			}

			auto wnd = make_uptr<Win32Window>(
				SDL_CreateWindow(
					title.c_str(),
					extent.width,
					extent.height,
					sdlFlags
				),
				flags,
				math::ivec2 { extent.offsetX, extent.offsetY },
				math::ivec2 { extent.width, extent.height },
				title
			);

			::hg::assertrt(wnd && wnd->sdl());

			// Characters and IME composition arrive only while text input is on
			SDL_StartTextInput(wnd->sdl());

			/**/

			// Register before the SDL calls below so their synchronous move/resize events find the window.
			// Events emitted inside SDL_CreateWindow itself still precede registration and are dropped (accepted).
			Input::get()->captureWindow(wnd.get());
			_windows.push_back(wnd.get());

			if (frame == WindowFrame::eCustom) {
				wnd->installHitTest();
			}

			SDL_SetWindowPosition(wnd->sdl(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
			SDL_SetWindowMinimumSize(wnd->sdl(), 128L, 128L);

			/**/

			return wnd;
		}
	);
}

hg::Future<bool> WinPlatform::destroyNativeWindow(
	mref<uptr<NativeWindow>> window_
) {
	return _platformThread.post(
		[this, window = sptr<NativeWindow> { std::move(window_) }]() {

			// Input may still emit this window: it then keeps it alive and re-runs this on the platform thread once the emit is over (and re-drops its events).
			const auto attempt = [this](this const auto self_, const sptr<NativeWindow> wnd_) -> void {
				if (Input::get()->releaseWindow(wnd_.get(), [this, self_, wnd_]() { _platformThread.postDetached([self_, wnd_]() { self_(wnd_); }); })) {
					return;
				}

				_windows.erase(std::remove(_windows.begin(), _windows.end(), wnd_.get()));
				SDL_DestroyWindow(static_cast<ptr<Win32Window>>(wnd_.get())->sdl());
			};
			attempt(window);

			return true;
		}
	);
}

Vector<DisplayInfo> WinPlatform::displays() const {
	return withLock(_displaysLock, [&] { return _displays; });
}

String WinPlatform::clipboardText() const {

	const auto owner = _clipboardOwner.load(std::memory_order_acquire);
	if (owner == nullptr || not OpenClipboard(owner)) {
		return {};
	}

	auto result = String {};
	if (const auto handle = GetClipboardData(CF_UNICODETEXT)) {
		if (const ptr<const wchar_t> wide = static_cast<ptr<const wchar_t>>(GlobalLock(handle))) {
			// Foreign data need not be terminated, bound the scan by the allocation
			const auto length = static_cast<int>(wcsnlen(wide, GlobalSize(handle) / sizeof(wchar_t)));
			const auto bytes = WideCharToMultiByte(CP_UTF8, 0, wide, length, nullptr, 0, nullptr, nullptr);
			result.resize(bytes);
			WideCharToMultiByte(CP_UTF8, 0, wide, length, result.data(), bytes, nullptr, nullptr);
			GlobalUnlock(handle);
		}
	}

	CloseClipboard();
	return result;
}

void WinPlatform::setClipboardText(const StringView utf8_) {

	const auto owner = _clipboardOwner.load(std::memory_order_acquire);
	if (owner == nullptr || not OpenClipboard(owner)) {
		return;
	}

	const auto bytes = static_cast<int>(utf8_.size());
	const auto length = MultiByteToWideChar(CP_UTF8, 0, utf8_.data(), bytes, nullptr, 0);

	// Zero-initialized, so the terminator is already in place
	if (const auto handle = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, (length + 1uz) * sizeof(wchar_t))) {
		if (const ptr<wchar_t> wide = static_cast<ptr<wchar_t>>(GlobalLock(handle))) {
			MultiByteToWideChar(CP_UTF8, 0, utf8_.data(), bytes, wide, length);
			GlobalUnlock(handle);

			// The system owns the handle only once SetClipboardData succeeds
			if (not EmptyClipboard() || not SetClipboardData(CF_UNICODETEXT, handle)) {
				GlobalFree(handle);
			}

		} else {
			GlobalFree(handle);
		}
	}

	CloseClipboard();
}

void WinPlatform::clearTextComposition() {
	// SDL text input belongs to the platform thread; the composition sits in the keyboard focus
	_platformThread.postDetached(
		[]() {
			if (auto* const wnd = SDL_GetKeyboardFocus()) {
				SDL_ClearComposition(wnd);
			}
		}
	);
}

bool WinPlatform::eventWatch(ptr<void> self_, ptr<SDL_Event> event_) {
	const auto self = static_cast<ptr<WinPlatform>>(self_);
	if (self->_platformThread.isCurrent()) {
		self->translateEvent(*event_);
		return true;
	}

	// SDL runs watches on the pushing thread (raw input, clipboard); `_windows` is platform-owned, so hop the POD events over.
	switch (event_->type) {
		case SDL_EVENT_QUIT:
		case SDL_EVENT_WINDOW_RESIZED:
		case SDL_EVENT_WINDOW_MOVED:
		case SDL_EVENT_WINDOW_MAXIMIZED:
		case SDL_EVENT_WINDOW_RESTORED:
		case SDL_EVENT_WINDOW_MOUSE_LEAVE:
		case SDL_EVENT_DISPLAY_ADDED:
		case SDL_EVENT_DISPLAY_REMOVED:
		case SDL_EVENT_DISPLAY_MOVED:
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
		case SDL_EVENT_KEY_UP:
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_MOUSE_MOTION:
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
		case SDL_EVENT_MOUSE_WHEEL: {
			// Boxed: self + SDL_Event (128 bytes) exceeds the item's inline storage.
			self->_platformThread.postDetached([self, e = make_uptr<SDL_Event>(*event_)]() { self->translateEvent(*e); });
			break;
		}
		case SDL_EVENT_TEXT_INPUT:
		case SDL_EVENT_TEXT_EDITING: {
			// SDL owns the text only for the duration of the watch, so it travels with the hop.
			const auto* const text = event_->type == SDL_EVENT_TEXT_INPUT ? event_->text.text : event_->edit.text;
			self->_platformThread.postDetached(
				[self, e = make_uptr<SDL_Event>(*event_), copy = String { text }]() {
					if (e->type == SDL_EVENT_TEXT_INPUT) {
						e->text.text = copy.c_str();
					} else {
						e->edit.text = copy.c_str();
					}
					self->translateEvent(*e);
				}
			);
			break;
		}
		default: break;
	}
	return true;
}

void WinPlatform::translateEvent(ref<const SDL_Event> event_) {
	switch (event_.type) {
		case SDL_EventType::SDL_EVENT_QUIT: {
			// Warning: We need to call stop via scheduler, cause this thread will deadlock itself (recursive) due to window ownership and close behavior
			// Warning: Undefined behavior if called multiple times
			::hg::engine::scheduler::exec(
				[]() {
					Engine::getEngine()->getEmitter().emit(core::SignalShutdownEvent {});
				}
			);
			break;
		}
		case SDL_EventType::SDL_EVENT_WINDOW_RESIZED: {
			// Warning: We need to call stop via scheduler
			// Warning: Temporary solution
			auto* const wnd = windowOf(_windows, event_.window.windowID);
			if (wnd == nullptr) {
				break;
			}

			Input::get()->bufferEvent(
				PlatformResizeEvent::typeId,
				make_uptr<PlatformResizeEvent>(wnd, math::ivec2 { event_.window.data1, event_.window.data2 })
			);

			wnd->refreshMaximized();

			auto offset = math::ivec2 {};
			auto size = math::ivec2 {};
			SDL_GetWindowPosition(wnd->sdl(), &offset.x, &offset.y);
			SDL_GetWindowSize(wnd->sdl(), &size.x, &size.y);

			Input::get()->bufferEvent(
				PlatformWindowGeometryEvent::typeId,
				make_uptr<PlatformWindowGeometryEvent>(wnd, offset, size, wnd->maximized())
			);
			break;
		}
		case SDL_EventType::SDL_EVENT_WINDOW_MOVED:
		case SDL_EventType::SDL_EVENT_WINDOW_MAXIMIZED:
		case SDL_EventType::SDL_EVENT_WINDOW_RESTORED: {
			auto* const wnd = windowOf(_windows, event_.window.windowID);
			if (wnd == nullptr) {
				break;
			}

			wnd->refreshMaximized();

			auto offset = math::ivec2 {};
			auto size = math::ivec2 {};
			SDL_GetWindowPosition(wnd->sdl(), &offset.x, &offset.y);
			SDL_GetWindowSize(wnd->sdl(), &size.x, &size.y);

			Input::get()->bufferEvent(
				PlatformWindowGeometryEvent::typeId,
				make_uptr<PlatformWindowGeometryEvent>(wnd, offset, size, wnd->maximized())
			);
			break;
		}
		case SDL_EventType::SDL_EVENT_WINDOW_MOUSE_LEAVE: {
			// SDL sends its last motion before the leave, so the buffer order keeps the hover from coming back.
			if (auto* const wnd = windowOf(_windows, event_.window.windowID)) {
				Input::get()->bufferEvent(PlatformMouseLeaveEvent::typeId, make_uptr<PlatformMouseLeaveEvent>(wnd));
			}
			break;
		}
		case SDL_EventType::SDL_EVENT_DISPLAY_ADDED:
		case SDL_EventType::SDL_EVENT_DISPLAY_REMOVED:
		case SDL_EventType::SDL_EVENT_DISPLAY_MOVED: {
			refreshDisplays();
			Input::get()->bufferEvent(PlatformDisplayChangeEvent::typeId, make_uptr<PlatformDisplayChangeEvent>());
			break;
		}
		case SDL_EventType::SDL_EVENT_WINDOW_CLOSE_REQUESTED: {
			// TODO:
			break;
		}
		case SDL_EventType::SDL_EVENT_KEY_UP:
		case SDL_EventType::SDL_EVENT_KEY_DOWN: {
			// Warning: Temporary solution

			if (event_.key.key == SDLK_UNKNOWN) {
				break;
			}

			Input::get()->bufferEvent(
				input::event::KeyboardEvent::typeId,
				make_uptr<input::event::KeyboardEvent>(
					event_.key.key,
					event_.type == SDL_EventType::SDL_EVENT_KEY_DOWN,
					event_.key.mod
				)
			);
			break;
		}
		case SDL_EventType::SDL_EVENT_TEXT_INPUT: {
			Input::get()->bufferEvent(
				input::event::TextInputEvent::typeId,
				make_uptr<input::event::TextInputEvent>(String { event_.text.text }, false)
			);
			break;
		}
		case SDL_EventType::SDL_EVENT_TEXT_EDITING: {
			// An empty text ends the composition, so it is forwarded as well
			Input::get()->bufferEvent(
				input::event::TextInputEvent::typeId,
				make_uptr<input::event::TextInputEvent>(String { event_.edit.text }, true)
			);
			break;
		}
		case SDL_EventType::SDL_EVENT_MOUSE_MOTION: {
			// Warning: Temporary solution

			math::fvec2 point { event_.motion.x, event_.motion.y };
			math::fvec2 delta { event_.motion.xrel, event_.motion.yrel };
			const auto button { event_.motion.state };

			Input::get()->bufferEvent(
				input::event::MouseMoveEvent::typeId,
				make_uptr<input::event::MouseMoveEvent>(
					point,
					delta,
					button,
					SDL_GetModState()
				)
			);
			break;
		}
		case SDL_EventType::SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EventType::SDL_EVENT_MOUSE_BUTTON_UP: {
			// Warning: Temporary solution

			const auto point = math::fvec2 { event_.button.x, event_.button.y };
			const auto button = event_.button.button;

			Input::get()->bufferEvent(
				input::event::MouseButtonEvent::typeId,
				make_uptr<input::event::MouseButtonEvent>(
					point,
					button,
					event_.button.down,
					SDL_GetModState()
				)
			);
			break;
		}
		case SDL_EventType::SDL_EVENT_MOUSE_WHEEL: {
			// Warning: Temporary solution

			auto point = math::fvec2 { -1.f, -1.f };
			const auto value = math::vec2 { event_.wheel.x, event_.wheel.y };

			SDL_GetMouseState(&point.x, &point.y);

			Input::get()->bufferEvent(
				input::event::MouseWheelEvent::typeId,
				make_uptr<input::event::MouseWheelEvent>(
					point,
					value
				)
			);
			break;
		}
	}
}

void WinPlatform::refreshDisplays() {
	auto result = Vector<DisplayInfo> {};

	auto count = 0;
	auto* const ids = SDL_GetDisplays(&count);
	if (ids == nullptr) {
		return;
	}

	const auto primary = SDL_GetPrimaryDisplay();
	for (auto idx = 0; idx < count; ++idx) {
		const auto id = ids[idx];
		auto bounds = SDL_Rect {};
		auto usable = SDL_Rect {};
		if (not SDL_GetDisplayBounds(id, &bounds) || not SDL_GetDisplayUsableBounds(id, &usable)) {
			continue;
		}

		const auto* const name = SDL_GetDisplayName(id);
		result.push_back(
			DisplayInfo {
				.name = String { name != nullptr ? name : "" },
				.offset = math::ivec2 { bounds.x, bounds.y },
				.size = math::ivec2 { bounds.w, bounds.h },
				.workOffset = math::ivec2 { usable.x, usable.y },
				.workSize = math::ivec2 { usable.w, usable.h },
				.scale = SDL_GetDisplayContentScale(id),
				.primary = id == primary
			}
		);
	}

	SDL_free(ids);

	withLock(_displaysLock, [&] { _displays = std::move(result); });
}

/**/

namespace {
	LRESULT CALLBACK drainWindowProc(HWND hwnd_, UINT msg_, WPARAM wParam_, LPARAM lParam_) {
		// Also dispatched by modal loops and nested inside SDL_PollEvent, so posted work runs there too.
		if (msg_ == WM_APP_DRAIN) {
			async::AffineThread::current()->drain();
			// a stop wake that came before DoDragDrop took capture is dispatched here, inside its modal loop
			if (async::AffineThread::current()->stopping()) {
				nudgeDragCapture(GetCurrentThreadId());
			}
			return 0;
		}

		return DefWindowProcW(hwnd_, msg_, wParam_, lParam_);
	}

	// DoDragDrop only wakes on input, so poke its capture window with the current cursor (and button) state.
	// Looks the capture up via the platform thread's GUI info, so a stop() before the first QueryContinueDrag still nudges.
	void nudgeDragCapture(const DWORD platformThreadId_) {
		// pairs with the fence after the store in startDragDrop: the close (stop) and the flag cannot both be missed
		std::atomic_thread_fence(std::memory_order_seq_cst);
		if (not dragActive().load(std::memory_order_acquire)) {
			return;
		}

		GUITHREADINFO info { .cbSize = sizeof(GUITHREADINFO) };
		if (not GetGUIThreadInfo(platformThreadId_, &info) || info.hwndCapture == nullptr) {
			return;
		}

		const auto capture = info.hwndCapture;

		POINT point {};
		if (not GetCursorPos(&point) || not ScreenToClient(capture, &point)) {
			return;
		}

		WPARAM keys = 0;
		const auto down = [](int key_) { return (GetAsyncKeyState(key_) & 0x8000) != 0; };
		// GetAsyncKeyState reports physical buttons; OLE compares against logical ones (GetKeyState in startDragDrop).
		const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
		if (down(VK_LBUTTON)) { keys |= swapped ? MK_RBUTTON : MK_LBUTTON; }
		if (down(VK_RBUTTON)) { keys |= swapped ? MK_LBUTTON : MK_RBUTTON; }
		if (down(VK_MBUTTON)) { keys |= MK_MBUTTON; }
		// Same bits as the drag's baseline in startDragDrop (no X buttons there), so the nudge never looks like a key change.
		if (down(VK_SHIFT)) { keys |= MK_SHIFT; }
		if (down(VK_CONTROL)) { keys |= MK_CONTROL; }

		PostMessageW(capture, WM_MOUSEMOVE, keys, MAKELPARAM(point.x, point.y));
	}

	ptr<Win32Window> windowOf(ref<const Vector<ptr<NativeWindow>>> windows_, const SDL_WindowID id_) noexcept {
		const auto* const sdlWnd = SDL_GetWindowFromID(id_);
		const auto where = FindIf(
			windows_,
			[sdlWnd](const auto& entry_) { return static_cast<ptr<Win32Window>>(entry_)->sdl() == sdlWnd; }
		);
		return where != windows_.end() ? static_cast<ptr<Win32Window>>(*where) : nullptr;
	}
}
