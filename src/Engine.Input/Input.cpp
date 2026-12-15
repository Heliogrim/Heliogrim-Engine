#include "Input.hpp"

#include <Engine.Common/SDL3.hpp>

#include "DragDropEvent.hpp"
#include "KeyboardEvent.hpp"
#include "MouseButtonEvent.hpp"
#include "MouseMoveEvent.hpp"
#include "MouseWheelEvent.hpp"

#ifdef WIN32
#include <Support.Input.Win32/DragDrop/Win32DragDropReceiver.hpp>
import Support.Input.Win32;
import Support.Platform.Win32;
#endif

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
	_dragDropReceiver(nullptr),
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
	if (_dragDropReceiver) {
		_dragDropReceiver->destroy();

		delete _dragDropReceiver;
		_dragDropReceiver = nullptr;
	}

	if (_dragDropSender) {
		_dragDropSender->destroy();
	}
}

void Input::tick() {

	// Emit outside the lock: a listener may await the platform thread, whose modal loops buffer new events.
	decltype(_buffered) buffered {};
	{
		std::unique_lock<std::mutex> lck { _bufferMtx };
		buffered.swap(_buffered);
	}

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
			case platform::PlatformResizeEvent::typeId.data: {

				auto* const event = static_cast<const ptr<platform::PlatformResizeEvent>>(entry.second.get());
				event->getWindow()->resizeEmitter().emit(event);

				_emitter.emit<platform::PlatformResizeEvent>(*event);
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

	std::unique_lock<std::mutex> lck { _bufferMtx, std::defer_lock };
	if (not lck.try_lock()) {
		return false;
	}

	_buffered.emplace_back(eventType_, std::move(event_));
	return true;
}

void Input::bufferEvent(const event_type_id eventType_, mref<uptr<Event>> event_) {
	std::unique_lock<std::mutex> lck { _bufferMtx };
	_buffered.emplace_back(eventType_, std::move(event_));
}

const ptr<input::DragDropSender> Input::dragDropSender() const noexcept {
	return _dragDropSender;
}

void Input::captureWindow(const non_owning_rptr<platform::NativeWindow> nativeWindow_) {
	::hg::assertd(not _dragDropReceiver);

	#ifdef WIN32
	auto* sdlWnd = static_cast<ptr<platform::Win32Window>>(nativeWindow_)->sdl();
	const auto hWnd = static_cast<HWND>(SDL_GetPointerProperty(
		SDL_GetWindowProperties(sdlWnd),
		SDL_PROP_WINDOW_WIN32_HWND_POINTER,
		nullptr
	));

	::hg::assertrt(hWnd != nullptr);

	_dragDropReceiver = new Win32DragDropReceiver(hWnd);
	_dragDropReceiver->setup();

	/**/

	_dragDropReceiver->setOnDrop(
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

void Input::releaseWindow(const non_owning_rptr<platform::NativeWindow> nativeWindow_) {
	if (_dragDropReceiver) {
		_dragDropReceiver->destroy();

		delete _dragDropReceiver;
		_dragDropReceiver = nullptr;
	}
}
