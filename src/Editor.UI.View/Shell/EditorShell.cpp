#include "EditorShell.hpp"

import std;
import Engine.Common;
import Engine.Reflow;
import Engine.Platform;
import Engine.Reflow.Uikit;

using namespace hg;
using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;

/**/

namespace {
	[[nodiscard]] bool isDocument(cref<PanelRegistry> registry_, cref<PanelId> id_);

	[[nodiscard]] sptr<Widget> makePlaceholder(cref<PanelId> id_);

	void applyPlacement(ref<engine::platform::NativeWindow> native_, ref<const WindowRecord> record_);

}

/**/

ProjectShellState editor::ui::makeDefaultProjectState() {

	auto stack = [](u64 id_, StringView kind_) {
		return DockNode { DockStack { .id = id_, .panels = { PanelId { String { kind_ }, String {} } }, .active = 0u } };
	};

	auto nodes = Vector<DockNode> {};
	nodes.push_back(
		DockSplit {
			.id = 1uLL, .axis = SplitAxis::eHorizontal, .children = { 2uLL, 3uLL, 6uLL }, .fractions = { 0.2F, 0.6F, 0.2F }
		}
	);
	nodes.push_back(stack(2uLL, "editor.scene-hierarchy"));
	nodes.push_back(
		DockSplit { .id = 3uLL, .axis = SplitAxis::eVertical, .children = { 4uLL, 5uLL }, .fractions = { 0.7F, 0.3F } }
	);
	nodes.push_back(stack(4uLL, "editor.scene-viewport"));
	nodes.push_back(stack(5uLL, "editor.asset-browser"));
	nodes.push_back(stack(6uLL, "editor.properties"));

	auto collapsed = Vector<std::pair<PanelId, EdgeStrip>> {};
	auto tree = DockTree::fromNodes(::hg::move(nodes), 1uLL, ::hg::move(collapsed));
	if (not tree.has_value()) { ::hg::panic("makeDefaultProjectState: default dock tree is invalid."); }

	auto state = ProjectShellState {};
	state.windows.push_back(WindowDock { .id = String { mainWindowId }, .dock = ::hg::move(tree).value() });
	return state;
}

EditorShell::EditorShell(
	ref<EventRouter> router_,
	ref<PanelRegistry> registry_,
	ref<NotificationCenter> center_,
	ref<UiQueue> queue_,
	std::filesystem::path layoutFile_
) :
	_router(router_),
	_registry(registry_),
	_center(center_),
	_queue(queue_),
	_file(::hg::move(layoutFile_)) {
	if (not _file.empty()) { _layout = loadOrEmpty(_file, _center); }
}

EditorShell::~EditorShell() {
	if (not _windows.empty()) { unmount(); }
}

void EditorShell::setRootWrap(std::function<sptr<Widget>(mref<sptr<Widget>>)> wrap_) {
	_wrap = ::hg::move(wrap_);
}

void EditorShell::setSceneRelease(std::function<void(mref<sptr<Widget>>)> release_) {
	_sceneRelease = ::hg::move(release_);
}

