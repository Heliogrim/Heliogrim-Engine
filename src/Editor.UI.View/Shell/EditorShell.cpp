#include "EditorShell.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Platform;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

/**/

namespace {
	// shortcut: layouts do not resolve theme box rules, so the body padding is a constant, move it to the theme with them.
	constexpr auto bodyPadding = Padding { 10.F, 8.F, 10.F, 8.F };

	[[nodiscard]] bool isDocument(ref<const PanelRegistry> registry_, ref<const PanelId> id_);

	[[nodiscard]] sptr<Widget> makePlaceholder(ref<const PanelId> id_);

	[[nodiscard]] sptr<Widget> makeShell(ref<const sptr<DockArea>> area_, sptr<Widget> above_, sptr<Widget> below_);

	void applyPlacement(ref<engine::platform::NativeWindow> native_, ref<const WindowRecord> record_);

	void recordNative(ref<WindowRecord> record_, ref<engine::platform::NativeWindow> native_);

	/** Holds a window opened for a tear-out until the shell adopts it; dropped unadopted, it goes to close. */
	class OpenedWindow final {
	public:
		using close_type = std::function<void(mref<sptr<Window>>, mref<sptr<DockArea>>)>;

		OpenedWindow(mref<sptr<Window>> window_, close_type close_) :
			window(::hg::move(window_)),
			_close(::hg::move(close_)) {}

		OpenedWindow(ref<const OpenedWindow>) = delete;

		~OpenedWindow() {
			if (window != nullptr && _close) { _close(::hg::move(window), nullptr); }
		}

	public:
		sptr<Window> window;

	private:
		close_type _close;
	};
}

/**/

