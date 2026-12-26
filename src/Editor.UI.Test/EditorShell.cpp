#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Common/__macro.hpp>

#include "TestWindowManager.hpp"
#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

import Editor.Action;
import Editor.Core;
import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Service;
import Editor.UI.View;
import Engine.Common;
import Engine.Input;
import Engine.Platform;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Engine.Scheduler;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		using namespace std::chrono_literals;

		namespace fs = std::filesystem;

		constexpr auto keyEnter = 0x0DU;
		constexpr auto keyEscape = 0x1BU;

		class Probe final :
			public InheritMeta<Probe, Paint> {
		public:
			String key;
			String state;
		};

		[[nodiscard]] PanelId pid(const StringView kind_, const StringView key_ = {}) {
			return PanelId { String { kind_ }, String { key_ } };
		}

		/** Adds a stored document of test.doc to the stack of a project state. */
		void addStored(ref<ProjectShellState> state_, const u64 stack_, const StringView key_);

		[[nodiscard]] u64 defaultStack(const StringView kind_);

		/** Records the keys it receives. */
		class KeyWrapper final :
			public InputBindingProvider {
		public:
			KeyWrapper() : InputBindingProvider(nullptr) {}

			EventReply invokeOnKeyDown(ref<const KeyboardEvent>) override {
				seen = true;
				return EventReply {};
			}

			bool seen = false;
		};

		/** Counts the window commands it receives. */
		struct RecordingNativeWindow final :
			public hg::engine::platform::NativeWindow {
			u32 minimized = 0u;
			u32 closeRequests = 0u;
			u32 dragAreaUpdates = 0u;
			Vector<bool> maximizeRequests;
			hg::engine::platform::WindowDragAreas dragAreas;
			bool isMaximized = false;

			[[nodiscard]] hg::engine::platform::NativeWindowFlags flags() const noexcept override { return {}; }
			[[nodiscard]] math::ivec2 offset() const noexcept override { return { 0, 0 }; }
			[[nodiscard]] math::ivec2 size() const noexcept override { return { 1600, 900 }; }
			[[nodiscard]] string_view title() const noexcept override { return {}; }
			void setTitle(const string_view) override {}
			void raise() override {}
			void setOffset(ref<const math::ivec2>) override {}
			void setSize(ref<const math::ivec2>) override {}
			void setMinimumSize(ref<const math::ivec2>) override {}
			void minimize() override { ++minimized; }
			void requestClose() override { ++closeRequests; }
			void setDragAreas(mref<hg::engine::platform::WindowDragAreas> areas_) override {
				++dragAreaUpdates;
				dragAreas = ::hg::move(areas_);
			}
			void setMaximized(const bool maximized_) override { maximizeRequests.push_back(maximized_); }
			[[nodiscard]] bool maximized() const noexcept override { return isMaximized; }
		};

		struct EditorShell :
			public testing::Test {
			fs::path dir;
			fs::path file;
			UiQueue queue;
			NotificationCenter center { queue };
			PanelRegistry registry;
			Vector<wptr<Widget>> made;
			Vector<String> makeStates;
			Vector<wptr<Widget>> watched;
			Vector<bool> expiredAtMake;
			Vector<sptr<Widget>> collected;
			Vector<std::pair<String, WindowRecord>> opened;
			Vector<sptr<Window>> alive;
			Vector<sptr<Window>> closedWindows;
			Vector<sptr<DockArea>> closedAreas;
			Vector<sptr<Window>> closedNow;
			ReflowState state;
			LayoutContext ctx {
				.localOffset = math::vec2 { 0.F },
				.localSize = math::vec2 { 800.F, 600.F },
				.localScale = 1.F
			};
			RecordingNativeWindow native;
			sptr<Window> window;
			uptr<editor::ui::EditorShell> shell;

			[[nodiscard]] editor::ui::ShellWindowFactory makeFactory() {
				return editor::ui::ShellWindowFactory {
					.open = [this](const StringView id_, ref<const WindowRecord> record_) -> sptr<Window> {
						opened.emplace_back(String { id_ }, record_);
						auto created = make_sptr<Window>();
						created->setClientSize(math::vec2 { 800.F, 600.F });
						alive.push_back(created);
						return created;
					},
					.close = [this](mref<sptr<Window>> window_, mref<sptr<DockArea>> area_) {
						closedWindows.push_back(::hg::move(window_));
						closedAreas.push_back(::hg::move(area_));
					},
					.closeNow = [this](mref<sptr<Window>> window_) { closedNow.push_back(::hg::move(window_)); }
				};
			}

			void useFactory() {
				shell->setWindowFactory(makeFactory());
			}

			/** Tear-outs queue their window-open job in jobs_; the adoption then waits for queue.drain(). */
			void useDeferredFactory(ref<Vector<std::function<void()>>> jobs_) {
				auto factory = makeFactory();
				factory.post = [&jobs_](std::function<void()> job_) { jobs_.push_back(::hg::move(job_)); };
				shell->setWindowFactory(::hg::move(factory));
			}

			[[nodiscard]] bool hasRecord(const StringView id_) const {
				return std::ranges::any_of(shell->layout().geometry, [&](const auto& r_) { return r_.id == id_; });
			}

			void tearOut(ref<const PanelId> panel_, const math::vec2 at_ = math::vec2 { 900.F, 100.F }) {
				shell->area("main").onTearOut(panel_, at_);
			}

			void noteMake() {
				expiredAtMake.push_back(std::ranges::all_of(watched, [](const auto& w_) { return w_.expired(); }));
			}

			[[nodiscard]] static ref<WindowManager> router() {
				return *WindowManager::get();
			}

			void tick() {
				ReflowEngine::tick(state, window, clone(ctx));
			}

			void settle() {
				tick();
				router().route(window, engine::input::event::MouseMoveEvent { math::fvec2 { 1.F, 1.F }, math::fvec2 { 0.F }, 0u, 0u });
				tick();
			}

			void press(const u32 key_) {
				router().route(window, engine::input::event::KeyboardEvent { key_, true, 0u });
			}

			void click(ref<const sptr<Widget>> widget_) {
				const auto at = centreOf(widget_);
				router().route(window, engine::input::event::MouseButtonEvent { at, 1u, true, 0u });
				router().route(window, engine::input::event::MouseButtonEvent { at, 1u, false, 0u });
				tick();
			}

			void hover(ref<const sptr<Widget>> widget_) {
				const auto& layout = widget_->getLayoutState();
				router().route(
					window,
					engine::input::event::MouseMoveEvent {
						math::fvec2 { layout.layoutOffset.x + layout.layoutSize.x * 0.5F, layout.layoutOffset.y + layout.layoutSize.y * 0.5F },
						math::fvec2 { 0.F }, 0u, 0u
					}
				);
				tick();
			}

			void useTheme() {
				shell->setRootWrap(
					[](mref<sptr<Widget>> content_) -> sptr<Widget> {
						auto themes = Vector<engine::reflow::theming::Theme> {};
						themes.emplace_back(editor::ui::makeEditorTheme({}));
						auto provider = make_sptr<ThemeProvider>();
						provider->setChild(::hg::move(content_));
						provider->setProviderThemes(::hg::move(themes));
						return provider;
					}
				);
			}

			void resize(const float width_) {
				window->setClientSize(math::vec2 { width_, 900.F });
				ctx.localSize = math::vec2 { width_, 900.F };
				settle();
			}

			void clickWindowButtons() {
				for (const auto* name : { "header-minimize", "header-maximize", "header-close" }) {
					const auto button = named<ActionButton>(name);
					ASSERT_NE(button, nullptr) << name;
					click(button);
				}
			}

			/** A themed, mounted 1600 x 900 shell on the recording native window. */
			void startFramed() {
				useTheme();
				start();
				window->setNativeWindow(&native);
				resize(1600.F);
			}

			void syncShell() {
				shell->tick(std::chrono::steady_clock::time_point {} + 10s);
			}

			[[nodiscard]] static math::ivec2 centreOf(ref<const sptr<Widget>> widget_) {
				const auto& layout = widget_->getLayoutState();
				return math::ivec2 {
					static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x * 0.5F),
					static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y * 0.5F)
				};
			}

			[[nodiscard]] hg::engine::platform::WindowFrameHit hitAt(const math::ivec2 point_) const {
				return hg::engine::platform::hitWindowFrame(point_, math::ivec2 { 1600, 900 }, 0, native.dragAreas);
			}

			[[nodiscard]] sptr<Widget> root() const { return window->children()->back(); }

			template <class T_>
			[[nodiscard]] sptr<T_> named(const StringView name_) const {
				if (auto hit = find<T_>(root(), name_)) {
					return hit;
				}

				for (const auto& layer : window->layers()) {
					const auto host = layer->host.lock();
					if (host == nullptr) {
						continue;
					}

					if (auto hit = find<T_>(static_cast<sptr<Widget>>(host), name_)) {
						return hit;
					}
				}

				return nullptr;
			}

			[[nodiscard]] static sptr<Text> textIn(ref<const sptr<Widget>> from_, const StringView text_) {
				if (from_ == nullptr) {
					return nullptr;
				}

				if (const auto text = Cast<Text>(from_); text != nullptr && text->getText() == text_) {
					return text;
				}

				if (const auto children = from_->children(); children != nullptr) {
					for (const auto& child : *children) {
						if (auto hit = textIn(child, text_)) {
							return hit;
						}
					}
				}

				return nullptr;
			}

			[[nodiscard]] sptr<Text> titled(const StringView text_) const {
				for (const auto& layer : window->layers()) {
					if (auto hit = textIn(static_cast<sptr<Widget>>(layer->host.lock()), text_)) {
						return hit;
					}
				}

				return nullptr;
			}

			template <class T_>
			static void collect(ref<const sptr<Widget>> from_, ref<Vector<sptr<T_>>> out_) {
				if (from_ == nullptr) {
					return;
				}

				if (auto hit = Cast<T_>(from_)) {
					out_.push_back(::hg::move(hit));
				}

				if (const auto children = from_->children(); children != nullptr) {
					for (const auto& child : *children) {
						collect(child, out_);
					}
				}
			}

			[[nodiscard]] sptr<Surface> surfaceOf(ref<const sptr<Widget>> from_, const StringView component_) const {
				auto all = Vector<sptr<Surface>> {};
				collect(from_, all);
				const auto it = std::ranges::find_if(all, [&](const auto& s_) { return s_->component == component_; });
				return it != all.end() ? *it : nullptr;
			}

			void addTool(const StringView id_, const bool scene_ = false) {
				registry.add(
					PanelKind {
						.id = String { id_ },
						.title = String { id_ },
						.rendersScene = scene_,
						.tool = true,
						.make = [this](ref<const PanelId>, StringView) -> sptr<Widget> {
							noteMake();
							auto widget = make_sptr<Paint>();
							made.push_back(widget);
							return widget;
						},
						.saveState = {}
					}
				);
			}

			void SetUp() override {
				static auto counter = 0;
				dir = fs::temp_directory_path() / std::format("hg-editor-shell-{}-{}", std::chrono::steady_clock::now().time_since_epoch().count(), counter++);
				fs::remove_all(dir);
				fs::create_directories(dir);
				file = dir / "shell.yaml";

				TestWindowManager::install();

				addTool("editor.scene-hierarchy");
				addTool("editor.scene-viewport", true);
				addTool("editor.properties");
				addTool("editor.asset-browser");
				registry.add(
					PanelKind {
						.id = "test.scene",
						.title = "Scene",
						.rendersScene = true,
						.tool = true,
						.make = [this](ref<const PanelId>, StringView) -> sptr<Widget> {
							noteMake();
							auto probe = make_sptr<Probe>();
							made.push_back(probe);
							return probe;
						},
						.saveState = {}
					}
				);
				registry.add(
					PanelKind {
						.id = "test.doc",
						.title = "Doc",
						.rendersScene = false,
						.tool = false,
						.make = [this](ref<const PanelId> id_, const StringView state_) -> sptr<Widget> {
							noteMake();
							if (id_.key.starts_with("missing:")) {
								return nullptr;
							}

							auto probe = make_sptr<Probe>();
							probe->key = id_.key;
							probe->state = String { state_ };
							made.push_back(probe);
							makeStates.push_back(probe->state);
							return probe;
						},
						.saveState = [](ref<const Widget> widget_) -> String { return static_cast<ref<const Probe>>(widget_).state; }
					}
				);

				window = make_sptr<Window>();
				window->setClientSize(math::vec2 { 800.F, 600.F });
				router().registerWindow(window);
				shell = makeShell();
			}

			void TearDown() override {
				shell.reset();
				closedAreas.clear();
				closedWindows.clear();
				closedNow.clear();
				alive.clear();
				router().unregisterWindow(window.get());
				window.reset();
				WindowManager::destroy();
				auto ec = std::error_code {};
				fs::remove_all(dir, ec);
			}

			[[nodiscard]] uptr<editor::ui::EditorShell> makeShell() {
				return make_uptr<editor::ui::EditorShell>(router(), registry, center, queue, file);
			}

			void start(const StringView project_ = "a") {
				shell->mount(window);
				shell->switchProject(project_);
				tick();
			}

			// a scene panel cannot be torn out, only a stored layout places it there
			void startWithSceneInSecondaryWindow() {
				start();
				useFactory();
				shell->openPanel("test.doc", "a");
				tearOut(pid("test.doc", "a"));
				shell->saveNow();
				shell->unmount();

				auto stored = readShellLayout(file).value();
				auto& dock = stored.projects.at(String { "a" }).windows.back().dock;
				dock.insertIntoStack(*dock.stackOf(pid("test.doc", "a")), pid("test.scene"), None);
				ASSERT_TRUE(writeShellLayout(file, stored).has_value());

				shell = makeShell();
				shell->setSceneRelease([this](mref<sptr<Widget>> widget_) { collected.push_back(::hg::move(widget_)); });
				useFactory();
				start();
				ASSERT_TRUE(shell->tree("w1").stackOf(pid("test.scene")).has_value());
			}

			[[nodiscard]] static u32 activeIndexOf(ref<const DockTree> tree_, const u64 stack_) {
				return std::get<DockStack>(*tree_.node(stack_)).active;
			}

			[[nodiscard]] static u64 count(ref<const DockTree> tree_) {
				auto total = u64 { 0 };
				for (const auto stack : tree_.stacks()) { total += std::get<DockStack>(*tree_.node(stack)).panels.size(); }
				return total;
			}

			[[nodiscard]] u64 stackOfTool(const StringView kind_) const {
				return *shell->tree("main").stackOf(pid(kind_));
			}
		};
	}

	TEST_F(EditorShell, DefaultLayoutHasFourPanels) {
		start();
		const auto& tree = shell->tree("main");
		EXPECT_EQ(tree.stacks().size(), 4uz);
		EXPECT_EQ(count(tree), 4uz);
		for (const auto* kind : { "editor.scene-hierarchy", "editor.scene-viewport", "editor.properties", "editor.asset-browser" }) {
			EXPECT_TRUE(tree.stackOf(pid(kind)).has_value()) << kind;
		}
		EXPECT_EQ(shell->project(), "a");
		EXPECT_EQ(tree.collapsed(pid("editor.scene-hierarchy")), EdgeStrip::eNone);

		const auto& root = std::get<DockSplit>(*tree.node(tree.root()));
		EXPECT_EQ(root.axis, SplitAxis::eVertical);
		ASSERT_EQ(root.fractions.size(), 2uz);
		EXPECT_FLOAT_EQ(root.fractions[0], 0.6F);
		EXPECT_FLOAT_EQ(root.fractions[1], 0.4F);
		const auto& inner = std::get<DockSplit>(*tree.node(root.children[0]));
		EXPECT_EQ(inner.axis, SplitAxis::eHorizontal);
		ASSERT_EQ(inner.fractions.size(), 3uz);
		EXPECT_FLOAT_EQ(inner.fractions[0], 0.2F);
		EXPECT_FLOAT_EQ(inner.fractions[1], 0.58F);
		EXPECT_FLOAT_EQ(inner.fractions[2], 0.22F);
		EXPECT_EQ(tree.stackOf(pid("editor.asset-browser")), root.children[1]);
	}

	TEST_F(EditorShell, TabIconHookIsWiredBeforeFirstBuild) {
		start();
		const auto& hook = shell->area("main").makeTabIcon;
		ASSERT_TRUE(static_cast<bool>(hook));

		const auto host = make_sptr<Surface>();
		const auto icon = Cast<Surface>(hook(pid("editor.properties"), *host));
		ASSERT_NE(icon, nullptr);
		EXPECT_EQ(icon->component, EditorUiComponentNames::tabIcon);
		EXPECT_EQ(icon->stateHost.get(), host.get());

		// The hook must reach the real stack, so the built header carries an icon following that header.
		auto stacks = Vector<sptr<TabStack>> {};
		collect(root(), stacks);
		ASSERT_FALSE(stacks.empty());
		const auto header = stacks.front()->headerOf(*stacks.front()->activeTab());
		ASSERT_NE(header, nullptr);
		const auto built = surfaceOf(header, EditorUiComponentNames::tabIcon);
		ASSERT_NE(built, nullptr);
		EXPECT_EQ(built->stateHost.get(), header.get());
	}

	TEST_F(EditorShell, OpenPanelActivatesExisting) {
		start();
		shell->openPanel("test.doc", "x");
		shell->openPanel("test.doc", "y");
		const auto stack = *shell->tree("main").stackOf(pid("test.doc", "x"));
		ASSERT_EQ(stack, *shell->tree("main").stackOf(pid("test.doc", "y")));
		EXPECT_EQ(std::get<DockStack>(*shell->tree("main").node(stack)).panels[activeIndexOf(shell->tree("main"), stack)], pid("test.doc", "y"));

		const auto before = makeStates.size();
		shell->openPanel("test.doc", "x");
		EXPECT_EQ(makeStates.size(), before);
		EXPECT_EQ(std::get<DockStack>(*shell->tree("main").node(stack)).panels[activeIndexOf(shell->tree("main"), stack)], pid("test.doc", "x"));
	}

	TEST_F(EditorShell, OpenDocumentGoesToLastPlacement) {
		start();
		shell->openPanel("test.doc", "a");
		const auto properties = stackOfTool("editor.properties");
		shell->area("main").move(pid("test.doc", "a"), properties, DockSide::eCenter);

		shell->openPanel("test.doc", "b");
		EXPECT_EQ(shell->tree("main").stackOf(pid("test.doc", "b")).value_or(0uz), properties);
	}

	TEST_F(EditorShell, OpenFallsBackToMainCentralStack) {
		start();
		shell->openPanel("test.doc", "a");
		EXPECT_EQ(shell->tree("main").stackOf(pid("test.doc", "a")).value_or(0uz), stackOfTool("editor.scene-viewport"));
	}

	TEST_F(EditorShell, MissingContentDropsTheOpen) {
		start();
		shell->openPanel("test.doc", "missing:1");
		EXPECT_FALSE(shell->tree("main").stackOf(pid("test.doc", "missing:1")).has_value());
		EXPECT_EQ(count(shell->tree("main")), 4uz);
	}

	TEST_F(EditorShell, MoveUpdatesLastPlacement) {
		start();
		shell->openPanel("test.doc", "a");
		const auto properties = stackOfTool("editor.properties");
		shell->area("main").move(pid("test.doc", "a"), properties, DockSide::eCenter);
		shell->saveNow();

		const auto project = shell->layout().projects.find(String { "a" });
		ASSERT_NE(project, shell->layout().projects.end());
		const auto place = project->second.lastPlacement.find(String { "test.doc" });
		ASSERT_NE(place, project->second.lastPlacement.end());
		EXPECT_EQ(place->second.window, "main");
		EXPECT_EQ(place->second.stack, properties);
	}

	TEST_F(EditorShell, ShowToolPanelRecoversClosedPanel) {
		start();
		shell->area("main").close(pid("editor.properties"));
		ASSERT_FALSE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		shell->showToolPanel("editor.properties");
		EXPECT_TRUE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
	}

	TEST_F(EditorShell, ShowToolPanelExpandsCollapsed) {
		start();
		shell->area("main").setCollapsed(pid("editor.scene-hierarchy"), EdgeStrip::eLeft);
		ASSERT_EQ(shell->tree("main").collapsed(pid("editor.scene-hierarchy")), EdgeStrip::eLeft);
		shell->showToolPanel("editor.scene-hierarchy");
		EXPECT_EQ(shell->tree("main").collapsed(pid("editor.scene-hierarchy")), EdgeStrip::eNone);
	}

	TEST_F(EditorShell, ResetLayoutAsksFirst) {
		start();
		shell->openPanel("test.doc", "a");

		shell->resetLayout();
		settle();
		press(keyEscape);
		EXPECT_TRUE(shell->tree("main").stackOf(pid("test.doc", "a")).has_value());

		shell->resetLayout();
		settle();
		press(keyEnter);
		EXPECT_FALSE(shell->tree("main").stackOf(pid("test.doc", "a")).has_value());
		EXPECT_EQ(count(shell->tree("main")), 4uz);
		EXPECT_EQ(shell->tree("main").stacks().size(), 4uz);
	}

	TEST_F(EditorShell, ChangeSavesAfterDebounce) {
		start();
		shell->openPanel("test.doc", "a");
		const auto t = std::chrono::steady_clock::time_point {} + 10s;
		shell->tick(t);
		shell->tick(t + 900ms);
		EXPECT_FALSE(fs::exists(file));
		shell->tick(t + 1100ms);
		ASSERT_TRUE(fs::exists(file));

		const auto other = dir / "other.yaml";
		ASSERT_TRUE(writeShellLayout(other, shell->layout()).has_value());
		const auto read = [](ref<const fs::path> path_) {
			auto in = std::ifstream { path_, std::ios::binary };
			return std::string { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };
		};
		EXPECT_EQ(read(file), read(other));
	}

	TEST_F(EditorShell, SaveAtExit) {
		start();
		shell->openPanel("test.doc", "a");
		const auto stacks = shell->tree("main").stacks();
		const auto stack = shell->tree("main").stackOf(pid("test.doc", "a"));
		shell->saveNow();
		shell->unmount();
		shell.reset();

		shell = makeShell();
		start();
		EXPECT_EQ(shell->tree("main").stacks(), stacks);
		EXPECT_EQ(shell->tree("main").stackOf(pid("test.doc", "a")).value_or(0uz), stack.value_or(1uz));
	}

	TEST_F(EditorShell, DocumentStateIsCaptured) {
		start();
		shell->openPanel("test.doc", "a");
		std::static_pointer_cast<Probe>(shell->area("main").content(pid("test.doc", "a")))->state = "kept";
		shell->saveNow();
		const auto& documents = shell->layout().projects.at(String { "a" }).documents;
		ASSERT_EQ(documents.size(), 1uz);
		EXPECT_EQ(documents.front().panel, pid("test.doc", "a"));
		EXPECT_EQ(documents.front().state, "kept");
	}

	TEST_F(EditorShell, UnmountReleasesEveryWidget) {
		start();
		shell->openPanel("test.doc", "a");
		ASSERT_FALSE(made.empty());
		shell->unmount();
		for (const auto& widget : made) { EXPECT_TRUE(widget.expired()); }
		shell->unmount();
	}

	TEST_F(EditorShell, ConfirmedResetIsSavedByDebounce) {
		start();
		shell->openPanel("test.doc", "a");
		shell->resetLayout();
		shell->resetLayout();
		settle();
		press(keyEnter);
		const auto t = std::chrono::steady_clock::time_point {} + 10s;
		shell->tick(t);
		shell->tick(t + 1100ms);
		ASSERT_TRUE(fs::exists(file));
		auto loaded = ShellLayout {};
		{
			auto read = readShellLayout(file);
			ASSERT_TRUE(read.has_value());
			loaded = std::move(read).value();
		}
		EXPECT_EQ(loaded.projects.at(String { "a" }).documents.size(), 0uz);
		EXPECT_EQ(count(loaded.projects.at(String { "a" }).windows.front().dock), 4uz);
	}

	TEST_F(EditorShell, NothingIsSavedAfterUnmount) {
		start();
		shell->openPanel("test.doc", "a");
		const auto t = std::chrono::steady_clock::time_point {} + 10s;
		shell->tick(t);
		shell->saveNow();
		shell->openPanel("test.doc", "b");
		shell->tick(t);
		shell->unmount();
		shell->tick(t + 5s);
		shell->saveNow();

		auto read = readShellLayout(file);
		ASSERT_TRUE(read.has_value());
		const auto& windows = read.value().projects.at(String { "a" }).windows;
		ASSERT_EQ(windows.size(), 1uz);
		EXPECT_TRUE(windows.front().dock.stackOf(pid("test.doc", "a")).has_value());
		EXPECT_FALSE(windows.front().dock.stackOf(pid("test.doc", "b")).has_value());
	}

	TEST_F(EditorShell, FailedWritePostsOneNotice) {
		fs::create_directories(file);
		start();
		shell->saveNow();
		shell->saveNow();
		queue.drain();
		EXPECT_EQ(center.history().size(), 1uz);
	}

	TEST_F(EditorShell, SwitchProjectStoresAndRestores) {
		start("a");
		shell->openPanel("test.doc", "asset-1");
		std::static_pointer_cast<Probe>(shell->area("main").content(pid("test.doc", "asset-1")))->state = "caret=5";
		shell->area("main").move(pid("test.doc", "asset-1"), stackOfTool("editor.scene-hierarchy"), DockSide::eLeft);
		const auto before = shell->tree("main");
		const auto stack = *before.stackOf(pid("test.doc", "asset-1"));

		shell->switchProject("b");
		{
			const auto written = readShellLayout(file);
			ASSERT_TRUE(written.has_value());
			EXPECT_TRUE(written.value().projects.at(String { "a" }).windows.front().dock.stackOf(pid("test.doc", "asset-1")).has_value());
		}
		EXPECT_EQ(shell->tree("main").stacks(), makeDefaultProjectState().windows.front().dock.stacks());
		EXPECT_FALSE(shell->tree("main").stackOf(pid("test.doc", "asset-1")).has_value());

		shell->switchProject("a");
		const auto& after = shell->tree("main");
		EXPECT_EQ(after.stacks(), before.stacks());
		EXPECT_EQ(after.stackOf(pid("test.doc", "asset-1")).value_or(0uz), stack);
		const auto& rootBefore = std::get<DockSplit>(*before.node(before.root()));
		const auto& rootAfter = std::get<DockSplit>(*after.node(after.root()));
		EXPECT_EQ(rootAfter.children, rootBefore.children);
		EXPECT_EQ(rootAfter.fractions, rootBefore.fractions);
		for (const auto child : rootBefore.children) {
			const auto* nestedBefore = std::get_if<DockSplit>(before.node(child));
			if (nestedBefore == nullptr) {
				continue;
			}

			const auto& nestedAfter = std::get<DockSplit>(*after.node(child));
			EXPECT_EQ(nestedAfter.children, nestedBefore->children);
			EXPECT_EQ(nestedAfter.fractions, nestedBefore->fractions);
		}
		ASSERT_FALSE(makeStates.empty());
		EXPECT_EQ(makeStates.back(), "caret=5");
	}

	TEST_F(EditorShell, SwitchProjectReplacesDocuments) {
		auto stored = ShellLayout {};
		stored.projects[String { "a" }] = makeDefaultProjectState();
		addStored(stored.projects[String { "a" }], defaultStack("editor.scene-viewport"), "asset-a");
		stored.projects[String { "b" }] = makeDefaultProjectState();
		addStored(stored.projects[String { "b" }], defaultStack("editor.properties"), "asset-b");
		ASSERT_TRUE(writeShellLayout(file, stored).has_value());
		shell = makeShell();

		start("a");
		ASSERT_TRUE(shell->tree("main").stackOf(pid("test.doc", "asset-a")).has_value());
		const auto aProbes = made;

		shell->switchProject("b");
		for (const auto& widget : aProbes) { EXPECT_TRUE(widget.expired()); }
		EXPECT_FALSE(shell->tree("main").stackOf(pid("test.doc", "asset-a")).has_value());
		EXPECT_EQ(shell->tree("main").stackOf(pid("test.doc", "asset-b")).value_or(0uz), defaultStack("editor.properties"));
		EXPECT_EQ(count(shell->tree("main")), 5uz);

		const auto& a = shell->layout().projects.at(String { "a" });
		ASSERT_EQ(a.documents.size(), 1uz);
		EXPECT_EQ(a.documents.front().panel, pid("test.doc", "asset-a"));
	}

	TEST_F(EditorShell, NewProjectGetsDefaultLayout) {
		start("a");
		shell->openPanel("test.doc", "asset-1");
		shell->switchProject("fresh");
		EXPECT_EQ(shell->project(), "fresh");
		EXPECT_EQ(shell->tree("main").stacks(), makeDefaultProjectState().windows.front().dock.stacks());
		EXPECT_EQ(count(shell->tree("main")), 4uz);

		const auto& a = shell->layout().projects.at(String { "a" });
		ASSERT_EQ(a.documents.size(), 1uz);
		EXPECT_EQ(a.documents.front().panel, pid("test.doc", "asset-1"));
	}

	TEST_F(EditorShell, MissingAssetDropsDocumentTab) {
		auto stored = ShellLayout {};
		stored.projects[String { "a" }] = makeDefaultProjectState();
		addStored(stored.projects[String { "a" }], defaultStack("editor.scene-viewport"), "missing:x");
		addStored(stored.projects[String { "a" }], defaultStack("editor.scene-viewport"), "asset-ok");
		ASSERT_TRUE(writeShellLayout(file, stored).has_value());
		shell = makeShell();

		start("a");
		EXPECT_FALSE(shell->tree("main").stackOf(pid("test.doc", "missing:x")).has_value());
		EXPECT_TRUE(shell->tree("main").stackOf(pid("test.doc", "asset-ok")).has_value());
		EXPECT_EQ(count(shell->tree("main")), 5uz);
	}

	TEST_F(EditorShell, RemountAfterUnmountWorks) {
		start("a");
		shell->unmount();
		start("a");
		EXPECT_EQ(count(shell->tree("main")), 4uz);
	}

	TEST_F(EditorShell, MissingAloneInStackCollapsesIt) {
		auto stored = ShellLayout {};
		stored.projects[String { "a" }] = makeDefaultProjectState();
		auto& dock = stored.projects[String { "a" }].windows.front().dock;
		const auto target = dock.move(pid("editor.properties"), defaultStack("editor.scene-viewport"), DockSide::eRight);
		addStored(stored.projects[String { "a" }], target, "missing:y");
		dock.remove(pid("editor.properties"));
		ASSERT_TRUE(dock.stackOf(pid("test.doc", "missing:y")).has_value());
		ASSERT_TRUE(writeShellLayout(file, stored).has_value());
		shell = makeShell();

		start("a");
		EXPECT_FALSE(shell->tree("main").stackOf(pid("test.doc", "missing:y")).has_value());
		EXPECT_EQ(count(shell->tree("main")), 3uz);
		for (const auto stack : shell->tree("main").stacks()) {
			EXPECT_FALSE(std::get<DockStack>(*shell->tree("main").node(stack)).panels.empty());
		}
	}

	TEST_F(EditorShell, ResetReleasesOldWidgetsBeforeMake) {
		start("a");
		shell->openPanel("test.doc", "a");
		watched = made;
		expiredAtMake.clear();

		shell->resetLayout();
		settle();
		press(keyEnter);
		ASSERT_FALSE(expiredAtMake.empty());
		for (const auto flag : expiredAtMake) { EXPECT_TRUE(flag); }
	}

	TEST_F(EditorShell, UnknownKindShowsPlaceholderTab) {
		auto stored = ShellLayout {};
		stored.projects[String { "a" }] = makeDefaultProjectState();
		auto& project = stored.projects[String { "a" }];
		project.windows.front().dock.insertIntoStack(defaultStack("editor.scene-viewport"), pid("test.gone"), None);
		project.documents.push_back(DocumentRecord { .panel = pid("test.gone"), .state = "x" });
		ASSERT_TRUE(writeShellLayout(file, stored).has_value());
		shell = makeShell();

		start("a");
		ASSERT_TRUE(shell->tree("main").stackOf(pid("test.gone")).has_value());
		const auto content = shell->area("main").content(pid("test.gone"));
		ASSERT_NE(content, nullptr);
		EXPECT_EQ(Cast<Probe>(content), nullptr);

		shell->saveNow();
		const auto& saved = shell->layout().projects.at(String { "a" });
		EXPECT_TRUE(saved.windows.front().dock.stackOf(pid("test.gone")).has_value());
		const auto record = std::ranges::find_if(saved.documents, [](const auto& d_) { return d_.panel == pid("test.gone"); });
		ASSERT_NE(record, saved.documents.end());
		EXPECT_EQ(record->state, "x");

		const auto read = readShellLayout(file);
		ASSERT_TRUE(read.has_value());
		const auto& docs = read.value().projects.at(String { "a" }).documents;
		EXPECT_TRUE(std::ranges::any_of(docs, [](const auto& d_) { return d_.panel == pid("test.gone") && d_.state == "x"; }));
	}

	TEST_F(EditorShell, UnknownKindSurvivesProjectSwitch) {
		auto stored = ShellLayout {};
		stored.projects[String { "a" }] = makeDefaultProjectState();
		auto& project = stored.projects[String { "a" }];
		project.windows.front().dock.insertIntoStack(defaultStack("editor.scene-viewport"), pid("test.gone"), None);
		project.documents.push_back(DocumentRecord { .panel = pid("test.gone"), .state = "x" });
		ASSERT_TRUE(writeShellLayout(file, stored).has_value());
		shell = makeShell();

		start("a");
		shell->switchProject("b");
		EXPECT_FALSE(shell->tree("main").stackOf(pid("test.gone")).has_value());
		shell->switchProject("a");
		EXPECT_TRUE(shell->tree("main").stackOf(pid("test.gone")).has_value());
		shell->saveNow();
		const auto& saved = shell->layout().projects.at(String { "a" });
		const auto record = std::ranges::find_if(saved.documents, [](const auto& d_) { return d_.panel == pid("test.gone"); });
		ASSERT_NE(record, saved.documents.end());
		EXPECT_EQ(record->state, "x");
	}

	// No scheduler runs here, so a stage post in stop() fails at once.
	// stop() closes the global UiQueue for the rest of the process.
	TEST_F(EditorShell, EditorUiStopNeedsNoStage) {
		editor::EditorEngine engine {};
		editor::EditorUI ui { engine };
		ui._notificationCenter = make_sptr<NotificationCenter>(queue);
		ui._notificationHost = NotificationHost::mount(router(), window, *ui._notificationCenter, queue);
		ui._panelRegistry = make_uptr<PanelRegistry>(::hg::move(registry));
		ui._shell = make_uptr<editor::ui::EditorShell>(router(), *ui._panelRegistry, *ui._notificationCenter, queue, file);
		ui._shell->setSceneRelease([this](mref<sptr<Widget>> widget_) { collected.push_back(::hg::move(widget_)); });
		ui._shell->mount(window);
		ui._shell->switchProject("a");
		ui._shell->openPanel("test.scene", "");
		tick();
		const auto rootRef = wptr<Widget> { root() };
		ASSERT_FALSE(rootRef.expired());

		ui.stop();

		EXPECT_TRUE(rootRef.expired());
		EXPECT_EQ(ui._shell, nullptr);
		EXPECT_TRUE(collected.empty());
		EXPECT_EQ(window->children()->back(), NullWidget::instance());
		EXPECT_TRUE(readShellLayout(file).has_value());
	}

	TEST_F(EditorShell, TeardownOrderLeavesNoShellWidgets) {
		auto centre = make_sptr<NotificationCenter>(queue);
		auto host = NotificationHost::mount(router(), window, *centre, queue);
		shell.reset();
		auto local = make_uptr<editor::ui::EditorShell>(router(), registry, *centre, queue, file);
		local->setSceneRelease([this](mref<sptr<Widget>> w_) { collected.push_back(std::move(w_)); });
		local->mount(window);
		local->switchProject("a");
		local->openPanel("test.doc", "d");
		local->openPanel("test.scene", "");
		centre->post(
			Notice {
				.id = 0uLL, .severity = NoticeSeverity::eInfo, .origin = NoticeOrigin::eUser, .title = "t", .description = "d",
				.actions = {}, .progress = nullptr, .group = {}, .posted = std::chrono::steady_clock::now()
			}
		);
		queue.drain();
		tick();
		queue.drain();
		tick();

		const auto areaRef = wptr<Widget> { window->children()->back() };
		auto docRef = wptr<Widget> {};
		auto sceneRef = wptr<Widget> {};
		{
			const auto doc = local->area("main").content(pid("test.doc", "d"));
			const auto scene = local->area("main").content(pid("test.scene"));
			ASSERT_NE(doc, nullptr);
			ASSERT_NE(scene, nullptr);
			docRef = doc;
			sceneRef = scene;
		}
		const auto hostRef = wptr<NotificationHost> { host };
		const auto findIn = [this](const StringView name_) {
			for (const auto& root : *window->children()) {
				if (auto hit = find<Widget>(root, name_)) {
					return hit;
				}
			}

			return sptr<Widget> {};
		};
		const auto footerRef = wptr<Widget> { findIn("status-footer") };
		ASSERT_FALSE(footerRef.expired());

		const auto historyButton = findIn("footer-history");
		ASSERT_NE(historyButton, nullptr);
		click(historyButton);
		ASSERT_TRUE(router().hasOpenPopup(window.get()));
		auto hadLayer = false;
		for (const auto& layer : window->layers()) { hadLayer = hadLayer || layer->band == LayerBand::eNotification; }
		EXPECT_TRUE(hadLayer);

		unmountShellUi(*local, *host);
		EXPECT_TRUE(areaRef.expired());
		EXPECT_TRUE(docRef.expired());
		EXPECT_TRUE(sceneRef.expired());
		EXPECT_TRUE(collected.empty());

		const auto weak = wptr<NotificationCenter> { centre };
		queue.clear();
		local.reset();
		host.reset();
		registry = PanelRegistry {};
		centre.reset();

		ASSERT_EQ(window->children()->back(), NullWidget::instance());
		for (const auto& layer : window->layers()) { EXPECT_NE(layer->band, LayerBand::eNotification); }
		EXPECT_TRUE(hostRef.expired());
		EXPECT_TRUE(footerRef.expired());
		EXPECT_FALSE(router().hasOpenPopup(window.get()));
		const auto read = readShellLayout(file);
		ASSERT_TRUE(read.has_value());
		const auto& saved = read.value().projects.at(String { "a" });
		EXPECT_TRUE(saved.windows.front().dock.stackOf(pid("test.doc", "d")).has_value());
		EXPECT_TRUE(saved.windows.front().dock.stackOf(pid("test.scene")).has_value());

		auto reached = false;
		queue.post([weak, &reached] { reached = weak.lock() != nullptr; });
		queue.drain();
		EXPECT_FALSE(reached);
		tick();
		router().route(window, engine::input::event::MouseButtonEvent { math::ivec2 { 300, 220 }, 1u, true, 0u });
		router().route(window, engine::input::event::MouseButtonEvent { math::ivec2 { 300, 220 }, 1u, false, 0u });
	}

	TEST_F(EditorShell, ClosedSceneTabGoesThroughRelease) {
		shell->setSceneRelease([this](mref<sptr<Widget>> w_) { collected.push_back(std::move(w_)); });
		start("a");
		shell->openPanel("test.scene", "");
		auto ref = wptr<Widget> {};
		{
			const auto scene = shell->area("main").content(pid("test.scene"));
			ASSERT_NE(scene, nullptr);
			ref = scene;
		}

		shell->area("main").close(pid("test.scene"));
		EXPECT_FALSE(ref.expired());
		ASSERT_EQ(collected.size(), 1uz);
		EXPECT_EQ(collected.front(), ref.lock());
		EXPECT_EQ(collected.front()->parent(), nullptr);
		collected.clear();
		EXPECT_TRUE(ref.expired());

		shell->openPanel("test.scene", "");
		const auto reopened = wptr<Widget> { shell->area("main").content(pid("test.scene")) };
		EXPECT_FALSE(reopened.expired());
		shell->resetLayout();
		settle();
		press(keyEnter);
		// the default layout's scene viewport fixture is a scene panel too
		ASSERT_GE(collected.size(), 1uz);
		EXPECT_NE(std::ranges::find(collected, reopened.lock()), collected.end());
		collected.clear();

		shell->openPanel("test.doc", "d");
		const auto doc = wptr<Widget> { shell->area("main").content(pid("test.doc", "d")) };
		shell->area("main").close(pid("test.doc", "d"));
		EXPECT_TRUE(collected.empty());
		EXPECT_TRUE(doc.expired());
	}

	// The menu is a MenuBuilder menu, which has no keyboard navigation yet: the tests drive it by hover and click.
	TEST_F(EditorShell, MenuListsToolPanelsAndShowsOne) {
		start();
		click(named<ActionButton>("header-view"));
		const auto panels = titled("Panels >");
		ASSERT_NE(panels, nullptr);
		hover(panels);
		tick();
		const auto entry = titled("editor.properties");
		ASSERT_NE(entry, nullptr);
		shell->area("main").setCollapsed(pid("editor.properties"), EdgeStrip::eRight);
		hover(entry);
		click(entry);
		EXPECT_EQ(shell->tree("main").collapsed(pid("editor.properties")), EdgeStrip::eNone);
		EXPECT_FALSE(router().hasOpenPopup(window.get()));
	}

	TEST_F(EditorShell, MenuPopupOpensBelowHeader) {
		shell->setRootWrap(
			[](mref<sptr<Widget>> content_) -> sptr<Widget> {
				auto themes = Vector<engine::reflow::theming::Theme> {};
				themes.emplace_back(editor::ui::makeEditorTheme({}));
				auto provider = make_sptr<ThemeProvider>();
				provider->setChild(::hg::move(content_));
				provider->setProviderThemes(::hg::move(themes));
				return provider;
			}
		);
		start();
		settle();
		const auto btn = named<ActionButton>("header-view");
		click(btn);
		const auto panels = titled("Panels >");
		ASSERT_NE(panels, nullptr);
		EXPECT_GE(panels->getLayoutState().layoutOffset.y, 38.F);
	}

	TEST_F(EditorShell, ResetFromMenuAsksAndRestoresFocus) {
		start();
		const auto menu = named<ActionButton>("header-view");
		ASSERT_NE(menu, nullptr);
		// A collapsed panel is the marker: a reset would bring it back.
		const auto marked = pid("editor.properties");
		shell->area("main").setCollapsed(marked, EdgeStrip::eRight);
		const auto before = shell->tree("main").nodes().size();
		click(menu);
		const auto reset = titled("Reset layout...");
		ASSERT_NE(reset, nullptr);
		hover(reset);
		click(reset);
		tick();
		// The confirm dialog is open on top of the shell.
		EXPECT_TRUE(router().activeModal().has_value());
		router().route(window, engine::input::event::MouseMoveEvent { math::fvec2 { 1.F, 1.F }, math::fvec2 { 0.F }, 0u, 0u });
		tick();
		press(keyEscape);
		tick();
		EXPECT_FALSE(router().activeModal().has_value());
		EXPECT_EQ(window->getFocusTarget(), menu);
		EXPECT_EQ(shell->tree("main").nodes().size(), before);
		EXPECT_EQ(shell->tree("main").collapsed(marked), EdgeStrip::eRight);
	}

	TEST_F(EditorShell, HeaderIsOnlyOnTheMainWindow) {
		useFactory();
		start();
		EXPECT_NE(named<HeaderBar>("header-bar"), nullptr);
		EXPECT_NE(named<Widget>("status-footer"), nullptr);

		tearOut(pid("editor.properties"));
		queue.drain();
		ASSERT_FALSE(alive.empty());
		const auto content = alive.back()->children()->back();
		ASSERT_NE(content, nullptr);
		auto headers = Vector<sptr<HeaderBar>> {};
		collect(content, headers);
		EXPECT_TRUE(headers.empty());
		EXPECT_EQ(find<Widget>(content, "status-footer"), nullptr);
	}

	TEST_F(EditorShell, DefaultLayoutMatchesLayoutV2Metrics) {
		const auto& t = editor::ui::editorTokens;
		shell->setRootWrap(
			[](mref<sptr<Widget>> content_) -> sptr<Widget> {
				auto themes = Vector<engine::reflow::theming::Theme> {};
				themes.emplace_back(editor::ui::makeEditorTheme({}));
				auto provider = make_sptr<ThemeProvider>();
				provider->setChild(::hg::move(content_));
				provider->setProviderThemes(::hg::move(themes));
				return provider;
			}
		);
		window->setClientSize(math::vec2 { 1600.F, 900.F });
		ctx.localSize = math::vec2 { 1600.F, 900.F };
		start();
		settle();

		const auto header = named<Widget>("header-bar");
		const auto footer = named<Widget>("status-footer");
		ASSERT_NE(header, nullptr);
		ASSERT_NE(footer, nullptr);
		EXPECT_FLOAT_EQ(header->getLayoutState().layoutOffset.y, 0.F);
		EXPECT_FLOAT_EQ(header->getLayoutState().layoutSize.y, 38.F);
		EXPECT_FLOAT_EQ(footer->getLayoutState().layoutOffset.y, 874.F);
		EXPECT_FLOAT_EQ(footer->getLayoutState().layoutOffset.y + footer->getLayoutState().layoutSize.y, 900.F);
		EXPECT_FLOAT_EQ(footer->getLayoutState().layoutOffset.x, 0.F);
		EXPECT_FLOAT_EQ(footer->getLayoutState().layoutSize.x, 1600.F);

		const auto footerDivider = surfaceOf(footer, editor::ui::EditorUiComponentNames::statusFooterDivider);
		ASSERT_NE(footerDivider, nullptr);
		EXPECT_FLOAT_EQ(footerDivider->getLayoutState().layoutSize.x, 1600.F);

		auto stacks = Vector<sptr<TabStack>> {};
		collect(root(), stacks);
		ASSERT_EQ(stacks.size(), 4uz);

		struct Rect {
			float x0, y0, x1, y1;
		};

		auto rects = Vector<Rect> {};
		auto bounds = Rect { 1.0e9F, 1.0e9F, -1.0e9F, -1.0e9F };
		for (const auto& stack : stacks) {
			const auto& s = stack->getLayoutState();
			const auto rect = Rect { s.layoutOffset.x, s.layoutOffset.y, s.layoutOffset.x + s.layoutSize.x, s.layoutOffset.y + s.layoutSize.y };
			bounds.x0 = std::min(bounds.x0, rect.x0);
			bounds.y0 = std::min(bounds.y0, rect.y0);
			bounds.x1 = std::max(bounds.x1, rect.x1);
			bounds.y1 = std::max(bounds.y1, rect.y1);
			rects.push_back(rect);

			// The content sits under the 34 px band, inset 4 px on the sides.
			const auto active = stack->activeTab();
			ASSERT_TRUE(active.has_value());
			const auto content = shell->area("main").content(*active);
			ASSERT_NE(content, nullptr);
			const auto& c = content->getLayoutState();
			EXPECT_FLOAT_EQ(c.layoutOffset.y - rect.y0, 34.F);
			EXPECT_FLOAT_EQ(c.layoutOffset.x - rect.x0, 4.F);
			EXPECT_FLOAT_EQ(rect.x1 - (c.layoutOffset.x + c.layoutSize.x), 4.F);
			EXPECT_FLOAT_EQ(rect.y1 - (c.layoutOffset.y + c.layoutSize.y), 4.F);
		}

		// The islands fill the body exactly: 10 px padding, between the 38 px header and the 26 px footer plus 8.
		EXPECT_FLOAT_EQ(bounds.x0, 10.F);
		EXPECT_FLOAT_EQ(bounds.x1, 1590.F);
		EXPECT_FLOAT_EQ(bounds.y0, 46.F);
		EXPECT_FLOAT_EQ(bounds.y1, 866.F);

		// The nearest neighbour on each side is 8 px away.
		auto horizontalPairs = 0uz;
		auto verticalPairs = 0uz;
		for (const auto& a : rects) {
			auto right = 1.0e9F;
			auto below = 1.0e9F;
			for (const auto& b : rects) {
				if (b.y0 < a.y1 && a.y0 < b.y1 && b.x0 >= a.x1) { right = std::min(right, b.x0 - a.x1); }
				if (b.x0 < a.x1 && a.x0 < b.x1 && b.y0 >= a.y1) { below = std::min(below, b.y0 - a.y1); }
			}

			if (right < 1.0e8F) {
				EXPECT_FLOAT_EQ(right, 8.F);
				++horizontalPairs;
			}
			if (below < 1.0e8F) {
				EXPECT_FLOAT_EQ(below, 8.F);
				++verticalPairs;
			}
		}
		EXPECT_EQ(horizontalPairs, 2uz);
		EXPECT_EQ(verticalPairs, 3uz);

		// The bottom stack spans the full body width.
		const auto bottom = std::ranges::max_element(rects, {}, &Rect::y1);
		EXPECT_FLOAT_EQ(bottom->x0, 10.F);
		EXPECT_FLOAT_EQ(bottom->x1, 1590.F);

		const auto field = surfaceOf(root(), editor::ui::EditorUiComponentNames::ctrlkField);
		ASSERT_NE(field, nullptr);
		const auto& f = field->getLayoutState();
		EXPECT_FLOAT_EQ(f.layoutSize.x, 360.F);
		EXPECT_FLOAT_EQ(f.layoutSize.y, 26.F);
		EXPECT_FLOAT_EQ(f.layoutOffset.y - 0.F, (38.F - 26.F) * 0.5F);

		// The field is centred in the space the menus leave: 14 px gap after them, 12 px padding before the window buttons at the end.
		EXPECT_FLOAT_EQ(header->getLayoutState().layoutSize.x, 1600.F);
		const auto minimize = named<Widget>("header-minimize");
		ASSERT_NE(minimize, nullptr);
		const auto menus = named<Widget>("header-view")->parent();
		const auto& m = menus->getLayoutState();
		const auto freeLeft = m.layoutOffset.x + m.layoutSize.x + 14.F;
		EXPECT_FLOAT_EQ(f.layoutOffset.x + f.layoutSize.x * 0.5F, (freeLeft + minimize->getLayoutState().layoutOffset.x - 12.F) * 0.5F);

		// Neighbouring menu labels sit 2 px apart and take the n10 text colour.
		auto previousEnd = -1.0e9F;
		for (const auto* label : { "File", "Edit", "View", "Build", "Window", "Help" }) {
			const auto text = textIn(root(), label);
			ASSERT_NE(text, nullptr) << label;
			const auto& l = text->getLayoutState();
			if (previousEnd > -1.0e8F) { EXPECT_FLOAT_EQ(l.layoutOffset.x - previousEnd, 2.F) << label; }
			previousEnd = l.layoutOffset.x + l.layoutSize.x;
			EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::color>(), t.coal.n10) << label;
		}

		const auto tintOf = [&](const StringView component_) {
			const auto surface = surfaceOf(root(), component_);
			EXPECT_NE(surface, nullptr) << component_;
			return surface != nullptr ? surface->getStyleAttributes().valueOf<attr::PaintStyle::tint>() : engine::color {};
		};

		EXPECT_EQ(tintOf(editor::ui::EditorUiComponentNames::shellBase), t.coal.n1);
		EXPECT_EQ(tintOf(editor::ui::EditorUiComponentNames::headerBar), t.coal.n1);
		EXPECT_EQ(tintOf(editor::ui::EditorUiComponentNames::statusFooterDivider), t.coal.n4);
		const auto frame = surfaceOf(root(), UikitComponentNames::island);
		ASSERT_NE(frame, nullptr);
		EXPECT_EQ(frame->getStyleAttributes().valueOf<attr::PaintStyle::tint>(), t.coal.n3);
		EXPECT_EQ(frame->getStyleAttributes().valueOf<attr::PaintStyle::borderColor>(), t.coal.n5);

		const auto active = *stacks.front()->activeTab();
		const auto tab = stacks.front()->headerOf(active);
		ASSERT_NE(tab, nullptr);
		const auto pill = surfaceOf(tab, UikitComponentNames::tab);
		ASSERT_NE(pill, nullptr);
		EXPECT_EQ(pill->getStyleAttributes().valueOf<attr::PaintStyle::tint>(), t.coal.n4);

		const auto icon = surfaceOf(tab, editor::ui::EditorUiComponentNames::tabIcon);
		ASSERT_NE(icon, nullptr);
		EXPECT_EQ(icon->getStyleAttributes().valueOf<attr::PaintStyle::tint>(), t.ember.v400);
	}

	TEST_F(EditorShell, RootWrapKeepsKeysReachable) {
		auto wrapper = make_sptr<KeyWrapper>();
		shell->setRootWrap(
			[wrapper](mref<sptr<Widget>> content_) -> sptr<Widget> {
				wrapper->setContent(std::move(content_));
				return wrapper;
			}
		);
		start("a");
		EXPECT_EQ(window->children()->back(), wrapper);
		// wrapper > base stack > column > body > area
		const auto body = shell->area("main").parent();
		const auto column = body->parent();
		EXPECT_EQ(column->parent()->parent(), wrapper);
		EXPECT_EQ(body->children()->front().get(), &shell->area("main"));
		EXPECT_EQ(column->children()->at(1), body);
		EXPECT_EQ(column->children()->front()->getName(), "header-bar");
		EXPECT_EQ(column->children()->back()->getName(), "status-footer");
		const auto top = shell->area("main").children()->front();
		const auto split = Cast<Split>(top);
		const auto tabs = Cast<TabStack>(top);
		ASSERT_TRUE(split != nullptr || tabs != nullptr);
		EXPECT_GT(split != nullptr ? split->get<attr::BoxLayout::heightGrow>() : tabs->get<attr::BoxLayout::heightGrow>(), 0.F);

		shell->openPanel("test.doc", "d");
		settle();
		press(0x41U);
		EXPECT_TRUE(wrapper->seen);

		shell->unmount();
		EXPECT_EQ(window->children()->back(), NullWidget::instance());
	}

	TEST_F(EditorShell, BoundKeyReachesBindingAfterMount) {
		auto runtime = make_uptr<hg::test::TestSchedulerEngine>(2u);
		runtime->preInit();
		runtime->init();
		runtime->postInit();
		runtime->start();

		auto list = editor::ui::service::InputBindingList {};
		list.addBinding(
			editor::ui::service::InputBinding {
				.label = "Save",
				.binding = { 0x00C0u, 's' },
				.condition = {},
				.invoke = [] { return Arci<editor::DelegateAction>::create([] {}, [] {}).into<editor::Action>(); }
			}
		);

		auto done = std::make_shared<std::promise<void>>();
		auto finished = done->get_future();
		auto label = std::make_shared<String>();
		auto provider = make_sptr<InputBindingProvider>(
			Opt<ref<const editor::ui::service::InputBindingList>> { list },
			std::function<void(mref<engine::diag::Diagnostic>)> {},
			[done, label](const StringView label_, bool, StringView) {
				*label = String { label_ };
				done->set_value();
			}
		);
		shell->setRootWrap(
			[provider](mref<sptr<Widget>> content_) -> sptr<Widget> {
				provider->setContent(std::move(content_));
				return provider;
			}
		);
		start("a");
		shell->openPanel("test.doc", "d");
		settle();
		// openPanel focuses the new tab; the key is routed to the focused panel.
		const auto focused = shell->area("main").focusedPanel();
		ASSERT_TRUE(focused.has_value());
		EXPECT_TRUE(*focused == pid("test.doc", "d"));

		router().route(window, engine::input::event::KeyboardEvent { 's', true, 0x00C0u });

		EXPECT_EQ(finished.wait_for(5s), std::future_status::ready);
		EXPECT_EQ(*label, "Save");

		shell->unmount();
		runtime->stop();
		runtime->shutdown();
		runtime->exit();
	}

	TEST_F(EditorShell, NoNativeWindowSkipsGeometry) {
		ASSERT_EQ(window->nativeWindow(), nullptr);
		start("a");
		shell->switchProject("b");
		shell->saveNow();
		EXPECT_TRUE(shell->layout().geometry.empty());
	}

	TEST_F(EditorShell, ViewportCannotTearOut) {
		start();
		useFactory();
		const auto& area = shell->area("main");
		ASSERT_TRUE(static_cast<bool>(area.canTearOut));
		EXPECT_FALSE(area.canTearOut(pid("editor.scene-viewport")));
		EXPECT_TRUE(area.canTearOut(pid("editor.properties")));
	}

	TEST_F(EditorShell, TearOutCreatesWindowRecord) {
		start();
		useFactory();
		tearOut(pid("editor.properties"));

		ASSERT_EQ(opened.size(), 1uz);
		EXPECT_EQ(opened[0].first, "w1");
		EXPECT_EQ(opened[0].second.id, "w1");
		EXPECT_EQ(opened[0].second.offset, (math::ivec2 { 900, 100 }));
		EXPECT_GT(opened[0].second.size.x, 0);
		EXPECT_TRUE(shell->tree("w1").stackOf(pid("editor.properties")).has_value());
		EXPECT_FALSE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_EQ(shell->layout().nextWindowId, 2uLL);
		EXPECT_TRUE(std::ranges::any_of(shell->layout().geometry, [](const auto& r_) { return r_.id == "w1"; }));
	}

	TEST_F(EditorShell, TearOutIsDeferredThroughPoster) {
		start();
		useFactory();
		Vector<std::function<void()>> jobs;
		auto factory = editor::ui::ShellWindowFactory {
			.open = [this](const StringView id_, ref<const WindowRecord> record_) -> sptr<Window> {
				opened.emplace_back(String { id_ }, record_);
				auto created = make_sptr<Window>();
				created->setClientSize(math::vec2 { 320.F, 240.F });
				alive.push_back(created);
				return created;
			},
			.post = [&jobs](std::function<void()> job_) { jobs.push_back(::hg::move(job_)); }
		};
		shell->setWindowFactory(::hg::move(factory));

		tearOut(pid("editor.properties"));
		EXPECT_TRUE(opened.empty());
		ASSERT_EQ(jobs.size(), 1uZ);
		jobs.front()();
		EXPECT_EQ(opened.size(), 1uZ);
		// The job only opens the window; the shell adopts it on the UI queue.
		EXPECT_TRUE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_FALSE(hasRecord("w1"));
		queue.drain();
		EXPECT_TRUE(shell->tree("w1").stackOf(pid("editor.properties")).has_value());
		EXPECT_FALSE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_TRUE(hasRecord("w1"));
	}

	TEST_F(EditorShell, DeferredTearOutAfterUnmountIsNoop) {
		start();
		Vector<std::function<void()>> jobs;
		shell->setWindowFactory(
			editor::ui::ShellWindowFactory {
				.open = [this](const StringView id_, ref<const WindowRecord> record_) -> sptr<Window> {
					opened.emplace_back(String { id_ }, record_);
					return make_sptr<Window>();
				},
				.post = [&jobs](std::function<void()> job_) { jobs.push_back(::hg::move(job_)); }
			}
		);
		tearOut(pid("editor.properties"));
		ASSERT_EQ(jobs.size(), 1uZ);
		shell->unmount();
		jobs.front()();
		EXPECT_TRUE(opened.empty());
	}

	TEST_F(EditorShell, DoubleDeferredTearOutAdoptsOnce) {
		start();
		Vector<std::function<void()>> jobs;
		useDeferredFactory(jobs);
		tearOut(pid("editor.properties"));
		tearOut(pid("editor.properties"));
		ASSERT_EQ(jobs.size(), 2uZ);
		for (const auto& job : jobs) { job(); }
		queue.drain();

		ASSERT_EQ(opened.size(), 2uZ);
		EXPECT_TRUE(shell->tree("w1").stackOf(pid("editor.properties")).has_value());
		EXPECT_FALSE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_FALSE(hasRecord("w2"));
		ASSERT_EQ(closedWindows.size(), 1uZ);
		EXPECT_EQ(closedWindows.front(), alive.back());
		ASSERT_EQ(closedAreas.size(), 1uZ);
		EXPECT_EQ(closedAreas.front(), nullptr);
	}

	TEST_F(EditorShell, DeferredTearOutOfClosedPanelClosesWindow) {
		start();
		Vector<std::function<void()>> jobs;
		useDeferredFactory(jobs);
		tearOut(pid("editor.properties"));
		ASSERT_EQ(jobs.size(), 1uZ);
		shell->area("main").close(pid("editor.properties"));
		jobs.front()();
		queue.drain();

		EXPECT_EQ(opened.size(), 1uZ);
		EXPECT_FALSE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_FALSE(hasRecord("w1"));
		ASSERT_EQ(closedWindows.size(), 1uZ);
		EXPECT_EQ(closedWindows.front(), alive.front());
	}

	TEST_F(EditorShell, UnmountBetweenTearOutPhasesDropsAdoption) {
		start();
		Vector<std::function<void()>> jobs;
		auto factory = makeFactory();
		factory.open = [this](const StringView id_, ref<const WindowRecord> record_) -> sptr<Window> {
			// The shell goes away while the job is parked in the open.
			shell->unmount();
			shell.reset();
			opened.emplace_back(String { id_ }, record_);
			auto created = make_sptr<Window>();
			alive.push_back(created);
			return created;
		};
		factory.post = [&jobs](std::function<void()> job_) { jobs.push_back(::hg::move(job_)); };
		shell->setWindowFactory(::hg::move(factory));

		tearOut(pid("editor.properties"));
		ASSERT_EQ(jobs.size(), 1uZ);
		jobs.front()();
		ASSERT_EQ(shell, nullptr);
		queue.drain();

		EXPECT_EQ(opened.size(), 1uZ);
		ASSERT_EQ(closedWindows.size(), 1uZ);
		EXPECT_EQ(closedWindows.front(), alive.front());
	}

	TEST_F(EditorShell, RemountDropsDeferredTearOut) {
		start();
		Vector<std::function<void()>> jobs;
		useDeferredFactory(jobs);
		tearOut(pid("editor.properties"));
		tearOut(pid("editor.scene-hierarchy"));
		ASSERT_EQ(jobs.size(), 2uZ);
		// The first job opened its window before the unmount, the second runs after the remount.
		jobs.front()();
		EXPECT_EQ(opened.size(), 1uZ);
		shell->unmount();
		start();
		jobs.back()();
		queue.drain();

		EXPECT_EQ(opened.size(), 1uZ);
		EXPECT_TRUE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_TRUE(shell->tree("main").stackOf(pid("editor.scene-hierarchy")).has_value());
		EXPECT_FALSE(hasRecord("w1"));
		EXPECT_FALSE(hasRecord("w2"));
		ASSERT_EQ(closedWindows.size(), 1uZ);
		EXPECT_EQ(closedWindows.front(), alive.front());
	}

	TEST_F(EditorShell, LastPanelLeavingClosesWindowKeepsRecord) {
		start();
		useFactory();
		tearOut(pid("editor.properties"));
		ASSERT_EQ(opened.size(), 1uz);
		const auto weak = wptr<DockArea> { std::static_pointer_cast<DockArea>(shell->area("w1").shared_from_this()) };

		// Ctrl+W on the focused panel of the secondary window.
		auto second = alive.front();
		router().registerWindow(second);
		ReflowState secondState;
		ReflowEngine::tick(secondState, second, clone(ctx));
		router().route(second, engine::input::event::MouseMoveEvent { math::fvec2 { 1.F, 1.F }, math::fvec2 { 0.F }, 0u, 0u });
		ReflowEngine::tick(secondState, second, clone(ctx));
		ASSERT_TRUE(shell->area("w1").focusedPanel().has_value());
		router().route(second, engine::input::event::KeyboardEvent { 'w', true, engine::input::mod::ctrl });
		queue.drain();
		router().unregisterWindow(second.get());

		EXPECT_EQ(closedWindows.size(), 1uz);
		EXPECT_EQ(closedAreas.size(), 1uz);
		EXPECT_TRUE(closedNow.empty());
		EXPECT_FALSE(weak.expired());
		EXPECT_TRUE(std::ranges::any_of(shell->layout().geometry, [](const auto& r_) { return r_.id == "w1"; }));
		closedAreas.clear();
		EXPECT_TRUE(weak.expired());
	}

	TEST_F(EditorShell, RefilledWindowSurvivesPostedRetire) {
		start();
		useFactory();
		shell->openPanel("test.doc", "a");
		tearOut(pid("test.doc", "a"));
		shell->area("w1").close(pid("test.doc", "a"));
		// The retire is posted; the window is refilled before the queue runs.
		shell->area("w1").open(pid("test.doc", "b"), None);
		queue.drain();

		EXPECT_TRUE(closedWindows.empty());
		EXPECT_TRUE(shell->tree("w1").stackOf(pid("test.doc", "b")).has_value());
	}

	TEST_F(EditorShell, DocumentReopensClosedWindow) {
		start();
		useFactory();
		shell->openPanel("test.doc", "a");
		tearOut(pid("test.doc", "a"));
		shell->area("w1").close(pid("test.doc", "a"));
		queue.drain();
		ASSERT_EQ(closedWindows.size(), 1uz);

		shell->openPanel("test.doc", "b");
		ASSERT_EQ(opened.size(), 2uz);
		EXPECT_EQ(opened[1].first, "w1");
		EXPECT_TRUE(shell->tree("w1").stackOf(pid("test.doc", "b")).has_value());
		EXPECT_EQ(shell->layout().nextWindowId, 2uLL);
	}

	TEST_F(EditorShell, ClosedToolPanelReopensInMain) {
		start();
		useFactory();
		tearOut(pid("editor.properties"));
		shell->area("w1").close(pid("editor.properties"));
		queue.drain();
		ASSERT_EQ(closedWindows.size(), 1uz);

		shell->openPanel("editor.properties", "");

		EXPECT_EQ(opened.size(), 1uz);
		EXPECT_TRUE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
	}

	TEST_F(EditorShell, ShowToolPanelReturnsTornOutPanel) {
		start();
		useFactory();
		tearOut(pid("editor.properties"));
		ASSERT_EQ(opened.size(), 1uz);

		shell->showToolPanel("editor.properties");
		queue.drain();

		EXPECT_EQ(closedWindows.size(), 1uz);
		EXPECT_TRUE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_EQ(opened.size(), 1uz);
	}

	TEST_F(EditorShell, StartRestoresSecondaryWindows) {
		start();
		useFactory();
		tearOut(pid("editor.properties"));
		shell->saveNow();
		shell->unmount();
		opened.clear();
		closedNow.clear();

		shell = makeShell();
		useFactory();
		start();

		ASSERT_EQ(opened.size(), 1uz);
		EXPECT_EQ(opened[0].first, "w1");
		EXPECT_EQ(opened[0].second.offset, (math::ivec2 { 900, 100 }));
		EXPECT_TRUE(shell->tree("w1").stackOf(pid("editor.properties")).has_value());
		EXPECT_FALSE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
	}

	// Single-window shells (no window factory, W43.15 pending) fold stored secondary windows into main.
	TEST_F(EditorShell, StartWithoutFactoryFoldsSecondaryWindowsIntoMain) {
		start();
		useFactory();
		tearOut(pid("editor.properties"));
		shell->saveNow();
		shell->unmount();
		opened.clear();

		shell = makeShell();
		start();

		EXPECT_TRUE(opened.empty());
		EXPECT_TRUE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_FALSE(shell->area("main").canTearOut(pid("editor.properties")));
		const auto stack = shell->tree("main").stackOf(pid("editor.properties"));
		ASSERT_TRUE(stack.has_value());
		const auto& folded = std::get<DockStack>(*shell->tree("main").node(stack.value()));
		EXPECT_NE(folded.panels[folded.active], pid("editor.properties"));
	}

	TEST_F(EditorShell, ResetClosesSecondaryWindows) {
		start();
		useFactory();
		tearOut(pid("editor.properties"));

		shell->resetLayout();
		settle();
		press(keyEnter);

		EXPECT_EQ(closedWindows.size(), 1uz);
		EXPECT_TRUE(shell->tree("main").stackOf(pid("editor.properties")).has_value());
		EXPECT_EQ(count(shell->tree("main")), 4uz);
	}

	TEST_F(EditorShell, SwitchProjectSwapsSecondaryWindows) {
		start("a");
		useFactory();
		tearOut(pid("editor.properties"));

		shell->switchProject("b");
		EXPECT_EQ(closedWindows.size(), 1uz);
		EXPECT_TRUE(std::ranges::any_of(shell->layout().geometry, [](const auto& r_) { return r_.id == "w1"; }));
		EXPECT_EQ(count(shell->tree("main")), 4uz);
		EXPECT_EQ(opened.size(), 1uz);

		shell->switchProject("a");
		ASSERT_EQ(opened.size(), 2uz);
		EXPECT_EQ(opened[1].first, "w1");
		EXPECT_TRUE(shell->tree("w1").stackOf(pid("editor.properties")).has_value());
	}

	TEST_F(EditorShell, UnmountClosesSecondaryWindowsNow) {
		start();
		useFactory();
		shell->openPanel("test.doc", "a");
		tearOut(pid("editor.properties"));
		tearOut(pid("test.doc", "a"));
		ASSERT_EQ(opened.size(), 2uz);

		shell->unmount();

		EXPECT_EQ(closedNow.size(), 2uz);
		EXPECT_TRUE(closedWindows.empty());
		EXPECT_TRUE(closedAreas.empty());
	}

	TEST_F(EditorShell, UnmountNeverReleasesSceneOfSecondaryWindow) {
		startWithSceneInSecondaryWindow();

		shell->unmount();

		EXPECT_TRUE(collected.empty());
	}

	TEST_F(EditorShell, ProjectSwitchReleasesSceneOfSecondaryWindow) {
		startWithSceneInSecondaryWindow();
		const auto scene = wptr<Widget> { shell->area("w1").content(pid("test.scene")) };
		ASSERT_FALSE(scene.expired());

		shell->switchProject("b");

		EXPECT_NE(std::ranges::find(collected, scene.lock()), collected.end());
		EXPECT_FALSE(scene.expired());
	}

	TEST_F(EditorShell, WindowButtonsTriggerTheirAction) {
		useTheme();
		start();
		window->setNativeWindow(&native);
		settle();

		const auto minimize = named<ActionButton>("header-minimize");
		const auto maximize = named<ActionButton>("header-maximize");
		const auto close = named<ActionButton>("header-close");
		ASSERT_NE(minimize, nullptr);
		ASSERT_NE(maximize, nullptr);
		ASSERT_NE(close, nullptr);

		click(minimize);
		EXPECT_EQ(native.minimized, 1u);
		EXPECT_EQ(native.maximizeRequests.size(), 0uz);
		EXPECT_EQ(native.closeRequests, 0u);

		click(maximize);
		EXPECT_EQ(native.minimized, 1u);
		ASSERT_EQ(native.maximizeRequests.size(), 1uz);
		EXPECT_TRUE(native.maximizeRequests.back());
		EXPECT_EQ(native.closeRequests, 0u);

		click(close);
		EXPECT_EQ(native.minimized, 1u);
		EXPECT_EQ(native.maximizeRequests.size(), 1uz);
		EXPECT_EQ(native.closeRequests, 1u);

		native.isMaximized = true;
		click(maximize);
		EXPECT_EQ(native.minimized, 1u);
		ASSERT_EQ(native.maximizeRequests.size(), 2uz);
		EXPECT_FALSE(native.maximizeRequests.back());
		EXPECT_EQ(native.closeRequests, 1u);
	}

	TEST_F(EditorShell, WindowButtonsTakeNoFocus) {
		startFramed();

		for (const auto* name : { "header-minimize", "header-maximize", "header-close" }) {
			const auto button = named<ActionButton>(name);
			ASSERT_NE(button, nullptr) << name;
			click(button);
			EXPECT_FALSE(button->state().isFocus()) << name;
			EXPECT_FALSE(button->isFocusable()) << name;
		}
	}

	TEST_F(EditorShell, HeaderPublishesDragAreas) {
		using hg::engine::platform::WindowFrameHit;

		startFramed();
		syncShell();

		const auto& band = native.dragAreas.band;
		EXPECT_EQ(band.offsetX, 0);
		EXPECT_EQ(band.offsetY, 0);
		EXPECT_EQ(band.width, 1600);
		EXPECT_EQ(band.height, 38);

		for (const auto* label : { "File", "Edit", "View", "Build", "Window", "Help" }) {
			const auto text = textIn(root(), label);
			ASSERT_NE(text, nullptr) << label;
			EXPECT_EQ(hitAt(centreOf(text)), WindowFrameHit::eClient) << label;
		}

		for (const auto* name : { "header-minimize", "header-maximize", "header-close" }) {
			const auto button = named<ActionButton>(name);
			ASSERT_NE(button, nullptr) << name;
			EXPECT_EQ(hitAt(centreOf(button)), WindowFrameHit::eClient) << name;
		}

		const auto field = surfaceOf(root(), editor::ui::EditorUiComponentNames::ctrlkField);
		const auto help = textIn(root(), "Help");
		const auto minimize = named<ActionButton>("header-minimize");
		ASSERT_NE(field, nullptr);
		const auto at = centreOf(field);
		EXPECT_EQ(hitAt(at), WindowFrameHit::eClient);

		const auto& f = field->getLayoutState();
		const auto& h = help->getLayoutState();
		const auto left = (h.layoutOffset.x + h.layoutSize.x + f.layoutOffset.x) * 0.5F;
		const auto right = (f.layoutOffset.x + f.layoutSize.x + minimize->getLayoutState().layoutOffset.x) * 0.5F;
		EXPECT_EQ(hitAt(math::ivec2 { static_cast<s32>(left), at.y }), WindowFrameHit::eDrag);
		EXPECT_EQ(hitAt(math::ivec2 { static_cast<s32>(right), at.y }), WindowFrameHit::eDrag);
	}

	TEST_F(EditorShell, DragAreasFollowTheWindowWidth) {
		startFramed();
		syncShell();
		resize(1200.F);
		syncShell();

		EXPECT_EQ(native.dragAreas.band.width, 1200);
		const auto close = named<ActionButton>("header-close");
		ASSERT_NE(close, nullptr);
		EXPECT_EQ(
			hg::engine::platform::hitWindowFrame(centreOf(close), math::ivec2 { 1200, 900 }, 0, native.dragAreas),
			hg::engine::platform::WindowFrameHit::eClient
		);
	}

	TEST_F(EditorShell, UnchangedHeaderPublishesOnce) {
		startFramed();
		syncShell();
		syncShell();
		syncShell();

		EXPECT_EQ(native.dragAreaUpdates, 1u);
	}

	TEST_F(EditorShell, OpenMenuStopsDragging) {
		startFramed();
		syncShell();

		click(named<ActionButton>("header-view"));
		syncShell();
		EXPECT_EQ(native.dragAreas.band.width, 0);
		EXPECT_EQ(native.dragAreas.band.height, 0);

		press(keyEscape);
		settle();
		ASSERT_FALSE(router().hasOpenPopup(window.get()));
		syncShell();
		EXPECT_EQ(native.dragAreas.band.width, 1600);
	}

	TEST_F(EditorShell, ModalKeepsDragging) {
		startFramed();

		shell->resetLayout();
		settle();
		ASSERT_TRUE(router().activeModal().has_value());
		syncShell();

		EXPECT_EQ(native.dragAreas.band.width, 1600);
	}

	TEST_F(EditorShell, MaximizeIconFollowsTheWindow) {
		startFramed();
		const auto button = named<ActionButton>("header-maximize");
		ASSERT_NE(button, nullptr);
		const auto shown = [&]() {
			const auto glyph = Cast<WindowGlyph>(surfaceOf(button, editor::ui::EditorUiComponentNames::windowGlyph));
			return glyph != nullptr ? SomeVal<WindowGlyphKind>(glyph->kind()) : None;
		};
		EXPECT_EQ(shown(), WindowGlyphKind::eMaximize);

		native.isMaximized = true;
		syncShell();
		settle();
		EXPECT_EQ(shown(), WindowGlyphKind::eRestore);
		const auto& layout = surfaceOf(button, editor::ui::EditorUiComponentNames::windowGlyph)->getLayoutState();
		EXPECT_FLOAT_EQ(layout.layoutSize.x, 10.F);
		EXPECT_FLOAT_EQ(layout.layoutSize.y, 10.F);

		native.isMaximized = false;
		syncShell();
		settle();
		EXPECT_EQ(shown(), WindowGlyphKind::eMaximize);
	}

	TEST_F(EditorShell, UnmountPublishesNothing) {
		startFramed();
		syncShell();
		const auto published = native.dragAreaUpdates;

		shell->unmount();
		native.isMaximized = true;
		resize(1200.F);
		syncShell();

		EXPECT_EQ(native.dragAreaUpdates, published);
	}

	TEST_F(EditorShell, WindowButtonsKeepTheirSize) {
		useTheme();
		start();

		for (const auto width : { 1600.F, 960.F, 500.F, 420.F }) {
			SCOPED_TRACE(width);
			resize(width);

			auto right = width;
			for (const auto* name : { "header-close", "header-maximize", "header-minimize" }) {
				const auto button = named<ActionButton>(name);
				ASSERT_NE(button, nullptr) << name;
				const auto& layout = button->getLayoutState();
				EXPECT_FLOAT_EQ(layout.layoutSize.x, 46.F) << name;
				EXPECT_FLOAT_EQ(layout.layoutSize.y, 38.F) << name;
				EXPECT_FLOAT_EQ(layout.layoutOffset.y, 0.F) << name;
				EXPECT_FLOAT_EQ(layout.layoutOffset.x + layout.layoutSize.x, right) << name;
				right = layout.layoutOffset.x;
			}
		}
	}

	TEST_F(EditorShell, SearchFieldGivesWayFirst) {
		useTheme();
		start();

		constexpr auto labels = std::array { "File", "Edit", "View", "Build", "Window", "Help" };
		auto labelWidths = Vector<float> {};

		for (const auto width : { 1600.F, 960.F, 600.F }) {
			SCOPED_TRACE(width);
			resize(width);

			const auto header = named<Widget>("header-bar");
			ASSERT_NE(header, nullptr);
			const auto field = surfaceOf(header, editor::ui::EditorUiComponentNames::ctrlkField);
			const auto hint = textIn(header, "Search anywhere");
			const auto minimize = named<ActionButton>("header-minimize");
			ASSERT_NE(field, nullptr);
			ASSERT_NE(hint, nullptr);
			ASSERT_NE(minimize, nullptr);
			const auto& box = field->getLayoutState();

			if (width > 600.F) {
				EXPECT_FLOAT_EQ(box.layoutSize.x, 360.F);
			} else {
				EXPECT_LT(box.layoutSize.x, 360.F);
				EXPECT_LE(box.layoutOffset.x + box.layoutSize.x, minimize->getLayoutState().layoutOffset.x);
				EXPECT_LE(hint->parent()->getLayoutState().layoutSize.x, box.layoutSize.x);
			}

			for (auto i = 0uz; i < labels.size(); ++i) {
				const auto label = textIn(header, labels[i]);
				ASSERT_NE(label, nullptr) << labels[i];
				if (width == 1600.F) {
					labelWidths.push_back(label->getLayoutState().layoutSize.x);
				} else {
					EXPECT_FLOAT_EQ(label->getLayoutState().layoutSize.x, labelWidths[i]) << labels[i];
				}
			}
		}
	}

	TEST_F(EditorShell, ModalBlocksWindowButtons) {
		useTheme();
		start();
		window->setNativeWindow(&native);
		settle();

		// The dialog's layer hides the header from a name lookup, so take the buttons first.
		const auto buttons = std::array {
			named<ActionButton>("header-minimize"),
			named<ActionButton>("header-maximize"),
			named<ActionButton>("header-close")
		};

		shell->resetLayout();
		settle();
		ASSERT_NE(router().activeModal(), None);
		for (const auto& button : buttons) {
			ASSERT_NE(button, nullptr);
			click(button);
		}

		EXPECT_EQ(native.minimized, 0u);
		EXPECT_EQ(native.closeRequests, 0u);
		EXPECT_TRUE(native.maximizeRequests.empty());
	}

	TEST_F(EditorShell, WindowButtonsWithoutNativeWindow) {
		useTheme();
		start();
		settle();
		ASSERT_EQ(window->nativeWindow(), nullptr);

		ASSERT_NO_FATAL_FAILURE(clickWindowButtons());

		window->setNativeWindow(&native);
		settle();
		ASSERT_NO_FATAL_FAILURE(clickWindowButtons());

		EXPECT_EQ(native.minimized, 1u);
		EXPECT_EQ(native.maximizeRequests.size(), 1uz);
		EXPECT_EQ(native.closeRequests, 1u);
	}

	/**/

	namespace {
		void addStored(ref<ProjectShellState> state_, const u64 stack_, const StringView key_) {
			state_.windows.front().dock.insertIntoStack(stack_, pid("test.doc", key_), None);
			state_.documents.push_back(DocumentRecord { .panel = pid("test.doc", key_), .state = String { "s:" } + String { key_ } });
		}

		[[nodiscard]] u64 defaultStack(const StringView kind_) {
			return *makeDefaultProjectState().windows.front().dock.stackOf(pid(kind_));
		}
	}
}