void EditorShell::mount(ref<const sptr<Window>> window_) {
	::hg::assertd(mounted(mainWindowId) == nullptr);

	auto area = make_sptr<DockArea>(
		_router,
		wptr<Window> { window_ },
		[this](cref<PanelId> id_) -> sptr<Widget> {
			const auto pending = std::ranges::find_if(_pending, [&](const auto& entry_) { return entry_.first == id_; });
			if (pending != _pending.end()) {
				auto widget = ::hg::move(pending->second);
				_pending.erase(pending);
				return widget;
			}
			const auto kind = _registry.find(id_.kind);
			return kind.has_value() ? kind->make(id_, StringView {}) : makePlaceholder(id_);
		},
		[this](cref<PanelId> id_) -> String {
			const auto kind = _registry.find(id_.kind);
			if (kind.has_value() && kind->tool) { return kind->title; }
			if (not kind.has_value()) { return id_.key.empty() ? id_.kind : id_.key; }
			return id_.key.empty() ? kind->title : id_.key;
		}
	);
	area->setTree(DockTree::single());
	area->onContentReleased = [this](cref<PanelId> id_, mref<sptr<Widget>> widget_) {
		const auto kind = _registry.find(id_.kind);
		if (kind.has_value() && kind->rendersScene && _sceneRelease) { _sceneRelease(::hg::move(widget_)); }
	};

	auto footer = StatusFooter::make(_router, wptr<Window> { window_ }, _center, *this, _registry);
	auto column = make_sptr<VerticalLayout>();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	column->set<attr::BoxLayout::heightGrow>(1.F);
	column->addChild(area);
	column->addChild(footer);

	auto content = sptr<Widget> { column };
	if (_wrap) { content = _wrap(::hg::move(content)); }
	window_->setContent(content);

	_windows.push_back(
		Mounted { .id = String { mainWindowId }, .window = window_, .area = area, .footer = footer, .content = ::hg::move(content), .known = {} }
	);
	// The window id, not a reference: _windows grows with secondary windows.
	area->onChanged = [this, id = String { mainWindowId }]() {
		if (auto* entry = mounted(id); entry != nullptr) { changed(*entry); }
	};

	attachGeometry(*window_);

	if (_ticker == 0uLL) {
		// 0 after the queue was cleared: no ticker, no debounce, saveNow still works.
		_ticker = _queue.addTicker([this]() { tick(std::chrono::steady_clock::now()); });
	}
}

void EditorShell::unmount() {

	// Idempotent: the destructor runs it again after an explicit unmount.
	detachGeometry();

	if (_ticker != 0uLL) {
		_queue.removeTicker(_ticker);
		_ticker = 0uLL;
	}

	if (_dialog.has_value()) {
		auto handle = ::hg::move(_dialog).value();
		_dialog = None;
		closeDialog(_router, handle);
	}

	for (auto& entry : _windows) {
		auto host = sptr<Widget> { entry.area };
		_router.closePopupOf(host);
		if (entry.footer != nullptr) { entry.footer->closePopups(); }
		entry.area->closeOverlays();
		entry.area->onContentReleased = nullptr;
		entry.area->onChanged = nullptr;
		if (const auto window = entry.window.lock()) { window->setContent(NullWidget::instance()); }
		entry.content.reset();
		entry.footer.reset();
		entry.area.reset();
		entry.window.reset();
	}
	// shortcut: secondary windows are not closed here, closeNow arrives with Task 13.
	_windows.clear();
	_pending.clear();
	_orphans.clear();
	_hasProject = false;
	_project.clear();
	_wrap = nullptr;
	_dirty = false;
	_deadline = None;
}

void EditorShell::switchProject(StringView project_) {
	::hg::assertd(not _windows.empty());
	if (_hasProject && _project == project_) { return; }

	if (_hasProject) {
		capture();
		// shortcut: secondary windows (Task 13) are not closed here, closing them lands with Task 13.
	}

	_project = String { project_ };
	_hasProject = true;

	const auto found = _layout.projects.find(_project);
	applyState(found != _layout.projects.end() ? found->second : makeDefaultProjectState());
}

void EditorShell::applyState(cref<ProjectShellState> state_) {

	_placement = state_.lastPlacement;

	// Old widgets go before the first make (ruling C2); stored state makes a close prompt moot.
	for (auto& entry : _windows) { entry.area->setTree(DockTree::single()); }
	_pending.clear();
	_orphans.clear();

	for (auto& entry : _windows) {
		const auto dock = std::ranges::find_if(state_.windows, [&](const auto& w_) { return w_.id == entry.id; });
		if (dock == state_.windows.end()) { continue; }

		// Prepare every widget first: a document whose asset is gone (make == nullptr) leaves the tree.
		auto tree = DockTree { dock->dock };
		_pending.clear();
		for (const auto& stackId : dock->dock.stacks()) {
			for (const auto& panel : std::get<DockStack>(*dock->dock.node(stackId)).panels) {
				const auto kind = _registry.find(panel.kind);
				const auto record = std::ranges::find_if(state_.documents, [&](const auto& d_) { return d_.panel == panel; });
				if (not kind.has_value()) {
					if (record != state_.documents.end()) { _orphans.push_back(*record); }
					_pending.emplace_back(panel, makePlaceholder(panel));
					continue;
				}
				auto widget = kind->make(panel, record != state_.documents.end() ? StringView { record->state } : StringView {});
				if (widget == nullptr) {
					tree.remove(panel);
					continue;
				}
				_pending.emplace_back(panel, ::hg::move(widget));
			}
		}

		// Geometry is never touched here.
		entry.area->setTree(::hg::move(tree));
		_pending.clear();

		entry.known.clear();
		for (const auto& stackId : entry.area->tree().stacks()) {
			for (const auto& panel : std::get<DockStack>(*entry.area->tree().node(stackId)).panels) {
				entry.known.emplace_back(panel, stackId);
			}
		}
	}
}

