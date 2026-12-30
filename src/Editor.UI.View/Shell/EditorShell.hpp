#pragma once

#include "GeometryUpdate.hpp"
#include "HeaderBar.hpp"
#include "PanelRegistry.hpp"
#include "ShellLayoutFile.hpp"
#include "ShellWindowFactory.hpp"
#include "StatusFooter.hpp"
#include "WindowRestore.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	/** The default project dock: hierarchy | viewport over asset browser | properties. */
	[[nodiscard]] extern ProjectShellState makeDefaultProjectState();

	/**
	 * Owns the dock areas of the editor windows, the per project layout state and its debounced persistence.
	 */
	class EditorShell {
	public:
		EditorShell(
			ref<engine::reflow::EventRouter> router_,
			ref<PanelRegistry> registry_,
			ref<engine::reflow::uikit::NotificationCenter> center_,
			ref<engine::reflow::UiQueue> queue_,
			sptr<engine::reflow::uikit::TooltipService> tooltips_,
			std::filesystem::path layoutFile_
		);

		EditorShell(ref<const EditorShell>) = delete;

		~EditorShell();

	private:
		struct Mounted {
			String id;
			wptr<engine::reflow::Window> window;
			sptr<engine::reflow::uikit::DockArea> area;
			sptr<HeaderBar> header;
			sptr<StatusFooter> footer;
			sptr<engine::reflow::Widget> content;
			Vector<std::pair<engine::reflow::uikit::PanelId, u64>> known;
		};

		/** A tear-out in flight: the window id is reserved when it starts, the record joins the layout on adoption. */
		struct TearOut {
			engine::reflow::uikit::PanelId panel;
			String source;
			WindowRecord record;
		};

	private:
		ref<engine::reflow::EventRouter> _router;
		ref<PanelRegistry> _registry;
		ref<engine::reflow::uikit::NotificationCenter> _center;
		ref<engine::reflow::UiQueue> _queue;
		std::filesystem::path _file;

		ShellLayout _layout;
		String _project;
		bool _hasProject = false;
		DenseMap<String, PanelPlace> _placement;

		std::function<sptr<engine::reflow::Widget>(mref<sptr<engine::reflow::Widget>>)> _wrap;
		std::function<void(mref<sptr<engine::reflow::Widget>>)> _sceneRelease;
		ShellWindowFactory _factory;

		Vector<Mounted> _windows;
		Vector<std::pair<engine::reflow::uikit::PanelId, sptr<engine::reflow::Widget>>> _pending;
		Opt<engine::reflow::uikit::DialogHandle> _dialog;

		/** Cleared by unmount; deferred jobs hold it weakly and do nothing once it is false or gone. */
		sptr<std::atomic_bool> _live = make_sptr<std::atomic_bool>(false);
		/** Records of kinds nobody registers, kept so a missing plugin loses nothing. */
		Vector<DocumentRecord> _orphans;

		u64 _ticker = 0uLL;

		/** Registered with the router and ticked from mount to unmount; the service cannot deregister itself. */
		sptr<engine::reflow::uikit::TooltipService> _tooltips;
		u64 _tooltipTicker = 0uLL;
		bool _tooltipsObserved = false;

	public:
		/** Called before mount; unset: the content is set as is. */
		void setRootWrap(std::function<sptr<engine::reflow::Widget>(mref<sptr<engine::reflow::Widget>>)> wrap_);

		/** Receives widgets of rendersScene kinds the dock drops; unset: dropped inline. unmount() never calls it. */
		void setSceneRelease(std::function<void(mref<sptr<engine::reflow::Widget>>)> release_);

		/** Called before mount; unset: panels cannot be torn out and stored secondary windows stay closed. */
		void setWindowFactory(mref<ShellWindowFactory> factory_);

		void mount(ref<const sptr<engine::reflow::Window>> window_);

		void unmount();

		void switchProject(const StringView project_);

		[[nodiscard]] ref<const String> project() const noexcept;

		[[nodiscard]] ref<const engine::reflow::uikit::DockTree> tree(const StringView windowId_) const;

		[[nodiscard]] ref<engine::reflow::uikit::DockArea> area(const StringView windowId_);

		void openPanel(const StringView kind_, const StringView key_);

		void showToolPanel(const StringView kind_);

		/** Focus moves to restoreFocus_ only when the dialog actually opens; closing the dialog restores it. */
		void resetLayout(sptr<engine::reflow::Widget> restoreFocus_ = nullptr);

		void tick(const std::chrono::steady_clock::time_point now_);

		void saveNow();

		[[nodiscard]] ref<const ShellLayout> layout() const noexcept;

		[[nodiscard]] ref<engine::reflow::uikit::TooltipService> tooltips() noexcept;

	private:
		[[nodiscard]] ptr<Mounted> mounted(const StringView windowId_);

		[[nodiscard]] ptr<const Mounted> mounted(const StringView windowId_) const;

		bool _dirty = false;
		bool _writeFailed = false;
		Opt<std::chrono::steady_clock::time_point> _deadline = None;

	private:
		void applyState(ref<const ProjectShellState> state_);

		void changed(ref<Mounted> window_);

		void capture();

		[[nodiscard]] Opt<PanelPlace> placementFor(const StringView kind_);

		[[nodiscard]] sptr<engine::reflow::uikit::DockArea> makeArea(
			ref<const sptr<engine::reflow::Window>> window_,
			const StringView windowId_
		);

		/** Opens the native window through the factory and mounts an empty dock into it. */
		[[nodiscard]] ptr<Mounted> openSecondary(const StringView windowId_, ref<const WindowRecord> record_);

		/** Places an already opened window and mounts an empty dock into it; never fails. */
		ptr<Mounted> adoptSecondary(
			const StringView windowId_,
			ref<const sptr<engine::reflow::Window>> window_,
			ref<const WindowRecord> record_
		);

		/** The window the panel can be torn out of; nullptr: no factory, the kind stays docked or the panel is not there. */
		[[nodiscard]] ptr<Mounted> tearOutSource(ref<const engine::reflow::uikit::PanelId> panel_, const StringView source_);

		[[nodiscard]] TearOut reserveTearOut(
			ref<const engine::reflow::uikit::PanelId> panel_,
			const StringView source_,
			const math::vec2 screen_
		);

		/** Inline path: opens the window and adopts it at once. */
		void tearOut(ref<const engine::reflow::uikit::PanelId> panel_, const StringView source_, const math::vec2 screen_);

		/** Deferred path: the posted job only opens the window, the adoption runs on the UI queue. */
		void postTearOut(mref<TearOut> job_);

		/** Moves the panel into the opened window; false: the tear-out is stale, the caller hands the window to close. */
		[[nodiscard]] bool adoptTearOut(ref<const TearOut> job_, ref<const sptr<engine::reflow::Window>> window_);

		/** Unhooks the window, keeps its record; now_: closeNow (shutdown) instead of the deferred close. */
		void retireSecondary(const StringView windowId_, const bool now_);

		/** Written by the listeners (Input tick stage, a scheduler worker), drained by tick: the listeners stay cheap. */
		concurrent::SpinMutex _geometryMtx;
		Opt<GeometryUpdate> _geometryPending = None;
		std::atomic_bool _displaysChanged = false;
		u64 _geometryListener = 0uLL;
		u64 _displayListener = 0uLL;

	private:
		void attachGeometry(ref<engine::reflow::Window> window_);

		void detachGeometry();

		void drainGeometry(const bool apply_);
	};

	/** Saves, then unmounts host and shell: the one orderly path before the shell objects are destroyed. */
	extern void unmountShellUi(ref<EditorShell> shell_, ref<engine::reflow::uikit::NotificationHost> host_);
}
