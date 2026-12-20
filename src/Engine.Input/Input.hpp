#pragma once

#include "DragDrop/DragDropReceiver.hpp"
#include "DragDrop/DragDropSender.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Core;
import Engine.Event;
import Engine.Platform;
#endif

namespace hg::engine::input::schedule {
	class InputTickStage;
}

namespace hg::engine {
	class Input :
		public core::CoreModule {
	private:
		friend class ::hg::engine::core::ModuleSlotAccess;

	public:
		friend class ::hg::engine::input::schedule::InputTickStage;

	public:
		using this_type = Input;

	public:
		Input(ref<Engine> engine_) noexcept;

		~Input() override;

	private:
		static constinit std::atomic<ptr<Input>> _moduleSlot;

	public:
		[[nodiscard]] static Opt<ref<Input>> get() noexcept {
			return engine::module<Input>();
		}

	public:
		void setup() override;

		void start() override;

		void stop() override;

		void destroy() override;

	private:
		void tick();

	private:
		// All input events are emitted from one thread per tick (the buffered drain in Input.cpp); listeners (e.g. WindowManager) rely on that.
		GlobalEventEmitter _emitter;

		concurrent::SpinMutex _bufferMtx;
		Vector<std::pair<event_type_id, uptr<Event>>> _buffered;
		// Both guarded by _bufferMtx: a batch is being emitted; windows released meanwhile wait here (never block the platform thread) until it ends.
		bool _emitting = false;
		Vector<std::pair<nmpt<platform::NativeWindow>, std::function<void()>>> _deferred;

	public:
		[[nodiscard]] cref<GlobalEventEmitter> emitter() const noexcept;

		[[nodiscard]] ref<GlobalEventEmitter> emitter() noexcept;

	public:
		[[nodiscard]] bool tryBufferEvent(const event_type_id eventType_, mref<uptr<Event>> event_);

		void bufferEvent(const event_type_id eventType_, mref<uptr<Event>> event_);

	private:
		// One receiver per captured window (platform thread only); a window release drops only its own.
		Vector<std::pair<nmpt<platform::NativeWindow>, ptr<input::DragDropReceiver>>> _dragDropReceivers;
		ptr<input::DragDropSender> _dragDropSender;

	public:
		[[nodiscard]] const ptr<input::DragDropSender> dragDropSender() const noexcept;

	public:
		void captureWindow(const non_owning_rptr<platform::NativeWindow> nativeWindow_);

		/**
		 * @returns true if an emit is in flight: the window must stay alive and deferredDestroy_ (callable from any thread, ends the window) is run once it is over
		 */
		[[nodiscard]] bool releaseWindow(const nmpt<platform::NativeWindow> nativeWindow_, mref<std::function<void()>> deferredDestroy_);

	private:
		void dropBuffered(const nmpt<platform::NativeWindow> nativeWindow_);
	};
}
