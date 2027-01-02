#include <Engine.Common/GuidFormat.hpp>

/**/

#include "ReadCommands.hpp"
#include "TypeNames.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Editor.UI.Main;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::editor::ui;
using namespace hg::engine;
using namespace hg;

namespace {
	struct SelectionArgs {
		cli::Format format = cli::Format::eText;
	};

	constexpr auto selectionCommand = cli::command<SelectionArgs>(
		"selection",
		"Shows the selected actor or component.",
		cli::option<&SelectionArgs::format>("format", "Output format.", cli::formats)
	);

	Result<cli::Outcome, diag::Diagnostic> runSelection(ref<const SelectionArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerSelectionCommand(ref<CommandRegistry> registry_) {
	registry_.add<selectionCommand, &runSelection>(PermissionLevel::eRead);
}

/**/

namespace {
	Result<cli::Outcome, diag::Diagnostic> runSelection(ref<const SelectionArgs>, ref<CommandOutput> out_) {

		const auto ui = editor::EditorUI::getEditorUI();
		if (not ui.has_value()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "the editor has no UI model");
		}

		/* read the way the properties panel does */
		const auto target = service::PropertyTarget { ui->getEditorModel().scene.selected.source() };

		out_.setColumns({ "id", "type", "label" });
		if (const auto component = target.resolve<HierarchyComponent>(); component != nullptr) {
			const auto id = encodeGuid4228(component->guid());
			const auto type = typeName(component->getTypeId());
			out_.addRow({ id, type, component->label().text });

		} else if (const auto actor = target.resolve<Actor>(); actor != nullptr) {
			const auto id = encodeGuid4228(actor->guid());
			out_.addRow({ id, "Actor", actor->label().text });
		}
		out_.addRow({ "-", "note", "one object, no multi-selection" });
		return cli::Outcome::eOk;
	}
}
