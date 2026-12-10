#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import Engine.Storage.Action;
import Engine.IO.Dispatcher;
import Engine.Reflect.Utils;
#endif

namespace hg::engine::storage {
	/**
	 * Storage guard and request errors, converted to `STO` diagnostics at the reporting site.
	 * The message is a fixed phrase per code; a non-empty `what()` becomes a note.
	 */
	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const AccessError> error_, mref<diag::Location> at_);

	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const std::system_error> error_, mref<diag::Location> at_);

	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const std::runtime_error> error_, mref<diag::Location> at_);

	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const io::CommitError> error_, mref<diag::Location> at_);

	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const std::invalid_argument> error_, mref<diag::Location> at_);

	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const std::out_of_range> error_, mref<diag::Location> at_);

	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const IllegalArgumentError> error_, mref<diag::Location> at_);

	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const IllegalTypeError> error_, mref<diag::Location> at_);

	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const std::bad_alloc> error_, mref<diag::Location> at_);

	template <typename... Types_>
	[[nodiscard]] diag::Diagnostic toDiagnostic(ref<const Variant<Types_...>> error_, mref<diag::Location> at_) {
		return std::visit(
			[&](const auto& alt_) { return toDiagnostic(alt_, ::hg::move(at_)); },
			error_
		);
	}
}
