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
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	struct FindArgs {
		Optional<Utf8String> type;
		Optional<Utf8String> name;
		Optional<Utf8String> path;
		Optional<Utf8String> label;
		Optional<Utf8String> component;
		u32 limit = 50u;
		Optional<Utf8String> after;
		cli::Format format = cli::Format::eText;
	};

	struct Match {
		String id;
		String type;
		String name;
	};

	constexpr auto findCommand = cli::command<FindArgs>(
		"find",
		"Finds assets (--type, --name, --path) or actors of loaded levels (--label, --component).",
		cli::option<&FindArgs::type>("type", "Asset type name."),
		cli::option<&FindArgs::name>("name", "Part of the asset name."),
		cli::option<&FindArgs::path>("path", "Start of the asset path."),
		cli::option<&FindArgs::label>("label", "Part of the actor label."),
		cli::option<&FindArgs::component>("component", "Component type of the actor."),
		cli::option<&FindArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&FindArgs::after>("after", "Cursor of the previous page."),
		cli::option<&FindArgs::format>("format", "Output format.", cli::formats)
	);

	[[nodiscard]] String textOr(ref<const Optional<Utf8String>> value_);

	[[nodiscard]] Vector<Match> findAssets(ref<const FindArgs> args_, ref<assets::IAssetRegistry> registry_);

	[[nodiscard]] Vector<Match> findActors(ref<const FindArgs> args_, ref<const SceneScope> scope_);

	Result<cli::Outcome, diag::Diagnostic> runFind(ref<const FindArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerFindCommand(ref<CommandRegistry> registry_) {
	registry_.add<findCommand, &runFind>(PermissionLevel::eRead);
}

/**/

namespace {
	String textOr(ref<const Optional<Utf8String>> value_) {
		return value_.has_value() ? toByteString(*value_) : String {};
	}

	Vector<Match> findAssets(ref<const FindArgs> args_, ref<assets::IAssetRegistry> registry_) {

		auto found = Vector<nmpt<assets::Asset>> {};
		registry_.findAssetsByPath(assets::AssetPath {}, { .recursive = true }, found);

		const auto type = textOr(args_.type);
		const auto name = textOr(args_.name);
		const auto path = textOr(args_.path);

		auto matches = Vector<Match> {};
		for (const auto& asset : found) {
			const auto assetType = typeName(asset->getTypeId());
			const auto bytes = asset->getAssetVfsUrl().getAssetPath().asByteSpan();
			const auto assetPath = StringView { bytes.data(), bytes.size() };

			if ((not type.empty() && assetType != type) ||
				not StringView { asset->getAssetName() }.contains(name) ||
				not assetPath.starts_with(path)) {
				continue;
			}

			matches.push_back({
				encodeGuid4228(asset->getAssetGuid()),
				assetType,
				std::format("{}/{}", assetPath, asset->getAssetName())
			});
		}
		return matches;
	}

	Vector<Match> findActors(ref<const FindArgs> args_, ref<const SceneScope> scope_) {

		const auto label = textOr(args_.label);
		const auto component = textOr(args_.component);

		auto matches = Vector<Match> {};
		for (const auto actor : actorsOf(scope_)) {
			if (not StringView { actor->label().text }.contains(label)) {
				continue;
			}

			if (not component.empty() && std::ranges::none_of(
				actor->getComponents(),
				[&component](const auto& entry_) { return typeName(entry_->getTypeId()) == component; }
			)) {
				continue;
			}

			matches.push_back({ encodeGuid4228(actor->guid()), "Actor", String { actor->label().text } });
		}
		return matches;
	}

	Result<cli::Outcome, diag::Diagnostic> runFind(ref<const FindArgs> args_, ref<CommandOutput> out_) {

		const auto byAsset = args_.type.has_value() || args_.name.has_value() || args_.path.has_value();
		const auto byActor = args_.label.has_value() || args_.component.has_value();
		if (byAsset == byActor) {
			return diag::Diagnostic::error(
				codes::agt("not-run"),
				"find needs either asset filters (--type, --name, --path) or actor filters (--label, --component)"
			);
		}

		auto matches = Vector<Match> {};
		if (byAsset) {
			const auto assetModule = Assets::get();
			if (not assetModule.has_value()) {
				return diag::Diagnostic::error(codes::agt("not-run"), "the editor has no asset registry");
			}

			matches = findAssets(args_, *assetModule->getRegistry());

		} else {
			const auto scope = readScene();
			if (not scope.has_value()) {
				return diag::Diagnostic::error(codes::agt("not-run"), "the editor has no scene to read");
			}

			matches = findActors(args_, *scope);
		}

		std::ranges::sort(matches, {}, &Match::id);
		auto ids = Vector<String> {};
		TransformTo(matches, std::back_inserter(ids), [](ref<const Match> match_) { return match_.id; });
		const auto page = pageAfter(ids, textOr(args_.after), args_.limit);

		out_.setColumns({ "id", "type", "name" });
		for (auto i = page.begin; i < page.end; ++i) {
			out_.addRow({ matches[i].id, matches[i].type, matches[i].name });
		}
		if (byActor) {
			out_.addRow({ "-", "note", "actors of levels that are not loaded are not found" });
		}
		if (page.hasMore) {
			out_.setNext(matches[page.end - 1uLL].id);
		}
		return cli::Outcome::eOk;
	}
}
