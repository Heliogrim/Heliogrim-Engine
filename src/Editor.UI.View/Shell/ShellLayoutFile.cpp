#include <ryml/ryml.hpp>
#include <ryml/ryml_std.hpp>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <ShlObj.h>
#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Ole32.lib")
#endif

/**/

#include "ShellLayoutFile.hpp"

import Editor.Action;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::diag;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace {
	enum class FailKind : u8 {
		eMalformed,
		eOlder,
		eNewer
	};

	struct LayoutFailure {
		FailKind kind;
		std::string message;
	};

	[[nodiscard]] ShellLayout parseLayout(const std::string_view text_, ref<u32> version_);

	[[nodiscard]] std::string emitLayout(ref<const ShellLayout> layout_);

	[[nodiscard]] bool moveAside(ref<const std::filesystem::path> path_, const std::string_view suffix_);

	[[nodiscard]] Result<ShellLayout, Diagnostic> readImpl(ref<const std::filesystem::path> path_, ref<u32> version_);

	/** `path::string()` throws on MSVC for paths outside the ANSI code page; UTF-8 does not. */
	[[nodiscard]] std::string textOf(ref<const std::filesystem::path> path_) noexcept;
}

std::filesystem::path editor::ui::shellLayoutPath() {
	auto base = std::filesystem::path {};
#ifdef _WIN32
	// per machine like the pipeline cache, not roaming
	// shortcut: duplicates the LocalAppData lookup of the pipeline cache files, fold into one shared helper with the Utf8String/pathToUtf8 work (PR #435)
	auto raw = PWSTR { nullptr };
	if (SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw) == S_OK) { base = raw; }
	CoTaskMemFree(raw);
#else
	if (const auto* x = std::getenv("XDG_CONFIG_HOME")) { base = x; }
	else if (const auto* h = std::getenv("HOME")) { base = std::filesystem::path { h } / ".config"; }
#endif
	if (base.empty()) { base = std::filesystem::temp_directory_path(); }

	return base / "Heliogrim" / "Editor" / "shell-layout.yaml";
}

Result<ShellLayout, Diagnostic> editor::ui::readShellLayout(ref<const std::filesystem::path> path_) {
	auto version = 0u;

	return readImpl(path_, version);
}

Result<void, Diagnostic> editor::ui::writeShellLayout(ref<const std::filesystem::path> path_, ref<const ShellLayout> layout_) {
	const auto text = emitLayout(layout_);

	auto ec = std::error_code {};
	if (path_.has_parent_path()) { std::filesystem::create_directories(path_.parent_path(), ec); }

	const auto bytes = std::span<const u8> { reinterpret_cast<ptr<const u8>>(text.data()), text.size() };
	if (not writeAtomic(path_, bytes)) {
		return Diagnostic::error(editor::codes::edt("layout-write-failed"), std::format("cannot write '{}'", textOf(path_)));
	}

	return Result<void, Diagnostic>::expected();
}

ShellLayout editor::ui::loadOrEmpty(ref<const std::filesystem::path> path_, ref<NotificationCenter> notices_) {
	auto ec = std::error_code {};
	if (not std::filesystem::exists(path_, ec)) { return {}; }

	auto version = 0u;
	auto result = readImpl(path_, version);
	if (result.has_value()) { return std::move(result).value(); }

	const auto& diag = result.error();
	const auto newer = diag.code() != nullptr && diag.code()->key == "layout-newer-version";
	const auto suffix = newer ? std::format(".v{}.bak", version) : std::string { ".bad.bak" };
	const auto kept = moveAside(path_, suffix);

	notices_.post(
		Notice {
			.id = 0uLL,
			.severity = NoticeSeverity::eWarning,
			.origin = NoticeOrigin::eBackground,
			.title = "Shell layout reset",
			.description = String { kept
					? std::format("{} The old file was kept as '*{}'.", diag.message(), suffix)
					: std::format("{} The old file could not be moved aside and stays in place.", diag.message()) },
			.actions = {},
			.progress = nullptr,
			.group = {},
			.posted = std::chrono::steady_clock::now()
		}
	);

	return {};
}

