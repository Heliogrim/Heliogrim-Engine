#pragma once

#include "References.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::agent {
	struct ObjectDiagnostic {
		String id;
		engine::diag::Diagnostic diagnostic;
	};

	struct ObjectReport {
		Vector<ObjectDiagnostic> entries;
		/* Set when the asked id is a component: the checks report components under their actor. */
		Optional<String> componentOwner;
	};

	/* The actor id a note of the save check names; empty optional when it names none. */
	[[nodiscard]] Optional<String> actorIdOfNote(const StringView note_);

	/* Runs the checks over all loaded levels and all registered assets. */
	[[nodiscard]] Vector<ObjectDiagnostic> collectDiagnostics(ref<const LoadedContent> content_);

	/* The entries of one object or level; empty optional when nothing loaded has this id. */
	[[nodiscard]] Optional<ObjectReport> collectDiagnosticsOf(ref<const LoadedContent> content_, const StringView id_);

	void writeProblems(
		ref<CommandOutput> out_,
		Vector<ObjectDiagnostic> entries_,
		const StringView after_,
		const u32 limit_
	);

	/* Lists the fixes of the entries; none is applied. */
	void writeFixes(
		ref<CommandOutput> out_,
		ref<const Vector<ObjectDiagnostic>> entries_,
		const StringView after_,
		const u32 limit_
	);
}