cref<String> EditorShell::project() const noexcept { return _project; }

cref<DockTree> EditorShell::tree(StringView windowId_) const {
	const auto* entry = mounted(windowId_);
	if (entry == nullptr) { ::hg::panic("EditorShell::tree: unknown window."); }
	return entry->area->tree();
}

ref<DockArea> EditorShell::area(StringView windowId_) {
	auto* entry = mounted(windowId_);
	if (entry == nullptr) { ::hg::panic("EditorShell::area: unknown window."); }
	return *entry->area;
}

void EditorShell::changed(ref<Mounted> window_) {
	_dirty = true;

	auto known = Vector<std::pair<PanelId, u64>> {};
	const auto& tree = window_.area->tree();
	for (const auto& stackId : tree.stacks()) {
		for (const auto& panel : std::get<DockStack>(*tree.node(stackId)).panels) {
			const auto before = std::ranges::find_if(window_.known, [&](const auto& k_) { return k_.first == panel; });
			if (before == window_.known.end() || before->second != stackId) {
				_placement[panel.kind] = PanelPlace { .window = window_.id, .stack = stackId };
			}
			known.emplace_back(panel, stackId);
		}
	}
	window_.known = ::hg::move(known);
}

void EditorShell::openPanel(StringView kind_, StringView key_) {
	auto* main = mounted(mainWindowId);
	::hg::assertd(main != nullptr && _hasProject);

	auto id = PanelId { String { kind_ }, String { key_ } };
	if (main->area->tree().stackOf(id).has_value()) {
		main->area->open(::hg::move(id), None);
		return;
	}

	const auto kind = _registry.find(kind_);
	::hg::assertd(kind.has_value());
	if (not kind.has_value()) { return; }
	auto widget = kind->make(id, StringView {});
	if (widget == nullptr) { return; }
	_pending.emplace_back(id, ::hg::move(widget));

	auto target = placementFor(kind_);
	if (not target.has_value()) {
		const auto viewport = main->area->tree().stackOf(PanelId { "editor.scene-viewport", String {} });
		target = viewport.has_value() ? viewport : main->area->tree().stacks().front();
	}
	main->area->open(::hg::move(id), target);
	// open failing to consume the pending widget would leak it into the next open of the same id
	std::erase_if(_pending, [&](const auto& entry_) { return entry_.first == id; });
}

Opt<u64> EditorShell::placementFor(StringView kind_) const {
	const auto place = _placement.find(String { kind_ });
	if (place == _placement.end()) { return None; }

	// shortcut: a record naming a secondary window falls back to main, secondary windows arrive with Task 13.
	if (place->second.window != mainWindowId) { return None; }

	const auto* main = mounted(mainWindowId);
	const auto& tree = main->area->tree();
	const auto stacks = tree.stacks();
	if (std::ranges::find(stacks, place->second.stack) == stacks.end()) { return None; }
	return place->second.stack;
}

void EditorShell::showToolPanel(StringView kind_) {
	auto* main = mounted(mainWindowId);
	::hg::assertd(main != nullptr && _hasProject);

	const auto id = PanelId { String { kind_ }, String {} };
	if (main->area->tree().collapsed(id) != EdgeStrip::eNone) { main->area->setCollapsed(id, EdgeStrip::eNone); }
	openPanel(kind_, StringView {});
}