/**/

namespace {
	[[nodiscard]] ryml::csubstr cs(const std::string_view s_) { return ryml::csubstr { s_.data(), s_.size() }; }

	[[noreturn]] void fail(std::string message_, const FailKind kind_ = FailKind::eMalformed) {
		throw LayoutFailure { kind_, std::move(message_) };
	}

	[[noreturn]] void onRymlError(ptr<const char> msg_, const std::size_t len_, ryml::Location, ptr<void>) {
		fail(std::format("yaml: {}", std::string_view { msg_, len_ }));
	}

	/* write */

	void putStr(ryml::NodeRef parent_, const std::string_view key_, const std::string_view value_, const bool quoteKey_ = false) {
		auto c = parent_.append_child();
		auto k = cs(key_);
		c << ryml::key(k);
		c << cs(value_);
		c.set_val_style(ryml::VAL_DQUO);
		if (quoteKey_) { c.set_key_style(ryml::KEY_DQUO); }
	}

	template <typename Ty_>
	void putNum(ryml::NodeRef parent_, const std::string_view key_, const Ty_ value_) {
		auto c = parent_.append_child();
		auto k = cs(key_);
		c << ryml::key(k);
		c << value_;
	}

	[[nodiscard]] ryml::NodeRef putContainer(
		ryml::NodeRef parent_,
		const std::string_view key_,
		const ryml::NodeType_e type_,
		const bool quoteKey_ = false
	) {
		auto c = parent_.append_child();
		auto k = cs(key_);
		c << ryml::key(k);
		c |= type_;
		if (quoteKey_) { c.set_key_style(ryml::KEY_DQUO); }

		return c;
	}

	void putPair(ryml::NodeRef parent_, const std::string_view key_, ref<const math::ivec2> v_) {
		auto seq = putContainer(parent_, key_, ryml::SEQ);
		seq.append_child() << v_.x;
		seq.append_child() << v_.y;
	}

	void putPanel(ryml::NodeRef map_, ref<const PanelId> panel_) {
		putStr(map_, "kind", panel_.kind);
		putStr(map_, "key", panel_.key);
	}

	[[nodiscard]] std::string_view stripName(const EdgeStrip strip_) {
		switch (strip_) {
			case EdgeStrip::eLeft: { return "left"; }
			case EdgeStrip::eRight: { return "right"; }
			default: { return "bottom"; }
		}
	}

	void putWindow(ryml::NodeRef seq_, ref<const WindowDock> window_) {
		auto w = seq_.append_child();
		w |= ryml::MAP;
		putStr(w, "id", window_.id);
		putNum(w, "root", window_.dock.root());

		auto nodes = putContainer(w, "nodes", ryml::SEQ);
		for (const auto& node : window_.dock.nodes()) {
			auto n = nodes.append_child();
			n |= ryml::MAP;
			if (const auto* split = std::get_if<DockSplit>(&node)) {
				putNum(n, "id", split->id);
				putStr(n, "type", "split");
				putStr(n, "axis", split->axis == SplitAxis::eHorizontal ? "h" : "v");
				auto children = putContainer(n, "children", ryml::SEQ);
				for (const auto child : split->children) { children.append_child() << child; }
				auto fractions = putContainer(n, "fractions", ryml::SEQ);
				for (const auto fraction : split->fractions) { fractions.append_child() << fraction; }

			} else {
				const auto& stack = std::get<DockStack>(node);
				putNum(n, "id", stack.id);
				putStr(n, "type", "stack");
				auto panels = putContainer(n, "panels", ryml::SEQ);
				for (const auto& panel : stack.panels) {
					auto p = panels.append_child();
					p |= ryml::MAP;
					putPanel(p, panel);
				}
				putNum(n, "active", stack.active);
			}
		}

		auto collapsed = putContainer(w, "collapsed", ryml::SEQ);
		for (const auto& [panel, strip] : window_.dock.collapsedPanels()) {
			auto c = collapsed.append_child();
			c |= ryml::MAP;
			putPanel(c, panel);
			putStr(c, "strip", stripName(strip));
		}
	}

