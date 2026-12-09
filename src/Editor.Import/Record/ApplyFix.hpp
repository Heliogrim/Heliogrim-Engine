#pragma once

#include "ImportRecord.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
#endif

namespace hg::editor::import {
	/**
	 * Applies the record edits of a fix: all or none.
	 * Supports `overrides/<part key>/<name>`; a value that parses as a guid is stored as `AssetGuid`, else as string.
	 * A fix without record edits (text edits only) is not applicable here.
	 */
	[[nodiscard]] Result<void, engine::diag::Diagnostic> applyFix(ref<ImportRecord> record_, ref<const engine::diag::Fix> fix_);
}
