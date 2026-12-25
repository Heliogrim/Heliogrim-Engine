module Engine.Cell.Package;

import Engine.Common;
import Engine.Diagnostics;
import Engine.IO.Dispatcher;
import std;

using namespace ::hg::engine::cell;
using namespace ::hg::engine;
using namespace ::hg;

PackageCellBackend::PackageCellBackend(
	ref<io::IoSystem> io_,
	const CellManifestGuid guid_,
	ref<const std::filesystem::path> root_,
	const u32 cellBytesInFlight_,
	const FnRef<AssetReadiness(AssetGuid)> readiness_,
	ref<diag::DiagnosticSink> sink_
) :
	_guid(guid_),
	_root(root_),
	_cellBytesInFlight(cellBytesInFlight_),
	_readiness(readiness_),
	_sink(sink_),
	_cio(io_, cellBytesInFlight_) {}

bool PackageCellBackend::beginLoad(const CellKey key_, const ResidentSlot slot_, ref<const ManifestRow> row_, ref<const math::vec3> focus_) {
	// Counted per request, so a package above the budget still starts when nothing else is in flight.
	const auto request = std::min(row_.packageBytes, cellIoRequestMaxBytes);
	if (not _cio.idle(slot_) || (_bytesInFlight != 0uLL && _bytesInFlight + request > _cellBytesInFlight)) {
		return false;
	}

	_bytesInFlight += request;
	// The locator comes from disk; it must stay a relative path inside the cell set root.
	const auto locator = std::filesystem::path { row_.locator }.lexically_normal();
	const auto confined = not locator.empty() && locator.is_relative() && not locator.has_root_name() && not locator.has_root_directory() &&
		std::ranges::none_of(locator, [](const auto& part_) { return part_ == ".."; });
	_loading.insert_or_assign(static_cast<u32>(slot_), Loading { .requestBytes = request, .failed = not confined, .assets = {} });
	if (not confined) {
		_sink.emit(diag::Diagnostic::note(codes::wld("cell-load-failed"), "cell locator '" + row_.locator + "' leaves the cell set root"));
		return true;
	}

	_cio.submitIndex(slot_, _root / locator, headerArchiveGuid(_guid, key_), focus_);
	return true;
}

void PackageCellBackend::cancelLoad(const ResidentSlot slot_) {
	_cio.cancel(slot_);
	if (const auto it = _loading.find(static_cast<u32>(slot_)); it != _loading.end()) {
		_bytesInFlight -= it->second.requestBytes;
		_loading.erase(it);
	}
}

void PackageCellBackend::drainCompleted(const FnRef<void(ResidentSlot, bool, u64)> fn_) {
	_cio.drain([&](ResidentSlot slot_, mref<Result<DecodedArchive, diag::Diagnostics>> result_) {
		const auto it = _loading.find(static_cast<u32>(slot_));
		if (it == _loading.end()) {
			return;
		}

		auto& cell = it->second;
		if (not result_.has_value()) {
			if (not cell.failed) {
				// Stop the remaining group reads; the cell reports once the slot is idle.
				_cio.cancel(slot_);
			}
			cell.failed = true;
			for (auto& item : result_.error()) {
				// The streamer emits the cell-load-failed error itself; keep the io reason as a note.
				_sink.emit(
					item.code()->key == "cell-load-failed" ?
					diag::Diagnostic::note(*item.code(), String { item.message() }) :
					::hg::move(item)
				);
			}
			return;
		}

		auto& decoded = result_.value();
		cell.bytes += decoded.size;
		if (const auto* header = std::get_if<CellHeader>(&decoded.content)) {
			cell.headerSeen = true;
			cell.groupsLeft = static_cast<u32>(header->groups.size());
			for (const auto* refs : { &header->assets.render, &header->assets.physics, &header->assets.navigation, &header->assets.other }) {
				cell.assets.insert(cell.assets.end(), refs->begin(), refs->end());
			}
		} else if (cell.groupsLeft != 0u) {
			// shortcut: decoded group bytes are dropped and only counted, keep them once activateNextGroup instantiates groups.
			--cell.groupsLeft;
		}
	});

	auto done = Vector<std::pair<ResidentSlot, bool>> {};
	for (auto& [slot, cell] : _loading) {
		if (not cell.failed && cell.headerSeen && cell.groupsLeft == 0u) {
			for (auto it = cell.assets.begin(); it != cell.assets.end();) {
				const auto readiness = _readiness(*it);
				if (readiness == AssetReadiness::eFailed) {
					_sink.emit(
						diag::Diagnostic::error(codes::wld("cell-asset-unresolved"), "asset " + encodeGuid4228(*it) + " could not be opened")
					);
					cell.failed = true;
					break;
				}
				it = readiness == AssetReadiness::eReady ? cell.assets.erase(it) : std::next(it);
			}
			if (not cell.failed && cell.assets.empty()) {
				done.emplace_back(ResidentSlot { slot }, true);
				continue;
			}
		}
		// A failed cell reports once its reads stopped, so the slot can be reused right away.
		if (cell.failed && _cio.idle(ResidentSlot { slot })) {
			done.emplace_back(ResidentSlot { slot }, false);
		}
	}

	for (const auto& [slot, ok] : done) {
		const auto it = _loading.find(static_cast<u32>(slot));
		const auto bytes = ok ? it->second.bytes : 0uLL;
		_bytesInFlight -= it->second.requestBytes;
		_loading.erase(it);
		fn_(slot, ok, bytes);
	}
}

void PackageCellBackend::drainReadsDone(const FnRef<void(ResidentSlot)> fn_) {
	for (auto& [slot, cell] : _loading) {
		if (not cell.failed && not cell.readsReported && cell.headerSeen && cell.groupsLeft == 0u) {
			cell.readsReported = true;
			_bytesInFlight -= cell.requestBytes;
			cell.requestBytes = 0uLL;
			fn_(ResidentSlot { slot });
		}
	}
}

GroupOutcome PackageCellBackend::activateNextGroup(const ResidentSlot, ref<const math::WorldPosition>) {
	// shortcut: no group instantiation yet, the streamer sees an empty cell; wire with the activation task.
	return GroupOutcome::eNone;
}

bool PackageCellBackend::destroyNextMembers(const ResidentSlot, const u32) {
	// shortcut: nothing was instantiated, so nothing to destroy; wire with the activation task.
	return true;
}

bool PackageCellBackend::release(const ResidentSlot slot_) {
	return _cio.idle(slot_);
}

ref<const CellIo> PackageCellBackend::io() const noexcept {
	return _cio;
}