	std::string emitLayout(ref<const ShellLayout> layout_) {
		auto tree = ryml::Tree {};
		auto root = tree.rootref();
		root |= ryml::MAP;
		putNum(root, "version", ShellLayout::formatVersion);
		putNum(root, "nextWindowId", layout_.nextWindowId);

		auto geometry = putContainer(root, "geometry", ryml::SEQ);
		for (const auto& g : layout_.geometry) {
			auto m = geometry.append_child();
			m |= ryml::MAP;
			putStr(m, "id", g.id);
			putPair(m, "offset", g.offset);
			putPair(m, "size", g.size);
			putStr(m, "monitor", g.monitor);
			putPair(m, "monitorOffset", g.monitorOffset);
			putPair(m, "monitorSize", g.monitorSize);
			putNum(m, "monitorScale", g.monitorScale);
			putStr(m, "maximized", g.maximized ? "true" : "false");
		}

		auto projects = putContainer(root, "projects", ryml::MAP);
		for (const auto& [id, project] : layout_.projects) {
			auto p = putContainer(projects, id, ryml::MAP, true);

			auto windows = putContainer(p, "windows", ryml::SEQ);
			for (const auto& window : project.windows) { putWindow(windows, window); }

			auto placement = putContainer(p, "lastPlacement", ryml::MAP);
			for (const auto& [kind, place] : project.lastPlacement) {
				auto m = putContainer(placement, kind, ryml::MAP, true);
				putStr(m, "window", place.window);
				putNum(m, "stack", place.stack);
			}

			auto documents = putContainer(p, "documents", ryml::SEQ);
			for (const auto& doc : project.documents) {
				auto d = documents.append_child();
				d |= ryml::MAP;
				putPanel(d, doc.panel);
				putStr(d, "state", doc.state);
			}
		}

		return ryml::emitrs_yaml<std::string>(tree);
	}

	/* read */

	[[nodiscard]] ryml::ConstNodeRef child(const ryml::ConstNodeRef map_, const std::string_view key_) {
		if (not map_.is_map() || not map_.has_child(cs(key_))) { fail(std::format("missing key '{}'", key_)); }

		return map_[cs(key_)];
	}

	[[nodiscard]] ryml::ConstNodeRef seqChild(const ryml::ConstNodeRef map_, const std::string_view key_) {
		const auto c = child(map_, key_);
		if (not c.is_seq()) { fail(std::format("'{}' is not a list", key_)); }

		return c;
	}

	template <typename Ty_>
	[[nodiscard]] Ty_ number(const ryml::ConstNodeRef node_) {
		auto value = Ty_ {};
		if (not node_.has_val() || not c4::from_chars(node_.val(), &value)) { fail("expected a number"); }

		return value;
	}

	template <typename Ty_>
	[[nodiscard]] Ty_ numberOf(const ryml::ConstNodeRef map_, const std::string_view key_) {
		return number<Ty_>(child(map_, key_));
	}

	[[nodiscard]] String text(ryml::csubstr s_) { return String { s_.str, s_.len }; }

	[[nodiscard]] String text(const ryml::ConstNodeRef node_) {
		if (not node_.has_val()) { fail("expected a string"); }

		return String { node_.val().str, node_.val().len };
	}

	[[nodiscard]] String textOf(const ryml::ConstNodeRef map_, const std::string_view key_) { return text(child(map_, key_)); }

