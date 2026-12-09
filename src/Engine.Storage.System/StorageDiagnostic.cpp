#include "StorageDiagnostic.hpp"

#include <Engine.Storage.Package/PackageError.hpp>
#include <Engine.Storage.Package/Diagnostic/Codes.hpp>

import Engine.Reflect.Utils;
import Engine.Serialization;
import Engine.Storage.Action;
import std;

using namespace hg;
using namespace hg::engine;

namespace {
	diag::Diagnostic build(
		ref<const diag::DiagnosticCodeInfo> code_,
		String message_,
		mref<diag::Location> at_,
		const StringView what_
	) {
		auto builder = diag::Diagnostic::error(code_, ::hg::move(message_)).at(::hg::move(at_));
		if (not what_.empty()) {
			return ::hg::move(builder).note(String { what_ });
		}

		return ::hg::move(builder);
	}
}

namespace hg::engine::storage {
	diag::Diagnostic toDiagnostic(ref<const AccessError> error_, mref<diag::Location> at_) {
		return build(package::codes::sto("storage-access-denied"), "storage access denied", ::hg::move(at_), error_.what());
	}

	diag::Diagnostic toDiagnostic(ref<const std::system_error> error_, mref<diag::Location> at_) {
		return build(package::codes::sto("storage-io-failed"), "storage operation failed", ::hg::move(at_), error_.what());
	}

	diag::Diagnostic toDiagnostic(ref<const std::runtime_error> error_, mref<diag::Location> at_) {
		return build(package::codes::sto("storage-io-failed"), "storage operation failed", ::hg::move(at_), error_.what());
	}

	diag::Diagnostic toDiagnostic(ref<const io::CommitError> error_, mref<diag::Location> at_) {
		using Kind = io::CommitError::Kind;

		if (error_.kind == Kind::eRefused) {
			// a deliberate refusal, reported as `package::toDiagnostic(CommitError)` does
			return diag::Diagnostic::error(
				serialization::codes::ser("save-refused"),
				std::format("package commit refused for `{}`", error_.path)
			).at(::hg::move(at_));
		}

		if (error_.kind == Kind::eLocked || error_.kind == Kind::eAccessDenied) {
			return build(
				package::codes::sto("storage-access-denied"),
				"storage access denied",
				::hg::move(at_),
				package::describe(error_)
			);
		}

		return build(
			package::codes::sto("storage-io-failed"),
			"storage operation failed",
			::hg::move(at_),
			package::describe(error_)
		);
	}

	diag::Diagnostic toDiagnostic(ref<const std::invalid_argument> error_, mref<diag::Location> at_) {
		return build(package::codes::sto("storage-request-invalid"), "invalid storage request", ::hg::move(at_), error_.what());
	}

	diag::Diagnostic toDiagnostic(ref<const std::out_of_range> error_, mref<diag::Location> at_) {
		return build(package::codes::sto("storage-request-invalid"), "invalid storage request", ::hg::move(at_), error_.what());
	}

	diag::Diagnostic toDiagnostic(ref<const IllegalArgumentError> error_, mref<diag::Location> at_) {
		return build(package::codes::sto("storage-request-invalid"), "invalid storage request", ::hg::move(at_), error_.what());
	}

	diag::Diagnostic toDiagnostic(ref<const IllegalTypeError> error_, mref<diag::Location> at_) {
		return build(package::codes::sto("storage-request-invalid"), "invalid storage request", ::hg::move(at_), error_.what());
	}

	diag::Diagnostic toDiagnostic(ref<const std::bad_alloc> error_, mref<diag::Location> at_) {
		return build(package::codes::sto("storage-out-of-memory"), "out of memory in storage", ::hg::move(at_), error_.what());
	}
}
