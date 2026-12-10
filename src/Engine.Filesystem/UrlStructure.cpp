#include "Url.hpp"

#include <Engine.Common/String/Utf8String.hpp>

import Engine.Serialization;

using namespace hg::engine::serialization;
using namespace hg::engine::fs;
using namespace hg;

template <>
void access::Structure<Url>::serialize(const Url& self_, mref<StructScopedSlot> record_) {
	record_.insertSlot<string>("scheme") << self_._scheme;
	const auto path = self_._path.toUtf8();
	if (not path.has_value()) {
		::hg::panic("Failed to serialize url path: not representable as UTF-8.");
	}

	record_.insertSlot<string>("path") << toByteString(*path);
}

template <>
void access::Structure<Url>::hydrate(cref<StructScopedSlot> record_, Url& target_) {
	record_.getSlot<string>("scheme") >> target_._scheme;

	string tmp {};
	record_.getSlot<string>("path") >> tmp;
	const auto text = fromByteString(tmp);
	const auto path = text.has_value() ? fs::Path::fromUtf8(*text) : None;
	if (not path.has_value()) {
		// The archive data is untrusted; report it instead of aborting.
		record_.slot()->fail(
			ReadError::Kind::eInvalidValue,
			record_.slot()->getState().offset,
			0LL,
			"url path is not valid UTF-8"
		);
		return;
	}

	target_.setPath(Path { *path });
}