void EditorShell::resetLayout() {
	auto* main = mounted(mainWindowId);
	::hg::assertd(main != nullptr);
	if (_dialog.has_value()) { return; }

	auto window = main->window.lock();
	::hg::assertd(window != nullptr);

	_dialog = showDialog(
		_router,
		window,
		confirmDialog("Reset layout?", "Every panel returns to its default place.", "Reset", true),
		[this](u32 button_) {
			_dialog = None;
			if (button_ == 1u) {
				applyState(makeDefaultProjectState());
				// setTree fires no onChanged, the debounce needs the mark.
				_dirty = true;
			}
		}
	);
}

void EditorShell::tick(std::chrono::steady_clock::time_point now_) {
	drainGeometry(true);
	if (_dirty) {
		_dirty = false;
		_deadline = now_ + std::chrono::seconds { 1 };
		return;
	}
	if (_deadline.has_value() && now_ >= _deadline.value()) {
		_deadline = None;
		capture();
	}
}

void EditorShell::saveNow() {
	drainGeometry(false);
	capture();
}

void EditorShell::capture() {
	if (not _hasProject || _windows.empty()) { return; }

	auto state = ProjectShellState {};
	for (const auto& entry : _windows) {
		state.windows.push_back(WindowDock { .id = entry.id, .dock = entry.area->tree() });

		const auto& tree = entry.area->tree();
		for (const auto& stackId : tree.stacks()) {
			for (const auto& panel : std::get<DockStack>(*tree.node(stackId)).panels) {
				if (not _registry.find(panel.kind).has_value()) {
					const auto orphan = std::ranges::find_if(_orphans, [&](const auto& d_) { return d_.panel == panel; });
					if (orphan != _orphans.end()) { state.documents.push_back(*orphan); }
					continue;
				}
				if (isDocument(_registry, panel)) {
					const auto kind = _registry.find(panel.kind);
					const auto content = entry.area->content(panel);
					if (kind.has_value() && kind->saveState && content != nullptr) {
						state.documents.push_back(DocumentRecord { .panel = panel, .state = kind->saveState(*content) });
					}
				}
			}
		}
	}
	state.lastPlacement = _placement;
	_layout.projects[_project] = ::hg::move(state);

	if (_file.empty()) { return; }
	const auto written = writeShellLayout(_file, _layout);
	if (not written.has_value()) {
		if (not _writeFailed) {
			_center.post(
				Notice {
					.id = 0uLL,
					.severity = NoticeSeverity::eWarning,
					.origin = NoticeOrigin::eBackground,
					.title = "Shell layout not saved",
					.description = String { written.error().message() },
					.actions = {},
					.progress = nullptr,
					.group = {},
					.posted = std::chrono::steady_clock::now()
				}
			);
		}
		_writeFailed = true;
		return;
	}
	_writeFailed = false;
}

cref<ShellLayout> EditorShell::layout() const noexcept { return _layout; }

void editor::ui::unmountShellUi(ref<EditorShell> shell_, ref<NotificationHost> host_) {
	shell_.saveNow();
	host_.unmount();
	shell_.unmount();
}

void EditorShell::attachGeometry(ref<Window> window_) {
	// Headless (no native window or no platform): nothing to record or restore.
	auto native = window_.nativeWindow();
	auto plat = engine::Platform::get();
	if (native == nullptr || not plat.has_value()) { return; }

	const auto stored = std::ranges::find_if(_layout.geometry, [](const auto& r_) { return r_.id == mainWindowId; });
	if (stored != _layout.geometry.end()) { applyPlacement(*native, *stored); }

	_geometryListener = native->geometryEmitter().on([this](ref<const engine::platform::PlatformWindowGeometryEvent> event_) {
		auto lock = concurrent::SpinLock { _geometryMtx };
		_geometryPending = GeometryUpdate { .offset = event_.offset, .size = event_.size, .maximized = event_.maximized };
	});
	_displayListener = plat.value().displayChangeEmitter().on([this](ref<const engine::platform::PlatformDisplayChangeEvent>) {
		_displaysChanged.store(true);
	});
}

