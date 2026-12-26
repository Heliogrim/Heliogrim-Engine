#include <Engine.Common/SDL3.hpp>

/**/

#include "Input.hpp"

#include "DragDropEvent.hpp"
#include "KeyboardEvent.hpp"
#include "MouseButtonEvent.hpp"
#include "MouseMoveEvent.hpp"
#include "MouseWheelEvent.hpp"
#include "TextInputEvent.hpp"

#ifdef WIN32
#include <Support.Input.Win32/DragDrop/Win32DragDropReceiver.hpp>
import Support.Input.Win32;
import Support.Platform.Win32;
#endif

import Engine.Async;
import Engine.Core;
import Engine.Event;
import Engine.Input.Schedule;
import Engine.Scheduler;
import std;

using namespace hg::engine::input;
using namespace hg::engine;
using namespace hg;

constinit std::atomic<ptr<engine::Input>> engine::Input::_moduleSlot { nullptr };
static_assert(engine::core::ModuleSlotAccess::published<engine::Input>);

Input::Input(ref<Engine> engine_) noexcept :
	CoreModule(engine_),
	_dragDropSender(nullptr) {}

Input::~Input() {
	Input::destroy();

	// deleted only after the platform thread joined: a queued or running drag item still calls into it
	delete _dragDropSender;
	_dragDropSender = nullptr;
}

void Input::setup() {
	#ifdef WIN32
	_dragDropSender = new Win32DragDropSender();
	_dragDropSender->setup();
	#endif

	/**
	 * Scheduling Pipelines
	 */
	auto inputPipeline = make_uptr<schedule::InputPipeline>();
	Scheduler::get()->getCompositePipeline()->addPipeline(std::move(inputPipeline));
}

void Input::start() {}

void Input::stop() {}

void Input::destroy() {
	for (auto& [window, receiver] : _dragDropReceivers) {
		receiver->destroy();
		delete receiver;
	}
	_dragDropReceivers.clear();

	if (_dragDropSender) {
		_dragDropSender->destroy();
	}
}

void Input::tick() {

	// Emit outside _bufferMtx: the platform thread's modal loops (and resize retries) buffer new events meanwhile.
	decltype(_buffered) buffered {};
	withLock(
		_bufferMtx,
		[&] {
			buffered.swap(_buffered);
			_emitting = true;
		}
	);

	// Windows released during the emit were kept alive for it; drop their re-buffered events, then let the platform destroy them.
	struct EndEmit {
		Input& self;

		~EndEmit() {
			auto deferred = decltype(self._deferred) {};
			withLock(
				self._bufferMtx,
				[&] {
					self._emitting = false;
					deferred.swap(self._deferred);
					for (const auto& entry : deferred) { self.dropBuffered(entry.first); }
				}
			);
			for (auto& entry : deferred) { entry.second(); }
		}
	} const endEmit { *this };

	for (auto it = buffered.begin(); it != buffered.end(); ++it) {
		const auto& entry = *it;

		// A live resize floods one tick with sizes; each one rebuilds the swapchain, so only the last per window counts.
		if (entry.first == platform::PlatformResizeEvent::typeId) {
			const auto window = static_cast<ptr<platform::PlatformResizeEvent>>(entry.second.get())->getWindow();
			const auto superseded = std::any_of(
				std::next(it),
				buffered.end(),
				[window](const auto& later_) {
					return later_.first == platform::PlatformResizeEvent::typeId &&
						static_cast<ptr<platform::PlatformResizeEvent>>(later_.second.get())->getWindow() == window;
				}
			);
			if (superseded) {
				continue;
			}
		}

		switch (entry.first.data) {
			case event::MouseMoveEvent::typeId.data: {
				_emitter.emit<event::MouseMoveEvent>(static_cast<ptr<event::MouseMoveEvent>>(entry.second.get()));
				break;
			}
			case event::MouseWheelEvent::typeId.data: {
				_emitter.emit<event::MouseWheelEvent>(static_cast<ptr<event::MouseWheelEvent>>(entry.second.get()));
				break;
			}
			case event::MouseButtonEvent::typeId.data: {
				_emitter.emit<event::MouseButtonEvent>(static_cast<ptr<event::MouseButtonEvent>>(entry.second.get()));
				break;
			}
			case event::DragDropEvent::typeId.data: {
				_emitter.emit<event::DragDropEvent>(static_cast<ptr<event::DragDropEvent>>(entry.second.get()));
				break;
			}
			case event::KeyboardEvent::typeId.data: {
				_emitter.emit<event::KeyboardEvent>(static_cast<ptr<event::KeyboardEvent>>(entry.second.get()));
				break;
			}
			case event::TextInputEvent::typeId.data: {
				_emitter.emit<event::TextInputEvent>(static_cast<ptr<event::TextInputEvent>>(entry.second.get()));
				break;
			}
			case platform::PlatformResizeEvent::typeId.data: {

				auto* const event = static_cast<const ptr<platform::PlatformResizeEvent>>(entry.second.get());
				event->getWindow()->resizeEmitter().emit(event);

				_emitter.emit<platform::PlatformResizeEvent>(*event);
				break;
			}
			case platform::PlatformWindowGeometryEvent::typeId.data: {
				auto* const event = static_cast<const ptr<platform::PlatformWindowGeometryEvent>>(entry.second.get());
				event->window->geometryEmitter().emit(event);

				_emitter.emit<platform::PlatformWindowGeometryEvent>(*event);
				break;
			}
			case platform::PlatformMouseLeaveEvent::typeId.data: {
				_emitter.emit<platform::PlatformMouseLeaveEvent>(static_cast<ptr<platform::PlatformMouseLeaveEvent>>(entry.second.get()));
				break;
			}
			case platform::PlatformDisplayChangeEvent::typeId.data: {
				auto* const event = static_cast<const ptr<platform::PlatformDisplayChangeEvent>>(entry.second.get());
				if (auto platform = engine::Platform::get()) {
					platform->displayChangeEmitter().emit(event);
				}

				_emitter.emit<platform::PlatformDisplayChangeEvent>(*event);
				break;
			}
			default: {}
		}

	}

}

