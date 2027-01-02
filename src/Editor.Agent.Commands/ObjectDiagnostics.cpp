#include <Engine.Common/GuidFormat.hpp>

/**/

#include "ObjectDiagnostics.hpp"

#include "Paging.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Database;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Level;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	void checkLevel(ref<const core::Level> level_, ref<Vector<ObjectDiagnostic>> out_);

	void checkAsset(const nmpt<assets::Asset> asset_, ref<Vector<ObjectDiagnostic>> out_);

	/* A level actor is checked with its level only, so a single actor without one is reported as such. */
	void checkDetached(ref<const SceneScope> scene_, ref<Vector<ObjectDiagnostic>> out_);

	[[nodiscard]] ObjectDiagnostic rebuilt(
		ref<const String> id_,
		ref<const diag::Diagnostic> refusal_,
		mref<String> message_
	);

	[[nodiscard]] String effectText(ref<const diag::Fix> fix_);
}

Vector<ObjectDiagnostic> hg::editor::agent::collectDiagnostics(ref<const LoadedContent> content_) {

	auto entries = Vector<ObjectDiagnostic> {};
	for (const auto level : content_.scene.levels) {
		checkLevel(*level, entries);
	}
	checkDetached(content_.scene, entries);
	for (const auto& asset : content_.assets) {
		checkAsset(asset, entries);
	}
	return entries;
}

Optional<ObjectReport> hg::editor::agent::collectDiagnosticsOf(
	ref<const LoadedContent> content_,
	const StringView id_
) {

	auto report = ObjectReport {};
	auto found = false;

	const auto guid = try_decode_guid4228(id_);
	if (const auto assetModule = Assets::get(); guid.has_value() && assetModule.has_value()) {
		const auto asset = assetModule->getRegistry()->findAssetByGuid(AssetGuid { *guid });
		if (asset.has_value()) {
			checkAsset(asset->get(), report.entries);
			found = true;
		}
	}

	for (const auto level : content_.scene.levels) {
		if (encodeGuid4228(level->guid()) == id_ || encodeGuid4228(level->assetGuid()) == id_) {
			checkLevel(*level, report.entries);
			found = true;
		}
	}

	if (found) {
		return report;
	}

	auto objectId = String { id_ };
	for (const auto actor : actorsOf(content_.scene)) {
		if (encodeGuid4228(actor->guid()) == id_) {
			found = true;
		}
		for (const auto component : actor->getComponents()) {
			if (encodeGuid4228(component->guid()) == id_) {
				objectId = encodeGuid4228(actor->guid());
				report.componentOwner = objectId;
				found = true;
			}
		}
	}

	if (not found) {
		return None;
	}

	for (const auto level : content_.scene.levels) {
		checkLevel(*level, report.entries);
	}
	checkDetached(content_.scene, report.entries);
	std::erase_if(report.entries, [&objectId](ref<const ObjectDiagnostic> entry_) { return entry_.id != objectId; });
	return report;
}

void hg::editor::agent::writeProblems(
	ref<CommandOutput> out_,
	Vector<ObjectDiagnostic> entries_,
	const StringView after_,
	const u32 limit_
) {

	std::ranges::sort(entries_, {}, [](ref<const ObjectDiagnostic> entry_) {
		return std::tie(entry_.id, entry_.diagnostic.message());
	});

	// One object can carry several diagnostics, so the cursor numbers them.
	auto keys = Vector<String> {};
	for (auto i = 0uLL, nth = 0uLL; i < entries_.size(); ++i) {
		nth = (i > 0uLL && entries_[i - 1uLL].id == entries_[i].id) ? nth + 1uLL : 0uLL;
		keys.push_back(std::format("{}#{:06}", entries_[i].id, nth));
	}
	const auto page = pageAfter(keys, after_, limit_);

	out_.setColumns({ "id", "code", "severity", "message" });
	for (auto i = page.begin; i < page.end; ++i) {
		const auto& diagnostic = entries_[i].diagnostic;
		const auto code = diagnostic.code();
		out_.addRow({
			entries_[i].id,
			code != nullptr ? diag::formatCode(code->code) : String { "-" },
			diag::severityName(diagnostic.severity()),
			diagnostic.message()
		});
	}
	if (page.hasMore) {
		out_.setNext(keys[page.end - 1uLL]);
	}
}