void EditorShell::detachGeometry() {
	drainGeometry(false);
	// The NativeWindow is owned by the surface; WindowManager nulls it on the Window and destroys it (emitter included), so no stale handle is kept.
	if (_geometryListener != 0uLL) {
		const auto* main = mounted(mainWindowId);
		const auto window = main != nullptr ? main->window.lock() : nullptr;
		if (window != nullptr && window->nativeWindow() != nullptr) {
			window->nativeWindow()->geometryEmitter().remove(_geometryListener);
		}
		_geometryListener = 0uLL;
	}
	if (_displayListener != 0uLL) {
		if (auto plat = engine::Platform::get(); plat.has_value()) {
			plat.value().displayChangeEmitter().remove(_displayListener);
		}
		_displayListener = 0uLL;
	}
	_geometryPending = None;
	_displaysChanged.store(false);
}

void EditorShell::drainGeometry(const bool apply_) {
	if (_geometryListener == 0uLL) { return; }

	auto event = Opt<GeometryUpdate> { None };
	{
		auto lock = concurrent::SpinLock { _geometryMtx };
		event = ::hg::move(_geometryPending);
		_geometryPending = None;
	}
	const auto displaysChanged = _displaysChanged.exchange(false);
	if (not event.has_value() && not displaysChanged) { return; }

	const auto* main = mounted(mainWindowId);
	const auto window = main != nullptr ? main->window.lock() : nullptr;
	if (window == nullptr || window->nativeWindow() == nullptr) { return; }
	auto native = window->nativeWindow();

	const auto displays = engine::Platform::get().has_value() ? engine::Platform::get().value().displays() :
		Vector<engine::platform::DisplayInfo> {};
	const auto span = std::span<const engine::platform::DisplayInfo> { displays };

	auto stored = std::ranges::find_if(_layout.geometry, [](const auto& r_) { return r_.id == mainWindowId; });
	if (stored == _layout.geometry.end()) {
		// Seed from the live window (monitor included); a maximised first drain leaves the normal rect 0x0, which is never restored.
		_layout.geometry.push_back(WindowRecord { .id = String { mainWindowId } });
		stored = std::prev(_layout.geometry.end());
		mergeGeometry(
			*stored,
			GeometryUpdate { .offset = native->offset(), .size = native->size(), .maximized = native->maximized() },
			span
		);
	}

	auto rerun = displaysChanged;
	if (event.has_value()) {
		rerun = mergeGeometry(*stored, event.value(), span) || rerun;
		_dirty = true;
	}
	if (apply_ && rerun) { applyPlacement(*native, *stored); }
}

ptr<EditorShell::Mounted> EditorShell::mounted(StringView windowId_) {
	const auto it = std::ranges::find_if(_windows, [&](const auto& w_) { return w_.id == windowId_; });
	return it == _windows.end() ? nullptr : std::addressof(*it);
}

ptr<const EditorShell::Mounted> EditorShell::mounted(StringView windowId_) const {
	const auto it = std::ranges::find_if(_windows, [&](const auto& w_) { return w_.id == windowId_; });
	return it == _windows.end() ? nullptr : std::addressof(*it);
}

/**/

namespace {
	bool isDocument(cref<PanelRegistry> registry_, cref<PanelId> id_) {
		const auto kind = registry_.find(id_.kind);
		return kind.has_value() && not kind->tool;
	}

	sptr<Widget> makePlaceholder(cref<PanelId> id_) {
		auto root = make_sptr<uikit::Stack>();

		auto background = make_sptr<Surface>();
		background->component = "panel-placeholder"sv;
		root->addChild(::hg::move(background));

		auto text = make_sptr<Text>();
		text->setText(string { "Unknown panel " } + string { id_.kind });
		root->addChild(::hg::move(text));
		return root;
	}

	void applyPlacement(ref<engine::platform::NativeWindow> native_, ref<const WindowRecord> record_) {
		auto plat = engine::Platform::get();
		if (not plat.has_value()) { return; }

		const auto displays = plat.value().displays();
		const auto placed = restorePlacement(record_, std::span<const engine::platform::DisplayInfo> { displays });
		if (not placed.apply) { return; }
		native_.setSize(placed.size);
		native_.setOffset(placed.offset);
		if (placed.maximized != native_.maximized()) { native_.setMaximized(placed.maximized); }
	}
}
