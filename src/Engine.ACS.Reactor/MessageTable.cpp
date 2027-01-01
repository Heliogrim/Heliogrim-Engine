module;

module Engine.ACS.Reactor;

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

u64 MemberKeyHash::operator()(const MemberKey& key_) const noexcept {
	auto hash = 14695981039346656037uLL ^ ((reinterpret_cast<std::uintptr_t>(key_.component.anchor) * 31uLL) +
		reinterpret_cast<std::uintptr_t>(key_.message.anchor));
	for (const auto byte : key_.bytes) {
		hash = (hash ^ static_cast<u64>(byte)) * 1099511628211uLL;
	}
	return hash;
}

ref<const MessageInfo> MessageTable::info(const MessageId id_) const noexcept {
	::hg::assertrt(static_cast<u32>(id_) < _infos.size());
	return _infos[static_cast<u32>(id_)];
}

u32 MessageTable::size() const noexcept {
	return static_cast<u32>(_infos.size());
}

Result<MessageId, MessageError> MessageTable::add(ref<const MemberKey> key_, ref<const MessageInfo> info_) {
	if (_ids.contains(key_)) {
		return Result<MessageId, MessageError>::unexpected(MessageError::eDuplicate);
	}

	if (_infos.size() >= static_cast<u32>(unresolvedMessage)) {
		return Result<MessageId, MessageError>::unexpected(MessageError::eTableFull);
	}

	const auto id = MessageId { static_cast<u16>(_infos.size()) };
	_infos.push_back(info_);
	_ids.emplace(key_, id);
	return id;
}

Opt<MessageId> MessageTable::lookup(ref<const MemberKey> key_) const noexcept {
	const auto it = _ids.find(key_);
	if (it == _ids.end()) {
		return None;
	}

	return SomeVal<MessageId>(it->second);
}
