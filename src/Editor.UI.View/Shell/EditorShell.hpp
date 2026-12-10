#pragma once

#include "PanelRegistry.hpp"
#include "ShellLayoutFile.hpp"
#include "StatusFooter.hpp"
#include "WindowRestore.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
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
			std::filesystem::path layoutFile_
		);

		EditorShell(ref<const EditorShell>) = delete;

		~EditorShell();

	private:
		struct Mounted {
			String id;
			wptr<engine::reflow::Window> window;
			sptr<engine::reflow::uikit::DockArea> area;
			sptr<StatusFooter> footer;
			sptr<engine::reflow::Widget> content;
			Vector<std::pair<engine::reflow::uikit::PanelId, u64>> known;
		};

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
		Vector<Mounted> _windows;
		Vector<std::pair<engine::reflow::uikit::PanelId, sptr<engine::reflow::Widget>>> _pending;
		Opt<engine::reflow::uikit::DialogHandle> _dialog;
		std::function<void(mref<sptr<engine::reflow::Widget>>)> _sceneRelease;
		/** Records of kinds nobody registers, kept so a missing plugin loses nothing. */
		Vector<DocumentRecord> _orphans;
		u64 _ticker = 0uLL;

		bool _dirty = false;
		bool _writeFailed = false;
		Opt<std::chrono::steady_clock::time_point> _deadline = None;

		/** Written by the listeners (Input tick stage, a scheduler worker), drained by tick: the listeners stay cheap. */
		concurrent::SpinMutex _geometryMtx;
		Opt<GeometryUpdate> _geometryPending = None;
		std::atomic_bool _displaysChanged = false;
		u64 _geometryListener = 0uLL;
		u64 _displayListener = 0uLL;

	public:
		/** Called before mount; unset: the content is set as is. */
		void setRootWrap(std::function<sptr<engine::reflow::Widget>(mref<sptr<engine::reflow::Widget>>)> wrap_);

		/** Receives widgets of rendersScene kinds the dock drops; unset: dropped inline. unmount() never calls it. */
		void setSceneRelease(std::function<void(mref<sptr<engine::reflow::Widget>>)> release_);

		void mount(ref<const sptr<engine::reflow::Window>> window_);

		void unmount();

		void switchProject(const StringView project_);

		[[nodiscard]] ref<const String> project() const noexcept;

		[[nodiscard]] ref<const engine::reflow::uikit::DockTree> tree(const StringView windowId_) const;

		[[nodiscard]] ref<engine::reflow::uikit::DockArea> area(const StringView windowId_);

		void openPanel(const StringView kind_, const StringView key_);

		void showToolPanel(const StringView kind_);

		void resetLayout();

		void tick(const std::chrono::steady_clock::time_point now_);

		void saveNow();

		[[nodiscard]] ref<const ShellLayout> layout() const noexcept;

	private:
		[[nodiscard]] ptr<Mounted> mounted(const StringView windowId_);

		[[nodiscard]] ptr<const Mounted> mounted(const StringView windowId_) const;

		void applyState(ref<const ProjectShellState> state_);

		void changed(ref<Mounted> window_);

		void capture();

		[[nodiscard]] Opt<u64> placementFor(StringView kind_) const;

		void attachGeometry(ref<engine::reflow::Window> window_);

		void detachGeometry();

		void drainGeometry(const bool apply_);
	};

	/** Saves, then unmounts host and shell: the one orderly path before the shell objects are destroyed. */
	extern void unmountShellUi(ref<EditorShell> shell_, ref<engine::reflow::uikit::NotificationHost> host_);
}
