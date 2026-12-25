#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Cell;
import Engine.Common;
import Engine.Core;
import Engine.Level;
#endif

namespace hg::editor::ui {
	using CellViewRow = engine::cell::CellSnapshot;

	/**/

	/**
	 * Data of the cell view: the cells of one layer (D 11) with their state, membership and dirty flag.
	 * Holds no view, so the data is testable without a window.
	 */
	class CellViewModel {
	public:
		CellViewModel() noexcept = default;

	private:
		/* The universe-remove listener clears `_cellStreaming` on the engine thread while the UI thread reads it. */
		mutable concurrent::SpinMutex _cellStreamingMtx;
		ptr<engine::cell::CellStreaming> _cellStreaming = nullptr;
		engine::cell::LayerId _layer = engine::cell::surfaceLayer;
		// shortcut: stored only, the editor viewport has no streaming source yet; feed it once the viewport registers one (G-W40.1 viewport source)
		engine::cell::StreamTarget _viewportTarget = engine::cell::StreamTarget::eActive;

		Vector<CellViewRow> _rows;

	public:
		void setCellStreaming(const ptr<engine::cell::CellStreaming> cellStreaming_);

		/* Drops the cell streaming if it belongs to the universe; the universe is about to be torn down. */
		void forgetUniverse(ref<const engine::core::Universe> universe_);

		/* Reads only the end-of-step snapshot of the cell streaming, so any thread may call it. */
		void refresh();

	public:
		void selectLayer(const engine::cell::LayerId layer_);

		/* Inspect mode looks at loaded bytes without activating. */
		void setInspect(const bool inspect_);

		void pin(const engine::cell::CellKey key_);

		void unpin(const engine::cell::CellKey key_);

	public:
		[[nodiscard]] ptr<engine::cell::CellStreaming> cellStreaming() const;

		[[nodiscard]] f64 leafSize() const;

		/* A copy taken under `_cellStreamingMtx`, so a redraw cannot race a universe removal. */
		[[nodiscard]] Vector<engine::cell::LayerDesc> layers() const;

	public:
		[[nodiscard]] engine::cell::LayerId layer() const noexcept;

		[[nodiscard]] engine::cell::StreamTarget viewportTarget() const noexcept;

		/* A copy taken under `_cellStreamingMtx`, so a redraw cannot race a universe removal. */
		[[nodiscard]] Vector<CellViewRow> rows() const;

	public:
		[[nodiscard]] Opt<engine::cell::StreamStats> stats() const;

		[[nodiscard]] Opt<engine::cell::StreamingBudgets> budgets() const;
	};
}