	[[nodiscard]] math::ivec2 pairOf(const ryml::ConstNodeRef map_, const std::string_view key_) {
		const auto seq = seqChild(map_, key_);
		if (seq.num_children() != 2) { fail(std::format("'{}' needs two numbers", key_)); }

		return math::ivec2 { number<s32>(seq[0]), number<s32>(seq[1]) };
	}

	[[nodiscard]] PanelId panelOf(const ryml::ConstNodeRef map_) { return PanelId { textOf(map_, "kind"), textOf(map_, "key") }; }

	[[nodiscard]] WindowDock windowOf(const ryml::ConstNodeRef w_) {
		const auto id = textOf(w_, "id");
		const auto root = numberOf<u64>(w_, "root");

		auto nodes = Vector<DockNode> {};
		for (const auto n : seqChild(w_, "nodes").children()) {
			const auto nodeId = numberOf<u64>(n, "id");
			const auto type = textOf(n, "type");
			if (type == "split") {
				auto split = DockSplit {};
				split.id = nodeId;
				const auto axis = textOf(n, "axis");
				if (axis != "h" && axis != "v") { fail("unknown split axis"); }

				split.axis = axis == "h" ? SplitAxis::eHorizontal : SplitAxis::eVertical;
				for (const auto c : seqChild(n, "children").children()) { split.children.push_back(number<u64>(c)); }
				for (const auto f : seqChild(n, "fractions").children()) { split.fractions.push_back(number<float>(f)); }
				nodes.push_back(std::move(split));

			} else if (type == "stack") {
				auto stack = DockStack {};
				stack.id = nodeId;
				for (const auto p : seqChild(n, "panels").children()) { stack.panels.push_back(panelOf(p)); }
				stack.active = numberOf<u32>(n, "active");
				nodes.push_back(std::move(stack));

			} else {
				fail("unknown dock node type");
			}
		}

		auto collapsed = Vector<std::pair<PanelId, EdgeStrip>> {};
		for (const auto c : seqChild(w_, "collapsed").children()) {
			const auto strip = textOf(c, "strip");
			if (strip == "left") { collapsed.emplace_back(panelOf(c), EdgeStrip::eLeft); }
			else if (strip == "right") { collapsed.emplace_back(panelOf(c), EdgeStrip::eRight); }
			else if (strip == "bottom") { collapsed.emplace_back(panelOf(c), EdgeStrip::eBottom); }
			else { fail("unknown edge strip"); }
		}

		auto tree = DockTree::fromNodes(std::move(nodes), root, std::move(collapsed));
		if (not tree.has_value()) { fail(std::format("dock tree of window '{}' is inconsistent", id)); }

		return WindowDock { id, std::move(tree).value() };
	}

	[[nodiscard]] ProjectShellState projectOf(const ryml::ConstNodeRef p_) {
		auto project = ProjectShellState {};
		for (const auto w : seqChild(p_, "windows").children()) { project.windows.push_back(windowOf(w)); }
		if (project.windows.empty() || project.windows.front().id != mainWindowId) { fail("the first window of a project must be 'main'"); }

		const auto placement = child(p_, "lastPlacement");
		if (not placement.is_map()) { fail("'lastPlacement' is not a map"); }

		for (const auto kind : placement.children()) {
			project.lastPlacement.insert_or_assign(
				text(kind.key()),
				PanelPlace { textOf(kind, "window"), numberOf<u64>(kind, "stack") }
			);
		}

		for (const auto d : seqChild(p_, "documents").children()) {
			auto panel = panelOf(d);
			const auto placed = std::ranges::any_of(
				project.windows,
				[&](ref<const WindowDock> window_) { return window_.dock.stackOf(panel).has_value(); }
			);
			if (not placed) { fail(std::format("document '{}:{}' is in none of the project's trees", panel.kind, panel.key)); }

			project.documents.push_back(DocumentRecord { std::move(panel), textOf(d, "state") });
		}

		return project;
	}

