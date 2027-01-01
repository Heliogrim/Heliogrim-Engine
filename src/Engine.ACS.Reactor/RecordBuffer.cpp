module;

module Engine.ACS.Reactor;

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	constexpr auto recordAlign = 8uLL;

	[[nodiscard]] constexpr u64 alignedSize(const u64 payload_) noexcept;
}

RecordWriter::RecordWriter(mref<ShardWriter<std::byte>> bytes_) noexcept :
	_bytes(::hg::move(bytes_)) {}

void RecordWriter::write(
	ref<Sender> sender_,
	const Target subject_,
	const MessageId message_,
	const std::span<const std::byte> payload_,
	const u16 component_
) {
	::hg::assertrt(payload_.size() <= 0xffffuLL);

	auto& buffer = _bytes.buffer();
	const auto offset = buffer.size();
	// Value-initialized: the padding after the payload is zero.
	buffer.resize(offset + alignedSize(payload_.size()));

	// zero-init, so the tail padding is deterministic: `RecordHeader {}` is aggregate init and leaves padding unspecified
	auto header = RecordHeader {};
	std::memset(&header, 0, sizeof(header));
	header.subject = subject_;
	header.source = sender_.source;
	header.key = sender_.key;
	::hg::assertd(sender_.counter != ~0u);
	header.counter = sender_.counter++;
	header.message = message_;
	header.component = component_;
	header.size = static_cast<u16>(payload_.size());
	std::memcpy(buffer.data() + offset, &header, sizeof(header));
	if (not payload_.empty()) {
		std::memcpy(buffer.data() + offset + sizeof(header), payload_.data(), payload_.size());
	}
}

void hg::engine::acs::forEachRecord(
	const std::span<std::byte> bytes_,
	const FnRef<void(ref<RecordHeader>, std::span<std::byte> payload_)> fn_
) {
	auto offset = 0uLL;
	while (offset < bytes_.size()) {
		::hg::assertrt(offset + sizeof(RecordHeader) <= bytes_.size());
		auto& header = *reinterpret_cast<ptr<RecordHeader>>(bytes_.data() + offset);
		const auto next = offset + alignedSize(header.size);
		::hg::assertrt(next <= bytes_.size());

		fn_(header, bytes_.subspan(offset + sizeof(RecordHeader), header.size));
		offset = next;
	}
}

/**/

namespace {
	constexpr u64 alignedSize(const u64 payload_) noexcept {
		return (sizeof(RecordHeader) + payload_ + recordAlign - 1uLL) / recordAlign * recordAlign;
	}
}
