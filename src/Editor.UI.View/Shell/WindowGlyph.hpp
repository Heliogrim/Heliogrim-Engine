#pragma once

#include "WindowGlyphKind.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/**
	 * Line drawing on a window button, in the shapes Windows uses: a line, a square, two layered squares and a cross.
	 */
	class WindowGlyph final :
		public InheritMeta<WindowGlyph, engine::reflow::uikit::Surface> {
	public:
		using this_type = WindowGlyph;

	public:
		explicit WindowGlyph(const WindowGlyphKind kind_);

		~WindowGlyph() override;

	private:
		WindowGlyphKind _kind;

	public:
		void render(const ptr<engine::reflow::ReflowCommandBuffer> cmd_) override;

		[[nodiscard]] WindowGlyphKind kind() const noexcept;
	};
}
