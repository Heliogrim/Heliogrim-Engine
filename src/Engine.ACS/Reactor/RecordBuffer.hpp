#pragma once

#include "MessageTable.hpp"
#include "ShardBuffers.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	/**
	 * One per shard, over a ShardWriter<std::byte>.
	 */
	class RecordWriter {
	public:
		explicit RecordWriter(mref<ShardWriter<std::byte>> bytes_) noexcept;

	public:
		/**
		 * Appends header and payload, 8-byte aligned; stamps sender_.source, sender_.key and sender_.counter++.
		 */
		void write(
			ref<Sender> sender_,
			const Target subject_,
			const MessageId message_,
			const std::span<const std::byte> payload_,
			const u16 component_ = 0u
		);

	private:
		ShardWriter<std::byte> _bytes;
	};

	/**
	 * Walks one shard's bytes record by record.
	 */
	void forEachRecord(
		const std::span<std::byte> bytes_,
		const FnRef<void(ref<RecordHeader>, std::span<std::byte> payload_)> fn_
	);
}
