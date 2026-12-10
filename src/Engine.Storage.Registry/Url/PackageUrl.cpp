#include "PackageUrl.hpp"

#include <Engine.Common/String/Utf8String.hpp>

import Engine.Common;

using namespace hg::engine::storage;
using namespace hg;

Opt<Utf8String> PackageUrl::encode() const {
	return fromByteString(std::format(R"({}://{})", static_cast<StringView>(PackageScheme), encodeGuid4228(static_cast<Guid>(_guid))));
}