ProjectShellState editor::ui::makeDefaultProjectState() {
	auto stack = [](const u64 id_, const StringView kind_) {
		return DockNode { DockStack { .id = id_, .panels = { PanelId { String { kind_ }, String {} } }, .active = 0u } };
	};

	auto nodes = Vector<DockNode> {};
	nodes.push_back(
		DockSplit { .id = 1uLL, .axis = SplitAxis::eVertical, .children = { 2uLL, 6uLL }, .fractions = { 0.6F, 0.4F } }
	);
	nodes.push_back(
		DockSplit {
			.id = 2uLL, .axis = SplitAxis::eHorizontal, .children = { 3uLL, 4uLL, 5uLL }, .fractions = { 0.2F, 0.58F, 0.22F }
		}
	);
	nodes.push_back(stack(3uLL, "editor.scene-hierarchy"));
	nodes.push_back(stack(4uLL, "editor.scene-viewport"));
	nodes.push_back(stack(5uLL, "editor.properties"));
	nodes.push_back(stack(6uLL, "editor.asset-browser"));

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
	sptr<TooltipService> tooltips_,
	std::filesystem::path layoutFile_
) :
	_router(router_),
	_registry(registry_),
	_center(center_),
	_queue(queue_),
	_file(::hg::move(layoutFile_)),
	_tooltips(::hg::move(tooltips_)) {
	::hg::assertd(_tooltips != nullptr);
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

void EditorShell::setWindowFactory(mref<ShellWindowFactory> factory_) {
	_factory = ::hg::move(factory_);
}

void EditorShell::mount(ref<const sptr<Window>> window_) {
	::hg::assertd(mounted(mainWindowId) == nullptr);
	_live = make_sptr<std::atomic_bool>(true);

	auto area = makeArea(window_, mainWindowId);

	auto header = HeaderBar::make(_router, wptr<Window> { window_ }, *this, _registry);
	auto footer = StatusFooter::make(_router, wptr<Window> { window_ }, _center);
	auto content = makeShell(area, header, footer);
	if (_wrap) { content = _wrap(::hg::move(content)); }
	window_->setContent(content);

	_windows.push_back(
		Mounted { .id = String { mainWindowId }, .window = window_, .area = area, .header = header, .footer = footer, .content = ::hg::move(content), .known = {} }
	);

	attachGeometry(*window_);

	if (_ticker == 0uLL) {
		// 0 after the queue was cleared: no ticker, no debounce, saveNow still works.
		_ticker = _queue.addTicker([this]() { tick(std::chrono::steady_clock::now()); });
	}

	if (not _tooltipsObserved) {
		_router.addObserver(_tooltips.get());
		_tooltipsObserved = true;
	}

	if (_tooltipTicker == 0uLL) {
		// 0 after the queue was cleared: the bubble never opens, the observer is still removed on unmount.
		_tooltipTicker = _queue.addTicker([this]() { _tooltips->tick(std::chrono::steady_clock::now()); });
	}
}

void EditorShell::unmount() {
	_live->store(false);

	// Idempotent: the destructor runs it again after an explicit unmount.
	detachGeometry();

	if (_ticker != 0uLL) {
		_queue.removeTicker(_ticker);
		_ticker = 0uLL;
	}

	if (_tooltipTicker != 0uLL) {
		// Waits for a running tick first, so nothing touches the service while it is torn down below.
		_queue.removeTicker(_tooltipTicker);
		_tooltipTicker = 0uLL;
	}

	if (_tooltipsObserved) {
		// The destructor of the service cannot deregister; clear closes the open bubble.
		_router.removeObserver(_tooltips.get());
		_tooltips->clear();
		_tooltipsObserved = false;
	}

	if (_dialog.has_value()) {
		auto handle = ::hg::move(_dialog).value();
		_dialog = None;
		closeDialog(_router, handle);
	}

	// Quit with a torn-out window open: closeNow, the deferred path would outlive the shell.
	for (auto& id : _windows | std::views::transform(&Mounted::id) | std::ranges::to<Vector<String>>()) {
		if (id != mainWindowId) { retireSecondary(id, true); }
	}

	for (auto& entry : _windows) {
		auto host = sptr<Widget> { entry.area };
		_router.closePopupOf(host);
		if (entry.header != nullptr) { entry.header->closePopups(); }
		if (entry.footer != nullptr) { entry.footer->closePopups(); }
		entry.area->closeOverlays();
		entry.area->onContentReleased = nullptr;
		entry.area->onChanged = nullptr;
		entry.area->onTearOut = nullptr;
		entry.area->canTearOut = nullptr;
		entry.area->makeTabIcon = nullptr;
		if (const auto window = entry.window.lock()) { window->setContent(NullWidget::instance()); }
		entry.content.reset();
		entry.header.reset();
		entry.footer.reset();
		entry.area.reset();
		entry.window.reset();
	}

	_windows.clear();
	_pending.clear();
	_orphans.clear();
	_hasProject = false;
	_project.clear();
	_dirty = false;
	_deadline = None;
}

void EditorShell::switchProject(const StringView project_) {
	::hg::assertd(not _windows.empty());
	if (_hasProject && _project == project_) { return; }

	// applyState closes the old project's secondary windows and opens the new one's.
	if (_hasProject) { capture(); }

	_project = String { project_ };
	_hasProject = true;

	const auto found = _layout.projects.find(_project);
	applyState(found != _layout.projects.end() ? found->second : makeDefaultProjectState());
}

ref<const String> EditorShell::project() const noexcept { return _project; }

ref<const DockTree> EditorShell::tree(const StringView windowId_) const {
	const auto* entry = mounted(windowId_);
	if (entry == nullptr) { ::hg::panic("EditorShell::tree: unknown window."); }

	return entry->area->tree();
}

ref<DockArea> EditorShell::area(const StringView windowId_) {
	auto* entry = mounted(windowId_);
	if (entry == nullptr) { ::hg::panic("EditorShell::area: unknown window."); }

	return *entry->area;
}

void EditorShell::openPanel(const StringView kind_, const StringView key_) {
	::hg::assertd(mounted(mainWindowId) != nullptr && _hasProject);

	auto id = PanelId { String { kind_ }, String { key_ } };
	for (auto& entry : _windows) {
		if (entry.area->tree().stackOf(id).has_value()) {
			entry.area->open(::hg::move(id), None);
			return;
		}
	}

	const auto kind = _registry.find(kind_);
	::hg::assertd(kind.has_value());
	if (not kind.has_value()) { return; }

	auto widget = kind->make(id, StringView {});
	if (widget == nullptr) { return; }

	_pending.emplace_back(id, ::hg::move(widget));

	auto place = placementFor(kind_);
	auto* target = place.has_value() ? mounted(place->window) : nullptr;
	auto stack = Opt<u64> { None };
	if (target != nullptr) {
		stack = place->stack;

	} else {
		target = mounted(mainWindowId);
		const auto viewport = target->area->tree().stackOf(PanelId { "editor.scene-viewport", String {} });
		stack = viewport.has_value() ? viewport : target->area->tree().stacks().front();
	}

	const auto windowId = target->id;
	target->area->open(PanelId { id }, stack);
	// open failing to consume the pending widget would leak it into the next open of the same id
	std::erase_if(_pending, [&](const auto& entry_) { return entry_.first == id; });

	// A reopened secondary window that stayed empty has nothing to show.
	if (windowId != mainWindowId) {
		const auto* entry = mounted(windowId);
		if (entry != nullptr && not entry->area->tree().stackOf(id).has_value()) { retireSecondary(windowId, false); }
	}
}

void EditorShell::showToolPanel(const StringView kind_) {
	::hg::assertd(mounted(mainWindowId) != nullptr && _hasProject);

	const auto id = PanelId { String { kind_ }, String {} };
	// Torn out: the panel leaves its window first, then returns through the open order into main.
	const auto torn = ::hg::FindIf(_windows, [&](const auto& w_) {
		return w_.id != mainWindowId && w_.area->tree().stackOf(id).has_value();
	});
	if (torn != _windows.end()) {
		auto& area = *torn->area;
		// close can retire the window: nothing of `torn` is touched afterwards.
		_placement.erase(String { kind_ });
		area.close(id);
	}

	auto* main = mounted(mainWindowId);
	if (main->area->tree().collapsed(id) != EdgeStrip::eNone) { main->area->setCollapsed(id, EdgeStrip::eNone); }
	openPanel(kind_, StringView {});
}

void EditorShell::resetLayout(sptr<engine::reflow::Widget> restoreFocus_) {
	auto* main = mounted(mainWindowId);
	::hg::assertd(main != nullptr);
	if (_dialog.has_value()) { return; }

	auto window = main->window.lock();
	::hg::assertd(window != nullptr);

	if (restoreFocus_ != nullptr) { _router.focus(window, restoreFocus_); }

	_dialog = showDialog(
		_router,
		window,
		confirmDialog("Reset layout?", "Every panel returns to its default place.", "Reset", true),
		[this](const u32 button_) {
			_dialog = None;
			if (button_ == 1u) {
				applyState(makeDefaultProjectState());
				// setTree fires no onChanged, the debounce needs the mark.
				_dirty = true;
			}
		}
	);
}

void EditorShell::tick(const std::chrono::steady_clock::time_point now_) {
	drainGeometry(true);
	if (const auto* main = mounted(mainWindowId); main != nullptr) { main->header->syncWindow(); }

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

ref<const ShellLayout> EditorShell::layout() const noexcept { return _layout; }

ref<TooltipService> EditorShell::tooltips() noexcept { return *_tooltips; }

ptr<EditorShell::Mounted> EditorShell::mounted(const StringView windowId_) {
	const auto it = ::hg::FindIf(_windows, [&](const auto& w_) { return w_.id == windowId_; });
	return it == _windows.end() ? nullptr : std::addressof(*it);
}

ptr<const EditorShell::Mounted> EditorShell::mounted(const StringView windowId_) const {
	const auto it = ::hg::FindIf(_windows, [&](const auto& w_) { return w_.id == windowId_; });
	return it == _windows.end() ? nullptr : std::addressof(*it);
}

void EditorShell::applyState(ref<const ProjectShellState> state_) {
	_placement = state_.lastPlacement;

	// Old widgets go before the first make (ruling C2); stored state makes a close prompt moot.
	for (auto& id : _windows | std::views::transform(&Mounted::id) | std::ranges::to<Vector<String>>()) {
		if (id != mainWindowId) { retireSecondary(id, false); }
	}
	for (auto& entry : _windows) { entry.area->setTree(DockTree::single()); }
	_pending.clear();
	_orphans.clear();

	if (_factory.open) {
		for (const auto& dock : state_.windows) {
			if (dock.id == mainWindowId) { continue; }

			auto record = std::ranges::find_if(_layout.geometry, [&](const auto& r_) { return r_.id == dock.id; });
			if (record == _layout.geometry.end()) {
				_layout.geometry.push_back(WindowRecord { .id = dock.id, .size = math::ivec2 { 640, 480 } });
				record = std::prev(_layout.geometry.end());
			}

			// Mounted empty; the populate loop below fills it like main.
			(void)openSecondary(dock.id, *record);
		}
	}

	// A stored window that did not open (no window factory, or open failed) hands its panels to main.
	auto windows = state_.windows;
	const auto main = std::ranges::find_if(windows, [](const auto& w_) { return w_.id == mainWindowId; });
	for (const auto& dock : windows) {
		if (dock.id == mainWindowId || mounted(dock.id) != nullptr || main == windows.end()) { continue; }

		const auto target = main->dock.stacks().front();
		const auto& stack = std::get<DockStack>(*main->dock.node(target));
		const auto active = stack.panels.empty() ? None : Some(PanelId { stack.panels[stack.active] });
		for (const auto& stackId : dock.dock.stacks()) {
			for (const auto& panel : std::get<DockStack>(*dock.dock.node(stackId)).panels) {
				if (main->dock.stackOf(panel).has_value()) { continue; }

				main->dock.insertIntoStack(target, PanelId { panel }, None);
			}
		}
		// Folded panels join behind main's active tab, never in front of it.
		if (active.has_value()) { main->dock.activate(active.value()); }
	}

	for (auto& entry : _windows) {
		const auto dock = std::ranges::find_if(windows, [&](const auto& w_) { return w_.id == entry.id; });
		if (dock == windows.end()) { continue; }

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

	// A stored window whose documents are all gone has nothing to show.
	for (auto& id : _windows | std::views::transform(&Mounted::id) | std::ranges::to<Vector<String>>()) {
		const auto* entry = mounted(id);
		if (id != mainWindowId && entry->known.empty()) { retireSecondary(id, false); }
	}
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

void EditorShell::capture() {
	if (not _hasProject || _windows.empty()) { return; }

	// Secondary windows move without a listener: their record is read when it is stored.
	for (const auto& entry : _windows) {
		const auto window = entry.id != mainWindowId ? entry.window.lock() : nullptr;
		if (window == nullptr || window->nativeWindow() == nullptr) { continue; }

		const auto record = std::ranges::find_if(_layout.geometry, [&](const auto& r_) { return r_.id == entry.id; });
		if (record != _layout.geometry.end()) { recordNative(*record, *window->nativeWindow()); }
	}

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

Opt<PanelPlace> EditorShell::placementFor(const StringView kind_) {
	const auto found = _placement.find(String { kind_ });
	if (found == _placement.end()) { return None; }

	const auto place = found->second;

	auto* target = mounted(place.window);
	if (target == nullptr) {
		// A closed secondary window keeps its record: documents reopen it, tool panels return to main.
		if (place.window == mainWindowId || not _factory.open || not isDocument(_registry, PanelId { String { kind_ }, String {} })) { return None; }

		const auto record = ::hg::FindIf(_layout.geometry, [&](const auto& r_) { return r_.id == place.window; });
		if (record == _layout.geometry.end()) { return None; }

		target = openSecondary(place.window, *record);
		if (target == nullptr) { return None; }

		return PanelPlace { .window = place.window, .stack = target->area->tree().stacks().front() };
	}

	const auto stacks = target->area->tree().stacks();
	if (std::ranges::find(stacks, place.stack) != stacks.end()) { return place; }

	if (place.window == mainWindowId) { return None; }

	return PanelPlace { .window = place.window, .stack = stacks.front() };
}

sptr<DockArea> EditorShell::makeArea(ref<const sptr<Window>> window_, const StringView windowId_) {
	auto area = make_sptr<DockArea>(
		_router,
		wptr<Window> { window_ },
		[this](ref<const PanelId> id_) -> sptr<Widget> {
			const auto pending = ::hg::FindIf(_pending, [&](const auto& entry_) { return entry_.first == id_; });
			if (pending != _pending.end()) {
				auto widget = ::hg::move(pending->second);
				_pending.erase(pending);
				return widget;
			}

			const auto kind = _registry.find(id_.kind);
			return kind.has_value() ? kind->make(id_, StringView {}) : makePlaceholder(id_);
		},
		[this](ref<const PanelId> id_) -> String {
			const auto kind = _registry.find(id_.kind);
			if (kind.has_value() && kind->tool) { return kind->title; }

			if (not kind.has_value()) { return id_.key.empty() ? id_.kind : id_.key; }

			return id_.key.empty() ? kind->title : id_.key;
		}
	);

	// Stacks copy the hook when they are built, so it is set before the first setTree.
	area->makeTabIcon = [this](ref<const PanelId> id_, ref<const Widget> host_) -> sptr<Widget> {
		const auto kind = _registry.find(id_.kind);
		const auto icon = kind.has_value() && not kind->icon.empty() ? StringView { kind->icon } : "panel.unknown"sv;

		return makeIcon(icon, EditorUiComponentNames::tabIcon, host_);
	};

	area->setTree(DockTree::single());
	area->onContentReleased = [this](ref<const PanelId> id_, mref<sptr<Widget>> widget_) {
		const auto kind = _registry.find(id_.kind);
		if (kind.has_value() && kind->rendersScene && _sceneRelease) { _sceneRelease(::hg::move(widget_)); }
	};
	area->canTearOut = [this](ref<const PanelId> id_) { return static_cast<bool>(_factory.open) && _registry.canTearOut(id_.kind); };
	area->onTearOut = [this, source = String { windowId_ }](ref<const PanelId> id_, const math::vec2 screen_) {
		if (not _factory.post) {
			tearOut(id_, source, screen_);
			return;
		}

		// Runs from an input handler and the window open parks its fiber: deferred, everything re-checked on adoption.
		if (tearOutSource(id_, source) == nullptr) { return; }

		postTearOut(reserveTearOut(id_, source, screen_));
	};
	// The window id, not a reference: _windows grows with secondary windows.
	area->onChanged = [this, id = String { windowId_ }]() {
		auto* entry = mounted(id);
		if (entry == nullptr) { return; }

		changed(*entry);
		if (id == mainWindowId) { return; }

		const auto isEmpty = [this](const String& id_) {
			auto* const live = mounted(id_);
			if (live == nullptr) { return false; }

			const auto& tree = live->area->tree();
			return std::ranges::none_of(tree.stacks(), [&](const u64 stack_) {
				return not std::get<DockStack>(*tree.node(stack_)).panels.empty();
			});
		};
		// Posted: retiring drops this very callback and the area it runs inside of. Re-checked then: the window may be gone or refilled.
		if (isEmpty(id)) { _queue.post([this, id, isEmpty]() { if (isEmpty(id)) { retireSecondary(id, false); } }); }
	};

	return area;
}

ptr<EditorShell::Mounted> EditorShell::openSecondary(const StringView windowId_, ref<const WindowRecord> record_) {
	if (not _factory.open) { return nullptr; }

	const auto window = _factory.open(windowId_, record_);
	if (window == nullptr) { return nullptr; }

	return adoptSecondary(windowId_, window, record_);
}

ptr<EditorShell::Mounted> EditorShell::adoptSecondary(
	const StringView windowId_,
	ref<const sptr<Window>> window_,
	ref<const WindowRecord> record_
) {
	const auto window = window_;
	if (auto native = window->nativeWindow(); native != nullptr) { applyPlacement(*native, record_); }

	auto area = makeArea(window, windowId_);
	auto content = makeShell(area, nullptr, nullptr);
	if (_wrap) { content = _wrap(::hg::move(content)); }
	window->setContent(content);

	_windows.push_back(
		Mounted { .id = String { windowId_ }, .window = window, .area = area, .header = nullptr, .footer = nullptr, .content = ::hg::move(content), .known = {} }
	);

	return std::addressof(_windows.back());
}

ptr<EditorShell::Mounted> EditorShell::tearOutSource(ref<const PanelId> panel_, const StringView source_) {
	if (not _factory.open || not _registry.canTearOut(panel_.kind)) { return nullptr; }

	auto* source = mounted(source_);
	if (source == nullptr || not source->area->tree().stackOf(panel_).has_value()) { return nullptr; }

	return source;
}

EditorShell::TearOut EditorShell::reserveTearOut(ref<const PanelId> panel_, const StringView source_, const math::vec2 screen_) {
	return TearOut {
		.panel = panel_,
		.source = String { source_ },
		.record = WindowRecord {
			.id = "w" + std::to_string(_layout.nextWindowId++),
			.offset = math::ivec2 { static_cast<s32>(screen_.x), static_cast<s32>(screen_.y) },
			.size = math::ivec2 { 640, 480 }
		}
	};
}

void EditorShell::tearOut(ref<const PanelId> panel_, const StringView source_, const math::vec2 screen_) {
	if (tearOutSource(panel_, source_) == nullptr) { return; }

	const auto job = reserveTearOut(panel_, source_, screen_);
	auto window = _factory.open(job.record.id, job.record);
	if (window == nullptr) {
		--_layout.nextWindowId;
		return;
	}

	auto opened = OpenedWindow { ::hg::move(window), _factory.close };
	if (adoptTearOut(job, opened.window)) { opened.window.reset(); }
}

void EditorShell::postTearOut(mref<TearOut> job_) {
	// Phase 1 (Teardown stage, may park): opens the native window, touches no shell state. A reserved id that never
	// gets adopted stays unused; the counter only has to stay unique.
	_factory.post(
		[this, live = wptr<std::atomic_bool> { _live }, queue = std::addressof(_queue), open = _factory.open,
			close = _factory.close, job = ::hg::move(job_)]() {
			if (const auto alive = live.lock(); alive == nullptr || not alive->load()) { return; }

			auto window = open(job.record.id, job.record);
			if (window == nullptr) { return; }

			// Phase 2 (UI queue, never parks): `this` only after the live check. Stale, dropped or failed: the guard closes the window.
			auto opened = make_sptr<OpenedWindow>(::hg::move(window), close);
			queue->post(
				[this, live, job, opened]() {
					const auto alive = live.lock();
					if (alive == nullptr || not alive->load()) { return; }

					if (adoptTearOut(job, opened->window)) { opened->window.reset(); }
				}
			);
		}
	);
}

bool EditorShell::adoptTearOut(ref<const TearOut> job_, ref<const sptr<Window>> window_) {
	if (window_ == nullptr || mounted(job_.record.id) != nullptr) { return false; }

	// Re-resolved: the panel may have been closed, moved or torn out by an earlier job since this one was posted.
	auto* source = tearOutSource(job_.panel, job_.source);
	if (source == nullptr) { return false; }

	const auto& panel = job_.panel;
	const auto& windowId = job_.record.id;
	const auto kind = _registry.find(panel.kind);
	const auto content = source->area->content(panel);
	const auto state = kind.has_value() && kind->saveState && content != nullptr ? kind->saveState(*content) : String {};

	_layout.geometry.push_back(job_.record);
	std::ignore = adoptSecondary(windowId, window_, _layout.geometry.back());

	// Release before make (C2): the panel leaves its source before the widget exists again.
	source = mounted(job_.source);
	source->area->close(panel);

	auto widget = kind.has_value() ? kind->make(panel, state) : makePlaceholder(panel);
	auto* target = mounted(windowId);
	if (target != nullptr && widget != nullptr) {
		_pending.emplace_back(panel, ::hg::move(widget));
		target->area->open(PanelId { panel }, target->area->tree().stacks().front());
		std::erase_if(_pending, [&](const auto& entry_) { return entry_.first == panel; });
	}

	_dirty = true;

	target = mounted(windowId);
	if (target != nullptr && not target->area->tree().stackOf(panel).has_value()) { retireSecondary(windowId, false); }

	return true;
}

void EditorShell::retireSecondary(const StringView windowId_, const bool now_) {
	// A copy: the id may point into the callback that is dropped below.
	const auto windowId = String { windowId_ };
	const auto it = ::hg::FindIf(_windows, [&](const auto& w_) { return w_.id == windowId; });
	if (it == _windows.end() || windowId == mainWindowId) { return; }

	auto entry = ::hg::move(*it);
	_windows.erase(it);
	_dirty = true;

	auto window = entry.window.lock();
	if (window != nullptr && window->nativeWindow() != nullptr) {
		const auto record = ::hg::FindIf(_layout.geometry, [&](const auto& r_) { return r_.id == windowId; });
		if (record != _layout.geometry.end()) { recordNative(*record, *window->nativeWindow()); }
	}

	auto host = sptr<Widget> { entry.area };
	_router.closePopupOf(host);
	entry.area->closeOverlays();
	entry.area->onChanged = nullptr;
	entry.area->onTearOut = nullptr;
	entry.area->canTearOut = nullptr;
	entry.area->makeTabIcon = nullptr;
	// the scene release would outlive the shell
	if (now_) { entry.area->onContentReleased = nullptr; }
	entry.area->setTree(DockTree::single());
	entry.area->onContentReleased = nullptr;
	if (window != nullptr) { window->setContent(NullWidget::instance()); }
	entry.content.reset();
	host.reset();

	// Retire runs from the queue, never from inside the area's own callbacks, so dropping the area here is safe.
	if (window == nullptr) { return; }

	if (now_) {
		entry.area.reset();
		if (_factory.closeNow) { _factory.closeNow(::hg::move(window)); }

	} else if (_factory.close) {
		_factory.close(::hg::move(window), ::hg::move(entry.area));
	}
}

void EditorShell::attachGeometry(ref<Window> window_) {
	// Headless (no native window or no platform): nothing to record or restore.
	auto native = window_.nativeWindow();
	auto plat = engine::Platform::get();
	if (native == nullptr || not plat.has_value()) { return; }

	const auto stored = std::ranges::find_if(_layout.geometry, [](const auto& r_) { return r_.id == mainWindowId; });
	if (stored != _layout.geometry.end()) { applyPlacement(*native, *stored); }

	_geometryListener = native->geometryEmitter().on([this](ref<const engine::platform::PlatformWindowGeometryEvent> event_) {
		withLock(
			_geometryMtx,
			[&] { _geometryPending = GeometryUpdate { .offset = event_.offset, .size = event_.size, .maximized = event_.maximized }; }
		);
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
			auto& emitter = window->nativeWindow()->geometryEmitter();
			emitter.remove(_geometryListener);
			emitter.waitIdle(_geometryListener);
		}
		_geometryListener = 0uLL;
	}

	if (_displayListener != 0uLL) {
		if (auto plat = engine::Platform::get(); plat.has_value()) {
			auto& emitter = plat.value().displayChangeEmitter();
			emitter.remove(_displayListener);
			emitter.waitIdle(_displayListener);
		}
		_displayListener = 0uLL;
	}

	_geometryPending = None;
	_displaysChanged.store(false);
}

void EditorShell::drainGeometry(const bool apply_) {
	if (_geometryListener == 0uLL) { return; }

	auto event = withLock(
		_geometryMtx,
		[this]() {
			auto moved = ::hg::move(_geometryPending);
			_geometryPending = None;
			return moved;
		}
	);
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
		// Seed from the live window (monitor included); a maximised first drain leaves the normal rect 0x0, restorePlacement seeds it.
		_layout.geometry.push_back(WindowRecord { .id = String { mainWindowId } });
		stored = std::prev(_layout.geometry.end());
		// The record was just read from the live window: nothing to re-apply.
		std::ignore = mergeGeometry(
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

void editor::ui::unmountShellUi(ref<EditorShell> shell_, ref<NotificationHost> host_) {
	shell_.saveNow();
	host_.unmount();
	shell_.unmount();
}

/**/

namespace {
	bool isDocument(ref<const PanelRegistry> registry_, ref<const PanelId> id_) {
		const auto kind = registry_.find(id_.kind);
		return kind.has_value() && not kind->tool;
	}

	sptr<Widget> makePlaceholder(ref<const PanelId> id_) {
		auto root = make_sptr<uikit::Stack>();

		auto background = make_sptr<Surface>();
		background->component = EditorUiComponentNames::panelPlaceholder;
		root->addChild(::hg::move(background));

		auto text = make_sptr<Text>();
		text->setText(string { "Unknown panel " } + string { id_.kind });
		root->addChild(::hg::move(text));

		return root;
	}

	/** Wraps the area in the padded body, a column of header, body and footer on the n1 base: Stack { base, column }. */
	sptr<Widget> makeShell(ref<const sptr<DockArea>> area_, sptr<Widget> above_, sptr<Widget> below_) {
		auto body = make_sptr<VerticalLayout>();
		body->set<attr::BoxLayout::padding>(bodyPadding);
		body->set<attr::BoxLayout::widthGrow>(1.F);
		body->set<attr::BoxLayout::heightGrow>(1.F);
		body->addChild(area_);

		auto column = make_sptr<VerticalLayout>();
		column->set<attr::BoxLayout::widthGrow>(1.F);
		column->set<attr::FlexLayout::rowGap>(0.F);
		column->set<attr::BoxLayout::heightGrow>(1.F);
		if (above_ != nullptr) { column->addChild(::hg::move(above_)); }
		column->addChild(::hg::move(body));
		if (below_ != nullptr) { column->addChild(::hg::move(below_)); }

		auto base = make_sptr<Surface>();
		base->component = String { EditorUiComponentNames::shellBase };

		auto root = make_sptr<engine::reflow::uikit::Stack>();
		root->set<attr::BoxLayout::widthGrow>(1.F);
		root->set<attr::BoxLayout::heightGrow>(1.F);
		root->addChild(::hg::move(base));
		root->addChild(::hg::move(column));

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

	void recordNative(ref<WindowRecord> record_, ref<engine::platform::NativeWindow> native_) {
		auto plat = engine::Platform::get();
		const auto displays = plat.has_value() ? plat.value().displays() : Vector<engine::platform::DisplayInfo> {};
		(void)mergeGeometry(
			record_,
			GeometryUpdate { .offset = native_.offset(), .size = native_.size(), .maximized = native_.maximized() },
			std::span<const engine::platform::DisplayInfo> { displays }
		);
	}
}
