module Engine.Cell;

using namespace hg::engine::cell;
using namespace hg;

CellBackend::~CellBackend() noexcept {
	/* The derived backend is already gone: the streamer must not call into it. */
	while (not _streamers.empty()) {
		_streamers.back()->backendDestroyed();
	}
}

void CellBackend::attach(ref<CellStreamer> streamer_) {
	_streamers.push_back(std::addressof(streamer_));
}

void CellBackend::detach(ref<CellStreamer> streamer_) noexcept {
	std::erase(_streamers, std::addressof(streamer_));
}

u32 CellBackend::attached() const noexcept {
	return static_cast<u32>(_streamers.size());
}

bool NullCellBackend::beginLoad(const CellKey, const ResidentSlot, ref<const ManifestRow>, ref<const math::vec3>) {
	return false;
}

void NullCellBackend::cancelLoad(const ResidentSlot) {}

void NullCellBackend::drainCompleted(const FnRef<void(ResidentSlot, bool, u64)>) {}

u64 NullCellBackend::bytesInFlight() const noexcept {
	return 0uLL;
}

GroupOutcome NullCellBackend::activateNextGroup(const ResidentSlot, ref<const math::WorldPosition>) {
	return GroupOutcome::eNone;
}

bool NullCellBackend::destroyNextMembers(const ResidentSlot, const u32) {
	return true;
}

bool NullCellBackend::release(const ResidentSlot) {
	return true;
}
