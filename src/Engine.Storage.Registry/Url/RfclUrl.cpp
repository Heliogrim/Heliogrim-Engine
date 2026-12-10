#include "RfclUrl.hpp"

#include <Engine.Common/String/Utf8String.hpp>

import std;

using namespace hg::engine::storage;
using namespace hg;

Opt<Utf8String> RfclUrl::encode() const {
	return fromByteString(std::format(R"({}:{})", _scheme, _schemeSpecificData));
}
