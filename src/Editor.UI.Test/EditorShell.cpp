#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>
#include "TestWindowManager.hpp"

import Editor.UI.View;
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg;
using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;

namespace EditorShellModule {
	namespace {
		namespace fs = std::filesystem;
		using namespace std::chrono_literals;

		constexpr auto keyEnter = 0x0DU;
		constexpr auto keyEscape = 0x1BU;

		class Probe final :
			public Paint {
		public:
			String key;
			String state;
		};

		[[nodiscard]] PanelId pid(StringView kind_, StringView key_ = {}) {
			return PanelId { String { kind_ }, String { key_ } };
		}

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

			void noteMake() {
				expiredAtMake.push_back(std::ranges::all_of(watched, [](const auto& w_) { return w_.expired(); }));
			}
			ReflowState state;
			LayoutContext ctx {
				.localOffset = math::vec2 { 0.F },
				.localSize = math::vec2 { 320.F, 240.F },
				.localScale = 1.F
			};
			sptr<Window> window;
			uptr<editor::ui::EditorShell> shell;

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

			void addTool(const char* id_, const bool scene_ = false) {
				registry.add(
					PanelKind {
						.id = id_,
						.title = id_,
						.rendersScene = scene_,
						.tool = true,
						.make = [this](cref<PanelId>, StringView) -> sptr<Widget> {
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

				editor::ui::test::TestWindowManager::install();

				addTool("editor.scene-hierarchy");
				addTool("editor.scene-viewport", true);
				addTool("editor.properties");
				addTool("editor.asset-browser");
				registry.add(
					PanelKind {
						.id = "test.doc",
						.title = "Doc",
						.rendersScene = false,
						.tool = false,
						.make = [this](cref<PanelId> id_, StringView state_) -> sptr<Widget> {
							noteMake();
							if (id_.key.starts_with("missing:")) { return nullptr; }
							auto probe = make_sptr<Probe>();
							probe->key = id_.key;
							probe->state = String { state_ };
							made.push_back(probe);
							makeStates.push_back(probe->state);
							return probe;
						},
						.saveState = [](cref<Widget> widget_) -> String { return static_cast<cref<Probe>>(widget_).state; }
					}
				);

				window = make_sptr<Window>();
				window->setClientSize(math::vec2 { 320.F, 240.F });
				router().registerWindow(window);
				shell = makeShell();
			}

			void TearDown() override {
				shell.reset();
				router().unregisterWindow(window.get());
				window.reset();
				WindowManager::destroy();
				auto ec = std::error_code {};
				fs::remove_all(dir, ec);
			}

			[[nodiscard]] uptr<editor::ui::EditorShell> makeShell() {
				return make_uptr<editor::ui::EditorShell>(router(), registry, center, queue, file);
			}

			void start(const char* project_ = "a") {
				shell->mount(window);
				shell->switchProject(project_);
				tick();
			}

			[[nodiscard]] static u32 activeIndexOf(cref<DockTree> tree_, const u64 stack_) {
				return std::get<DockStack>(*tree_.node(stack_)).active;
			}

			[[nodiscard]] static u64 count(cref<DockTree> tree_) {
				auto total = u64 { 0 };
				for (const auto stack : tree_.stacks()) { total += std::get<DockStack>(*tree_.node(stack)).panels.size(); }
				return total;
			}

			[[nodiscard]] u64 stackOfTool(const char* kind_) const {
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
		EXPECT_EQ(root.axis, SplitAxis::eHorizontal);
		ASSERT_EQ(root.fractions.size(), 3uz);
		EXPECT_FLOAT_EQ(root.fractions[0], 0.2F);
		EXPECT_FLOAT_EQ(root.fractions[1], 0.6F);
		EXPECT_FLOAT_EQ(root.fractions[2], 0.2F);
		const auto& inner = std::get<DockSplit>(*tree.node(root.children[1]));
		EXPECT_EQ(inner.axis, SplitAxis::eVertical);
		ASSERT_EQ(inner.fractions.size(), 2uz);
		EXPECT_FLOAT_EQ(inner.fractions[0], 0.7F);
		EXPECT_FLOAT_EQ(inner.fractions[1], 0.3F);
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
		const auto read = [](cref<fs::path> path_) {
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

	namespace {
		/** Adds a stored document of test.doc to the stack of a project state. */
		void addStored(ProjectShellState& state_, const u64 stack_, const StringView key_) {
			state_.windows.front().dock.insertIntoStack(stack_, pid("test.doc", key_), None);
			state_.documents.push_back(DocumentRecord { .panel = pid("test.doc", key_), .state = String { "s:" } + String { key_ } });
		}

		[[nodiscard]] u64 defaultStack(const StringView kind_) {
			return *makeDefaultProjectState().windows.front().dock.stackOf(pid(kind_));
		}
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
			if (nestedBefore == nullptr) { continue; }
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
}
