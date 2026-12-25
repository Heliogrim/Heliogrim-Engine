#pragma once

#include <Engine.Common/__macro.hpp>

#include "NativeWindowFlags.hpp"
#include "WindowFrame.hpp"
#include "Event/PlatformResizeEvent.hpp"
#include "Event/PlatformWindowGeometryEvent.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Event;
#endif

namespace hg::engine::platform {
	/**
	 * TODO: Check whether we want to handle DPI and therefore new a certain granularity
	 *  to determine where to apply the dpi and in which way.
	 */
	class macro_novtable NativeWindow {
	public:
		using this_type = NativeWindow;

	protected:
		NativeWindow();

	public:
		virtual ~NativeWindow() noexcept = default;

	public:
		[[nodiscard]] virtual NativeWindowFlags flags() const noexcept = 0;

	public:
		[[nodiscard]] virtual math::ivec2 offset() const noexcept = 0;

		[[nodiscard]] virtual math::ivec2 size() const noexcept = 0;

		// Asynchronous: record geometry from geometryEmitter() events, never read offset() right after a set.
		virtual void setOffset(ref<const math::ivec2> offset_) = 0;

		virtual void setSize(ref<const math::ivec2> size_) = 0;

		virtual void setMinimumSize(ref<const math::ivec2> size_) = 0;

		virtual void minimize() = 0;

		virtual void setMaximized(const bool maximized_) = 0;

		[[nodiscard]] virtual bool maximized() const noexcept = 0;

	public:
		[[nodiscard]] virtual string_view title() const noexcept = 0;

		virtual void setTitle(const string_view title_) = 0;

	public:
		/**
		 * Brings the window to the front and gives it the input focus.
		 */
		virtual void raise() = 0;

		/** Asks the window to close like Alt+F4 does; the window is still alive when this returns. */
		virtual void requestClose() = 0;

	public:
		/** Areas of a custom frame that drag the window; ignored with the native frame. */
		virtual void setDragAreas(mref<WindowDragAreas> areas_) = 0;

	private:
		StatelessEventEmitter<PlatformWindowGeometryEvent> _geometryEmitter;

	public:
		[[nodiscard]] ref<const decltype(_geometryEmitter)> geometryEmitter() const noexcept;

		[[nodiscard]] ref<decltype(_geometryEmitter)> geometryEmitter() noexcept;

	private:
		StatelessEventEmitter<PlatformResizeEvent> _resizeEmitter;

	public:
		[[nodiscard]] cref<decltype(_resizeEmitter)> resizeEmitter() const noexcept;

		[[nodiscard]] ref<decltype(_resizeEmitter)> resizeEmitter() noexcept;
	};
}
