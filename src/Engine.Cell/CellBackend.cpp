module Engine.Cell;

using namespace hg::engine::cell;
using namespace hg;

bool NullCellBackend::beginLoad(const CellKey, const ResidentSlot, ref<const ManifestRow>, ref<const math::vec3>) {
	return false;
}

void NullCellBackend::cancelLoad(const ResidentSlot) {}

void NullCellBackend::drainCompleted(const FnRef<void(ResidentSlot, bool, u64)>) {}

void NullCellBackend::drainReadsDone(const FnRef<void(ResidentSlot)>) {}

GroupOutcome NullCellBackend::activateNextGroup(const ResidentSlot, ref<const math::WorldPosition>) {
	return GroupOutcome::eNone;
}

bool NullCellBackend::destroyNextMembers(const ResidentSlot, const u32) {
	return true;
}

bool NullCellBackend::release(const ResidentSlot) {
	return true;
}