cref<GlobalEventEmitter> Input::emitter() const noexcept {
	return _emitter;
}

ref<GlobalEventEmitter> Input::emitter() noexcept {
	return _emitter;
}

bool Input::tryBufferEvent(const event_type_id eventType_, mref<uptr<Event>> event_) {

	auto lck = concurrent::SpinLock { _bufferMtx, concurrent::defer_lock };
	if (not lck.try_lock()) {
		return false;
	}

	_buffered.emplace_back(eventType_, std::move(event_));
	return true;
}

void Input::bufferEvent(const event_type_id eventType_, mref<uptr<Event>> event_) {
	withLock(_bufferMtx, [&] { _buffered.emplace_back(eventType_, std::move(event_)); });
}

const ptr<input::DragDropSender> Input::dragDropSender() const noexcept {
	return _dragDropSender;
}

void Input::captureWindow(const non_owning_rptr<platform::NativeWindow> nativeWindow_) {
	::hg::assertd(
		std::ranges::find(_dragDropReceivers, nativeWindow_, [](const auto& entry_) { return entry_.first.get(); }) == _dragDropReceivers.end()
	);

	#ifdef WIN32
	auto* sdlWnd = static_cast<ptr<platform::Win32Window>>(nativeWindow_)->sdl();
	const auto hWnd = static_cast<HWND>(SDL_GetPointerProperty(
		SDL_GetWindowProperties(sdlWnd),
		SDL_PROP_WINDOW_WIN32_HWND_POINTER,
		nullptr
	));

	::hg::assertrt(hWnd != nullptr);

	auto* const receiver = new Win32DragDropReceiver(hWnd);
	receiver->setup();
	_dragDropReceivers.emplace_back(nativeWindow_, receiver);

	/**/

	receiver->setOnDrop(
		[this](mref<uptr<event::DragDropEvent>> event_) {
			// Attention: This function callback is actual external thread context
			// Attention: Not allowed to use default/fiber control flow
			bufferEvent(event::DragDropEvent::typeId, std::move(event_));
			return false;
		}
	);
	#else
	#endif
}

bool Input::releaseWindow(const nmpt<platform::NativeWindow> nativeWindow_, mref<std::function<void()>> deferredDestroy_) {
	const auto deferred = withLock(
		_bufferMtx,
		[&] {
			dropBuffered(nativeWindow_);
			// Never wait on the emit: a listener may await the platform thread (window creation), so the window outlives the emit instead.
			if (_emitting) {
				_deferred.emplace_back(nativeWindow_, ::hg::move(deferredDestroy_));
				return true;
			}

			return false;
		}
	);

	if (
		const auto it = std::ranges::find(_dragDropReceivers, nativeWindow_.get(), [](const auto& entry_) { return entry_.first.get(); });
		it != _dragDropReceivers.end()
	) {
		it->second->destroy();
		delete it->second;
		_dragDropReceivers.erase(it);
	}

	return deferred;
}

void Input::dropBuffered(const nmpt<platform::NativeWindow> nativeWindow_) {
	// Buffered window events hold the raw pointer; drop them before the window dies. Caller holds _bufferMtx.
	std::erase_if(
		_buffered,
		[nativeWindow_](const auto& entry_) {
			if (entry_.first == platform::PlatformResizeEvent::typeId) {
				return static_cast<ptr<platform::PlatformResizeEvent>>(entry_.second.get())->getWindow() == nativeWindow_.get();
			}

			if (entry_.first == platform::PlatformWindowGeometryEvent::typeId) {
				return static_cast<ptr<platform::PlatformWindowGeometryEvent>>(entry_.second.get())->window == nativeWindow_;
			}

			if (entry_.first == platform::PlatformMouseLeaveEvent::typeId) {
				return static_cast<ptr<platform::PlatformMouseLeaveEvent>>(entry_.second.get())->window == nativeWindow_;
			}

			return false;
		}
	);
}
