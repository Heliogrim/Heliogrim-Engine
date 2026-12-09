#pragma once

#include "Guid.hpp"
#include "Optional.hpp"
#include "String.hpp"

namespace hg {
	extern string encodeGuid4228(cref<Guid> guid_);

	extern Guid decodeGuid4228(string_view str_);

	/** Non-throwing, strict counterpart of decodeGuid4228: exactly "pre-c0-c1-post", decimal digits only. */
	[[nodiscard]] extern Opt<Guid> try_decode_guid4228(string_view str_);
}
