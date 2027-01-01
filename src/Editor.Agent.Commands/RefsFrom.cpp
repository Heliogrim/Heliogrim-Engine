#include <Engine.Common/GuidFormat.hpp>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "ReadCommands.hpp"
#include "References.hpp"
#include "TypeNames.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Database;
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
	struct RefsFromArgs {
		Utf8String id;
		u32 limit = 50u;
		Optional<Utf8String> after;
		cli::Format format = cli::Format::eText;
	};

	constexpr auto refsFromCommand = cli::command<RefsFromArgs>(
		"refs-from",
		"Shows what an asset or component refers to.",
		cli::positional<&RefsFromArgs::id>("id", "Id of the asset or component."),
		cli::option<&RefsFromArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&RefsFromArgs::after>("after", "Cursor of the previous page."),
		cli::option<&RefsFromArgs::format>("format", "Output format.", cli::formats)
	);

	Result<cli::Outcome, diag::Diagnostic> runRefsFrom(ref<const RefsFromArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerRefsFromCommand(ref<CommandRegistry> registry_) {
	registry_.add<refsFromCommand, &runRefsFrom>(PermissionLevel::eRead);
}

/**/

namespace {
	Result<cli::Outcome, diag::Diagnostic> runRefsFrom(ref<const RefsFromArgs> args_, ref<CommandOutput> out_) {

		const auto guid = try_decode_guid4228(toByteString(args_.id));
		if (not guid.has_value()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "refs-from takes an id in guid form");
		}

		const auto content = readLoadedContent();
		if (not content.has_value()) {
			return Unexpected<diag::Diagnostic> { content.error() };
		}

		const auto id = encodeGuid4228(*guid);
		auto references = Vector<Reference> {};
		auto type = Optional<String> {};
		auto known = false;

		for (const auto actor : actorsOf(content->scene)) {
			for (const auto component : actor->getComponents()) {
				if (not type.has_value() && encodeGuid4228(component->guid()) == id) {
					type = typeName(component->getTypeId());
					known = referencesOfComponent(component, references);
				}
			}
		}

		if (const auto assetModule = Assets::get(); not type.has_value() && assetModule.has_value()) {
			const auto asset = assetModule->getRegistry()->findAssetByGuid(AssetGuid { *guid });
			if (asset.has_value()) {
				type = typeName(asset->get()->getTypeId());
				known = referencesOfAsset(asset->get(), content->scene, references);
			}
		}

		if (not type.has_value()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "no component or asset has this id");
		}

		auto notes = Vector<String> {};
		if (not known) {
			notes.push_back(std::format("no traversal for type {}", *type));
		}
		if (*type == "LevelAsset") {
			notes.push_back("a level that is not loaded shows no references");
		}

		const auto after = args_.after.has_value() ? toByteString(*args_.after) : String {};
		writeReferences(out_, std::move(references), notes, after, args_.limit);
		return cli::Outcome::eOk;
	}
}