	Result<ShellLayout, Diagnostic> readImpl(ref<const std::filesystem::path> path_, ref<u32> version_) {
		auto in = std::ifstream { path_, std::ios::binary };
		if (not in) {
			return Diagnostic::error(editor::codes::edt("layout-unreadable"), std::format("cannot open '{}'", textOf(path_)));
		}

		// A layout is a few KiB; a huge file is corrupt or hostile and is treated as broken.
		constexpr auto maxBytes = std::streamoff { 4 } << 20;
		in.seekg(0, std::ios::end);
		if (in.tellg() > maxBytes) {
			return Diagnostic::error(editor::codes::edt("layout-malformed"), "the layout file is too large.");
		}

		in.seekg(0, std::ios::beg);
		const auto text = std::string { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };

		try {
			return parseLayout(text, version_);
		} catch (const LayoutFailure& err) {
			switch (err.kind) {
				case FailKind::eNewer: {
					return Diagnostic::error(editor::codes::edt("layout-newer-version"), String { err.message });
				}
				case FailKind::eOlder: {
					return Diagnostic::error(editor::codes::edt("layout-version-unsupported"), String { err.message });
				}
				case FailKind::eMalformed: {
					return Diagnostic::error(editor::codes::edt("layout-malformed"), String { err.message });
				}
			}
			std::unreachable();
		} catch (const std::exception& err) {
			// Anything else the parser throws (bad_alloc, ryml) still takes the renamed-aside path.
			return Diagnostic::error(editor::codes::edt("layout-malformed"), String { err.what() });
		}
	}

	std::string textOf(ref<const std::filesystem::path> path_) noexcept {
		try {
			return utf8Text(path_.u8string());
		} catch (...) {
			return "<path>";
		}
	}

	ShellLayout parseLayout(const std::string_view text_, ref<u32> version_) {
		const auto callbacks = ryml::Callbacks { nullptr, nullptr, nullptr, &onRymlError };
		auto handler = ryml::EventHandlerTree { callbacks };
		auto parser = ryml::Parser { &handler };
		auto tree = ryml::Tree { callbacks };
		ryml::parse_in_arena(&parser, ryml::csubstr { "shell-layout" }, cs(text_), &tree);

		const auto root = tree.rootref();
		version_ = numberOf<u32>(root, "version");
		if (version_ > ShellLayout::formatVersion) {
			fail(std::format("the layout file has version {}, this editor reads {}.", version_, ShellLayout::formatVersion), FailKind::eNewer);
		}
		// shortcut: no migration yet, version 1 is the first format, add the P9 upgrade steps here
		if (version_ < ShellLayout::formatVersion) {
			fail(std::format("the layout file has unsupported version {}.", version_), FailKind::eOlder);
		}

		auto layout = ShellLayout {};
		layout.nextWindowId = numberOf<u64>(root, "nextWindowId");

		for (const auto g : seqChild(root, "geometry").children()) {
			const auto maximized = textOf(g, "maximized");
			if (maximized != "true" && maximized != "false") { fail("'maximized' is not a bool"); }

			layout.geometry.push_back(
				WindowRecord {
					.id = textOf(g, "id"),
					.offset = pairOf(g, "offset"),
					.size = pairOf(g, "size"),
					.monitor = textOf(g, "monitor"),
					.monitorOffset = pairOf(g, "monitorOffset"),
					.monitorSize = pairOf(g, "monitorSize"),
					.monitorScale = numberOf<float>(g, "monitorScale"),
					.maximized = maximized == "true"
				}
			);
		}

		const auto projects = child(root, "projects");
		if (not projects.is_map()) { fail("'projects' is not a map"); }

		for (const auto p : projects.children()) {
			layout.projects.insert_or_assign(text(p.key()), projectOf(p));
		}

		return layout;
	}

	bool moveAside(ref<const std::filesystem::path> path_, const std::string_view suffix_) {
		auto target = path_;
		target += suffix_;
		auto ec = std::error_code {};
		std::filesystem::rename(path_, target, ec);

		return not ec;
	}
}
