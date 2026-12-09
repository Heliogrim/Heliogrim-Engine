#include "ReadText.hpp"

#include <Engine.Common/String/Utf8String.hpp>

#include "StorageDiagnostic.hpp"
#include "StorageSystem.hpp"

import Engine.Diagnostics;
import Engine.Resource.Blob;
import Engine.Storage.Registry;
import std;

using namespace hg;
using namespace hg::engine::storage;

Result<Opt<String>, engine::diag::Diagnostic> engine::storage::readTextViaStorage(
	ref<StorageSystem> system_,
	ref<const UrlScheme> scheme_,
	ref<const fs::Path> absolutePath_
) {
	// Note: Check first, so a missing candidate does not create a storage for a nonexistent file.
	const auto& native = static_cast<cref<std::filesystem::path>>(absolutePath_);
	// Note: Only absolute paths to regular files resolve in storage repositories.
	if (not native.is_absolute() || not std::filesystem::is_regular_file(native)) {
		return Opt<String> { None };
	}

	const auto pathText = [&native]() {
		const auto text = toUtf8(native);
		return text.has_value() ? toByteString(*text) : String { "<path is not valid UTF-8>" };
	};

	auto url = FileUrl { scheme_, fs::Path { absolutePath_ } };

	// Note: `requestStorage` returns the known storage, so no separate `hasStorage` branch is needed.
	auto requested = system_.requestStorage({ .fileUrl = ::hg::move(url) });
	// Note: An unknown scheme yields a null storage instead of an error.
	if (not requested.has_value()) {
		return Unexpected<diag::Diagnostic> { toDiagnostic(requested.error(), diag::AssetPath { pathText(), {} }) };
	}

	if (requested.value() == nullptr) {
		return Opt<String> { None };
	}

	auto store = ::hg::move(requested).value().into<IStorage>();

	auto text = Opt<String> {};
	const auto queried = system_.query(
		::hg::move(store),
		[&text](_In_ ref<const resource::Blob> blob_) {

			const auto size = blob_.size();
			if (size < 0) {
				return;
			}

			auto bytes = String(static_cast<size_t>(size), '\0');
			const auto got = blob_.read(0, std::span { reinterpret_cast<ptr<_::byte>>(bytes.data()), bytes.size() });
			bytes.resize(got.size());
			text = Some(::hg::move(bytes));
		}
	);

	if (not queried.has_value()) {
		return Unexpected<diag::Diagnostic> { toDiagnostic(queried.error(), diag::AssetPath { pathText(), {} }) };
	}

	return ::hg::move(text);
}
