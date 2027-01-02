#include <Engine.Common/GuidFormat.hpp>
#include <Engine.Common/Algo/Copy.hpp>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "Paging.hpp"
#include "ReadCommands.hpp"
#include "SceneScope.hpp"
#include "TypeNames.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Level;
import std;

using namespace hg::editor::agent;
using namespace hg::editor::ui;
using namespace hg::engine;
using namespace hg;

namespace {
	struct TreeArgs {
		Optional<Utf8String> root;
		u32 depth = std::numeric_limits<u32>::max();
		u32 limit = 50u;
		Optional<Utf8String> after;
		cli::Format format = cli::Format::eText;
	};

	struct TreeRow {
		String id;
		u32 depth;
		String type;
		String label;
	};

	constexpr auto treeCommand = cli::command<TreeArgs>(
		"tree",
		"Shows the loaded levels, their actors and component hierarchies.",
		cli::option<&TreeArgs::root>("root", "Id of the level, actor or component to start at."),
		cli::option<&TreeArgs::depth>("depth", "Rows this many steps below the root at most."),
		cli::option<&TreeArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&TreeArgs::after>("after", "Cursor of the previous page."),
		cli::option<&TreeArgs::format>("format", "Output format.", cli::formats)
	);

	[[nodiscard]] Vector<TreeRow> walk(ref<const SceneScope> scope_);

	[[nodiscard]] Vector<TreeRow> below(mref<Vector<TreeRow>> rows_, const StringView root_, const u32 depth_);

	Result<cli::Outcome, diag::Diagnostic> runTree(ref<const TreeArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerTreeCommand(ref<CommandRegistry> registry_) {
	registry_.add<treeCommand, &runTree>(PermissionLevel::eRead);
}

/**/

namespace {
	Vector<TreeRow> walk(ref<const SceneScope> scope_) {

		auto levels = Vector<std::pair<String, ptr<const core::Level>>> {};
		for (const auto level : scope_.levels) {
			levels.emplace_back(encodeGuid4228(level->assetGuid()), level);
		}
		std::ranges::sort(levels, {}, [](const auto& entry_) { return entry_.first; });

		auto rows = Vector<TreeRow> {};
		auto hierarchy = service::SceneHierarchyRows {};
		for (const auto& [levelId, level] : levels) {
			rows.push_back({ levelId, 0u, "Level", "" });

			auto actors = Vector<ptr<Actor>> {};
			if (scope_.single != nullptr) {
				actors.push_back(scope_.single);

			} else {
				CopyTo(level->getActors(), std::back_inserter(actors));
			}

			/* every row expanded, the id and type of a row are looked up by its key */
			auto expanded = Vector<service::SceneHierarchyKey> {};
			auto known = std::map<service::SceneHierarchyKey, std::pair<String, String>> {}; // NOLINT(ordered-container): the pair key has no std::hash
			for (const auto actor : actors) {
				const auto key = service::hierarchyKeyOf(service::keyOf(actor));
				expanded.push_back(key);
				known.emplace(key, std::pair<String, String> { encodeGuid4228(actor->guid()), "Actor" });

				for (const auto component : actor->getComponents()) {
					const auto componentKey = service::hierarchyKeyOf(service::keyOf(component));
					expanded.push_back(componentKey);
					known.emplace(
						componentKey,
						std::pair<String, String> { encodeGuid4228(component->guid()), typeName(component->getTypeId()) }
					);
				}
			}
			std::ranges::sort(expanded);

			for (const auto& row : hierarchy.collect(actors, expanded, acs::ComponentKey {})) {
				const auto& [id, type] = known[service::hierarchyKeyOf(row.key)];
				rows.push_back({ id, row.depth + 1u, type, String { row.label } });
			}
		}
		return rows;
	}

	Vector<TreeRow> below(mref<Vector<TreeRow>> rows_, const StringView root_, const u32 depth_) {

		auto first = rows_.begin();
		auto last = rows_.end();
		auto base = 0u;
		if (not root_.empty()) {
			first = std::ranges::find(rows_, root_, [](ref<const TreeRow> row_) { return StringView { row_.id }; });
			if (first == rows_.end()) {
				return {};
			}

			base = first->depth;
			last = std::find_if(first + 1, rows_.end(), [base](ref<const TreeRow> row_) { return row_.depth <= base; });
		}

		auto kept = Vector<TreeRow> {};
		for (auto iter = first; iter != last; ++iter) {
			if (iter->depth - base <= depth_) {
				iter->depth -= base;
				kept.push_back(std::move(*iter));
			}
		}
		return kept;
	}

	Result<cli::Outcome, diag::Diagnostic> runTree(ref<const TreeArgs> args_, ref<CommandOutput> out_) {

		const auto scope = readScene();
		if (not scope.has_value()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "the editor has no scene to read");
		}

		const auto root = args_.root.has_value() ? toByteString(*args_.root) : String {};
		const auto rows = below(walk(*scope), root, args_.depth);
		if (not root.empty() && rows.empty()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "no row of the tree has the id given to --root");
		}

		auto begin = std::size_t { 0uLL };
		if (args_.after.has_value()) {
			const auto after = toByteString(*args_.after);
			const auto iter = std::ranges::find(rows, after, &TreeRow::id);
			if (iter == rows.end()) {
				return diag::Diagnostic::error(codes::agt("not-run"), "the cursor given to --after is no longer a row");
			}

			begin = static_cast<std::size_t>(iter - rows.begin()) + 1uLL;
		}
		const auto page = pageAt(rows.size(), begin, args_.limit);

		out_.setColumns({ "id", "depth", "type", "label" });
		for (auto i = page.begin; i < page.end; ++i) {
			const auto depth = std::format("{}", rows[i].depth);
			out_.addRow({ rows[i].id, depth, rows[i].type, rows[i].label });
		}
		out_.addRow({ "-", "-", "note", "members of streamed cells are missing" });
		if (page.hasMore) {
			out_.setNext(rows[page.end - 1uLL].id);
		}
		return cli::Outcome::eOk;
	}
}