void hg::editor::agent::writeFixes(
	ref<CommandOutput> out_,
	ref<const Vector<ObjectDiagnostic>> entries_,
	const StringView after_,
	const u32 limit_
) {

	auto sorted = entries_;
	std::ranges::stable_sort(sorted, {}, &ObjectDiagnostic::id);

	struct Row {
		String key;
		String id;
		String label;
		String effect;
	};

	auto rows = Vector<Row> {};
	auto keys = Vector<String> {};
	auto nth = 0uLL;
	for (auto i = 0uLL; i < sorted.size(); ++i) {
		if (i > 0uLL && sorted[i - 1uLL].id != sorted[i].id) {
			nth = 0uLL;
		}
		for (const auto& fix : sorted[i].diagnostic.fixes()) {
			keys.push_back(std::format("{}#{:06}", sorted[i].id, nth++));
			rows.push_back({ keys.back(), sorted[i].id, fix.title, effectText(fix) });
		}
	}
	const auto page = pageAfter(keys, after_, limit_);

	out_.setColumns({ "id", "fix", "effect" });
	for (auto i = page.begin; i < page.end; ++i) {
		out_.addRow({ rows[i].id, rows[i].label, rows[i].effect });
	}
	out_.addRow({ "-", "note", "only import diagnostics carry fixes today" });
	if (page.hasMore) {
		out_.setNext(rows[page.end - 1uLL].key);
	}
}

Optional<String> hg::editor::agent::actorIdOfNote(const StringView note_) {

	constexpr auto actorMark = StringView { " / actor " };
	const auto mark = note_.find(actorMark);
	if (mark == StringView::npos) {
		return None;
	}

	const auto rest = note_.substr(mark + actorMark.size());
	const auto id = rest.substr(0uLL, rest.find_first_not_of("0123456789-"));
	if (not try_decode_guid4228(id).has_value()) {
		return None;
	}

	return String { id };
}

/**/

namespace {
	void checkLevel(ref<const core::Level> level_, ref<Vector<ObjectDiagnostic>> out_) {

		const auto result = core::checkSaveAllowed(level_);
		if (result.has_value()) {
			return;
		}

		// shortcut: the check has no per object result, so the actor is read from the note text.
		const auto levelId = encodeGuid4228(level_.guid());
		for (const auto& refusal : result.error()) {
			for (const auto& note : refusal.notes()) {
				const auto id = actorIdOfNote(StringView { note }).value_or(levelId);
				out_.push_back(rebuilt(id, refusal, String { note }));
			}
		}
	}

	void checkAsset(const nmpt<assets::Asset> asset_, ref<Vector<ObjectDiagnostic>> out_) {

		const nmpt<const assets::Asset> assets[] { asset_.get() };
		const auto result = assets::checkStoreAllowed(assets);
		if (result.has_value()) {
			return;
		}

		for (const auto& refusal : result.error()) {
			auto message = refusal.message();
			for (const auto& note : refusal.notes()) {
				message += "; ";
				message += note;
			}

			out_.push_back(rebuilt(encodeGuid4228(asset_->getAssetGuid()), refusal, std::move(message)));
		}
	}

	void checkDetached(ref<const SceneScope> scene_, ref<Vector<ObjectDiagnostic>> out_) {

		if (scene_.single == nullptr || not scene_.levels.empty()) {
			return;
		}

		out_.push_back({
			encodeGuid4228(scene_.single->guid()),
			diag::DiagnosticBuilder {
				diag::Severity::eWarning,
				codes::agt("not-run"),
				"the actor is in no level, so it was not checked"
			}
		});
	}

	ObjectDiagnostic rebuilt(ref<const String> id_, ref<const diag::Diagnostic> refusal_, mref<String> message_) {

		auto builder = diag::DiagnosticBuilder { refusal_.severity(), *refusal_.code(), std::move(message_) };
		for (const auto& fix : refusal_.fixes()) {
			std::move(builder).fix(fix);
		}
		return { id_, std::move(builder) };
	}

	String effectText(ref<const diag::Fix> fix_) {

		// Values are left out: they are project content that may be secret.
		auto text = std::format("{} text edits, {} record edits", fix_.edits.size(), fix_.recordEdits.size());
		for (const auto& edit : fix_.recordEdits) {
			text += " at ";
			text += edit.at.url;
			text += "#";
			text += edit.at.recordPath;
		}
		if (fix_.applicability == diag::Applicability::eMaybeIncorrect) {
			text += ", may be incorrect";

		} else if (fix_.applicability == diag::Applicability::eHasPlaceholders) {
			text += ", has placeholders";
		}
		return text;
	}
}
