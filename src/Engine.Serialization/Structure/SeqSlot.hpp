#pragma once

#include "StructureSlot.hpp"

namespace hg::engine::serialization {
	class SeqSlot final :
		public StructureSlotBase {
	public:
		using this_type = SeqSlot;

	public:
		explicit SeqSlot(cref<StructureSlotState> state_) noexcept;

		explicit SeqSlot(mref<StructureSlotState> state_) noexcept;

	public:
		[[nodiscard]] StructureSlotType getSlotType() const noexcept override;

		[[nodiscard]] bool validateType() const noexcept override;

	private:
		// Last record found by getRecord, so a walk in order does not restart at record 0; no offset if negative.
		u64 _lastIndex = 0uLL;
		s64 _lastOffset = -1LL;

	public:
		void feedback(const non_owning_rptr<const StructureSlotBase> other_) override;

	public:
		[[nodiscard]] sptr<RecordSlot> addRecord();

		[[nodiscard]] sptr<RecordSlot> getRecord(const u64 index_);

		[[nodiscard]] s64 getRecordCount();
	};
}
