#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>

import Editor.UI.View;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		namespace fs = std::filesystem;

		struct Fixture {
			Fixture() {
				static auto counter = 0;
				dir = fs::temp_directory_path() / std::format("hg-shell-layout-{}-{}", std::chrono::steady_clock::now().time_since_epoch().count(), counter++);
				fs::remove_all(dir);
				fs::create_directories(dir);
				file = dir / "shell.yaml";
			}

			~Fixture() {
				auto ec = std::error_code {};
				fs::remove_all(dir, ec);
			}

			fs::path dir;
			fs::path file;
			engine::reflow::UiQueue queue;
			NotificationCenter center { queue };

			[[nodiscard]] ShellLayout load() {
				auto layout = loadOrEmpty(file, center);
				queue.drain();
				return layout;
			}

			[[nodiscard]] std::size_t warnings() const { return center.history().size(); }

			void put(ref<const std::string> text_) const {
				auto out = std::ofstream { file, std::ios::binary };
				out << text_;
			}

			[[nodiscard]] std::string slurp() const {
				auto in = std::ifstream { file, std::ios::binary };
				return { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };
			}

			[[nodiscard]] bool has(const StringView name_) const { return fs::exists(dir / name_); }
		};

		[[nodiscard]] DockTree threeColumns() {
			auto nodes = Vector<DockNode> {};
			nodes.push_back(DockSplit { 1uLL, SplitAxis::eHorizontal, { 2uLL, 3uLL, 4uLL }, { 0.2F, 0.6F, 0.2F } });
			nodes.push_back(DockStack { 2uLL, { PanelId { "tree", "a" }, PanelId { "props", "b" } }, 1u });
			nodes.push_back(DockSplit { 3uLL, SplitAxis::eVertical, { 5uLL, 6uLL }, { 0.5F, 0.5F } });
			nodes.push_back(DockStack { 5uLL, { PanelId { "scene", "c" } }, 0u });
			nodes.push_back(DockStack { 6uLL, { PanelId { "scene", "f" } }, 0u });
			nodes.push_back(DockStack { 4uLL, { PanelId { "mystery-kind", "d" } }, 0u });

			auto collapsed = Vector<std::pair<PanelId, EdgeStrip>> {};
			collapsed.push_back({ PanelId { "props", "b" }, EdgeStrip::eRight });
			return DockTree::fromNodes(std::move(nodes), 1uLL, std::move(collapsed)).value();
		}

		[[nodiscard]] DockTree oneStack(const StringView kind_, const StringView key_) {
			auto nodes = Vector<DockNode> {};
			nodes.push_back(DockStack { 7uLL, { PanelId { String { kind_ }, String { key_ } } }, 0u });
			return DockTree::fromNodes(std::move(nodes), 7uLL, {}).value();
		}

		[[nodiscard]] bool same(ref<const DockTree> a_, ref<const DockTree> b_) {
			if (a_.root() != b_.root() || a_.collapsedPanels() != b_.collapsedPanels()) {
				return false;
			}

			const auto& an = a_.nodes();
			const auto& bn = b_.nodes();
			if (an.size() != bn.size()) {
				return false;
			}

			for (auto i = 0uz; i < an.size(); ++i) {
				if (an[i].index() != bn[i].index()) {
					return false;
				}

				if (const auto* s = std::get_if<DockSplit>(&an[i])) {
					const auto& t = std::get<DockSplit>(bn[i]);
					if (s->id != t.id || s->axis != t.axis || s->children != t.children || s->fractions != t.fractions) {
						return false;
					}

				} else {
					const auto& s2 = std::get<DockStack>(an[i]);
					const auto& t = std::get<DockStack>(bn[i]);
					if (s2.id != t.id || s2.panels != t.panels || s2.active != t.active) {
						return false;
					}
				}
			}

			return true;
		}

		[[nodiscard]] WindowRecord geometry(const StringView id_, const s32 x_) {
			return WindowRecord {
				.id = String { id_ }, .offset = { x_, 20 }, .size = { 1280, 720 }, .monitor = "DISPLAY1 \"main\"",
				.monitorOffset = { 0, 0 }, .monitorSize = { 1920, 1080 }, .monitorScale = 1.25F, .maximized = x_ == 0
			};
		}

		[[nodiscard]] ProjectShellState projectA() {
			auto p = ProjectShellState {};
			p.windows.push_back(WindowDock { "main", threeColumns() });
			p.windows.push_back(WindowDock { "w1", oneStack("scene", "e") });
			p.lastPlacement.insert_or_assign("tree", PanelPlace { "main", 2uLL });
			p.documents.push_back(DocumentRecord { PanelId { "scene", "c" }, "line one\nkey: value # not a comment\n" });
			return p;
		}

		[[nodiscard]] ProjectShellState projectB() {
			auto p = ProjectShellState {};
			p.windows.push_back(WindowDock { "main", oneStack("props", "z") });
			p.lastPlacement.insert_or_assign("props", PanelPlace { "main", 7uLL });
			p.documents.push_back(DocumentRecord { PanelId { "props", "z" }, "" });
			return p;
		}

		void expectEqual(ref<const ProjectShellState> a_, ref<const ProjectShellState> b_) {
			ASSERT_EQ(a_.windows.size(), b_.windows.size());
			for (auto i = 0uz; i < a_.windows.size(); ++i) {
				EXPECT_EQ(a_.windows[i].id, b_.windows[i].id);
				EXPECT_TRUE(same(a_.windows[i].dock, b_.windows[i].dock));
			}

			ASSERT_EQ(a_.lastPlacement.size(), b_.lastPlacement.size());
			for (const auto& [kind, place] : a_.lastPlacement) {
				const auto it = b_.lastPlacement.find(kind);
				ASSERT_TRUE(it != b_.lastPlacement.end());
				EXPECT_EQ(place.window, it->second.window);
				EXPECT_EQ(place.stack, it->second.stack);
			}

			ASSERT_EQ(a_.documents.size(), b_.documents.size());
			for (auto i = 0uz; i < a_.documents.size(); ++i) {
				EXPECT_EQ(a_.documents[i].panel, b_.documents[i].panel);
				EXPECT_EQ(a_.documents[i].state, b_.documents[i].state);
			}
		}

		[[nodiscard]] ShellLayout sample() {
			auto layout = ShellLayout {};
			layout.geometry.push_back(geometry("main", 0));
			layout.geometry.push_back(geometry("w1", 40));
			layout.nextWindowId = 5uLL;
			layout.projects.insert_or_assign("c:/users/x y/proj #1", projectA());
			layout.projects.insert_or_assign("d:/proj: b", projectB());
			return layout;
		}
	}

	TEST(ShellLayoutFile, RoundTrip) {
		auto f = Fixture {};
		const auto layout = sample();
		ASSERT_TRUE(writeShellLayout(f.file, layout).has_value());

		const auto read = readShellLayout(f.file);
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(read->nextWindowId, 5uLL);
		ASSERT_EQ(read->geometry.size(), 2uz);
		EXPECT_EQ(read->geometry[1].id, "w1");
		EXPECT_EQ(read->geometry[1].monitor, "DISPLAY1 \"main\"");
		EXPECT_EQ(read->geometry[1].offset.x, 40);
		EXPECT_EQ(read->geometry[1].monitorScale, 1.25F);
		EXPECT_TRUE(read->geometry[0].maximized);
		EXPECT_FALSE(read->geometry[1].maximized);
		ASSERT_EQ(read->projects.size(), 2uz);
		expectEqual(projectA(), read->projects.at("c:/users/x y/proj #1"));
	}

	TEST(ShellLayoutFile, PerProjectStateRoundTrips) {
		auto f = Fixture {};
		ASSERT_TRUE(writeShellLayout(f.file, sample()).has_value());
		const auto read = readShellLayout(f.file);
		ASSERT_TRUE(read.has_value());
		expectEqual(projectA(), read->projects.at("c:/users/x y/proj #1"));
		expectEqual(projectB(), read->projects.at("d:/proj: b"));
		EXPECT_EQ(read->geometry.size(), 2uz);
	}

	TEST(ShellLayoutFile, UnknownKindRoundTrips) {
		auto f = Fixture {};
		ASSERT_TRUE(writeShellLayout(f.file, sample()).has_value());
		const auto read = readShellLayout(f.file);
		ASSERT_TRUE(read.has_value());
		const auto& tree = read->projects.at("c:/users/x y/proj #1").windows[0].dock;
		EXPECT_TRUE(tree.stackOf(PanelId { "mystery-kind", "d" }).has_value());
	}

	TEST(ShellLayoutFile, DocumentOutsideTreesRenamedAside) {
		auto f = Fixture {};
		auto layout = sample();
		layout.projects.at("d:/proj: b").documents.push_back(DocumentRecord { PanelId { "props", "nowhere" }, "" });
		ASSERT_TRUE(writeShellLayout(f.file, layout).has_value());
		const auto loaded = f.load();
		EXPECT_TRUE(loaded.projects.empty());
		EXPECT_TRUE(f.has("shell.yaml.bad.bak"));
		EXPECT_FALSE(fs::exists(f.file));
		EXPECT_EQ(f.warnings(), 1uz);
	}

	TEST(ShellLayout, ProjectIdNormalises) {
		EXPECT_EQ(projectIdOf("C:\\Proj\\X"), projectIdOf("c:/proj/x/"));
		EXPECT_FALSE(projectIdOf("Z:/does/not/exist/at/all").empty());
	}

	TEST(ShellLayout, ProjectIdSurvivesNonAscii) {
		const auto id = projectIdOf(std::filesystem::path { u8"C:/Proj/\u00dcn\u00efcode \u2713" });
		EXPECT_FALSE(id.empty());
		EXPECT_EQ(id, projectIdOf(std::filesystem::path { u8"C:/Proj/\u00dcn\u00efcode \u2713/" }));
		EXPECT_EQ(id.substr(0, 8), "c:/proj/");
	}

	TEST(ShellLayoutFile, NewerVersionRenamedAside) {
		auto f = Fixture {};
		f.put("version: 99\nnextWindowId: 1\ngeometry: []\nprojects: {}\n");
		const auto loaded = f.load();
		EXPECT_TRUE(loaded.projects.empty());
		EXPECT_TRUE(f.has("shell.yaml.v99.bak"));
		EXPECT_EQ(f.warnings(), 1uz);
	}

	TEST(ShellLayoutFile, OlderVersionRenamedAside) {
		auto f = Fixture {};
		f.put("version: 0\nnextWindowId: 1\ngeometry: []\nprojects: {}\n");
		const auto loaded = f.load();
		EXPECT_TRUE(loaded.projects.empty());
		EXPECT_TRUE(f.has("shell.yaml.bad.bak"));
		EXPECT_EQ(f.warnings(), 1uz);
	}

	TEST(ShellLayoutFile, OversizedFileRenamedAside) {
		auto f = Fixture {};
		ASSERT_TRUE(writeShellLayout(f.file, sample()).has_value());
		// A valid layout padded past the cap with a trailing comment: only the size limit can reject it.
		f.put(f.slurp() + "\n# " + std::string(4uz << 20, 'x') + "\n");
		const auto loaded = f.load();
		EXPECT_TRUE(loaded.projects.empty());
		EXPECT_TRUE(f.has("shell.yaml.bad.bak"));
		EXPECT_EQ(f.warnings(), 1uz);
	}

	TEST(ShellLayoutFile, GarbageRenamedAside) {
		auto f = Fixture {};
		f.put("{{{{ : [ \x01\x02 ]]] ::: &&&\n\t- - -\n");
		const auto loaded = f.load();
		EXPECT_TRUE(loaded.projects.empty());
		EXPECT_TRUE(f.has("shell.yaml.bad.bak"));
		EXPECT_EQ(f.warnings(), 1uz);
	}

	TEST(ShellLayoutFile, TruncatedFileRenamedAside) {
		auto f = Fixture {};
		ASSERT_TRUE(writeShellLayout(f.file, sample()).has_value());
		const auto text = f.slurp();
		f.put(text.substr(0, text.size() / 2));
		const auto loaded = f.load();
		EXPECT_TRUE(loaded.projects.empty());
		EXPECT_TRUE(f.has("shell.yaml.bad.bak"));
		EXPECT_EQ(f.warnings(), 1uz);
	}

	TEST(ShellLayoutFile, BrokenTreeRenamedAside) {
		auto f = Fixture {};
		ASSERT_TRUE(writeShellLayout(f.file, sample()).has_value());
		auto text = f.slurp();
		const auto at = text.find("- 4\n");
		ASSERT_NE(at, std::string::npos);
		text.replace(at, 3, "- 99");
		f.put(text);
		const auto loaded = f.load();
		EXPECT_TRUE(loaded.projects.empty());
		EXPECT_TRUE(f.has("shell.yaml.bad.bak"));
		EXPECT_EQ(f.warnings(), 1uz);
	}

	TEST(ShellLayoutFile, MissingFileGivesEmptyWithoutWarning) {
		auto f = Fixture {};
		const auto loaded = f.load();
		EXPECT_TRUE(loaded.projects.empty());
		EXPECT_TRUE(loaded.geometry.empty());
		EXPECT_EQ(f.warnings(), 0uz);
	}
}
