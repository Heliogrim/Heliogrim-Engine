#include "FileUrl.hpp"

#include <Engine.Common/String/Utf8String.hpp>

import Engine.Common;

using namespace hg::engine::storage;
using namespace hg;

Opt<Utf8String> FileUrl::encode() const {
	auto path = _path.toUtf8();
	auto head = fromByteString(std::format(R"({}://)", _scheme));
	if (not path.has_value() || not head.has_value()) {
		return None;
	}

	head->append(*path);
	return head;
}
