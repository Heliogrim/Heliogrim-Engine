#include <Engine.Common/GuidFormat.hpp>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "ReadCommands.hpp"
#include "References.hpp"
#include "TypeNames.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Engine.ACS;
import Engine.Assets.Type;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	struct RefsToArgs {
		Utf8String id;
		u32 limit = 50u;
		Optional<Utf8String> after;
		cli::Format format = cli::Format::eText;
	};

	constexpr auto refsToCommand = cli::command<RefsToArgs>(
		"refs-to",
		"Shows what refers to an asset. Only loaded content is covered.",
		cli::positional<&RefsToArgs::id>("id", "Id of the asset."),
		cli::option<&RefsToArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&RefsToArgs::after>("after", "Cursor of the previous page."),
		cli::option<&RefsToArgs::format>("format", "Output format.", cli::formats)
	);

	Result<cli::Outcome, diag::Diagnostic> runRefsTo(ref<const RefsToArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerRefsToCommand(ref<CommandRegistry> registry_) {
	registry_.add<refsToCommand, &runRefsTo>(PermissionLevel::eRead);
}

/**/

namespace {
	Result<cli::Outcome, diag::Diagnostic> runRefsTo(ref<const RefsToArgs> args_, ref<CommandOutput> out_) {

		const auto guid = try_decode_guid4228(toByteString(args_.id));
		if (not guid.has_value()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "refs-to takes an id in guid form");
		}

		const auto content = readLoadedContent();
		if (not content.has_value()) {
			return Unexpected<diag::Diagnostic> { content.error() };
		}

		// A level asset repeats the components of its level, so both show up as referrers.
		auto references = Vector<Reference> {};
		auto unknownTypes = Vector<String> {};
		for (const auto& asset : content->assets) {
			if (not referencesOfAsset(asset.get(), content->scene, references)) {
				unknownTypes.push_back(typeName(asset->getTypeId()));
			}
		}
		for (const auto actor : actorsOf(content->scene)) {
			for (const auto component : actor->getComponents()) {
				if (not referencesOfComponent(component, references)) {
					unknownTypes.push_back(typeName(component->getTypeId()));
				}
			}
		}

		const auto id = encodeGuid4228(*guid);
		std::erase_if(references, [&id](ref<const Reference> entry_) { return entry_.to != id; });

		std::ranges::sort(unknownTypes);
		const auto repeated = std::ranges::unique(unknownTypes);
		unknownTypes.erase(repeated.begin(), repeated.end());

		auto notes = Vector<String> {};
		notes.push_back("only loaded content is covered");
		for (const auto& type : unknownTypes) {
			notes.push_back(std::format("no traversal for type {}", type));
		}

		const auto after = args_.after.has_value() ? toByteString(*args_.after) : String {};
		writeReferences(out_, std::move(references), notes, after, args_.limit);
		return cli::Outcome::eOk;
	}
}
