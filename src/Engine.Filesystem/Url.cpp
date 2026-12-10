#include "Url.hpp"

#include <Engine.Common/String/Utf8String.hpp>

using namespace hg::engine::fs;
using namespace hg;

Url::Url(StringView scheme_, mref<Path> path_) :
	_scheme(scheme_),
	_path(std::move(path_)) {}

Url::~Url() = default;

bool Url::hasScheme() const noexcept {
	return not _scheme.empty();
}

const string_view Url::scheme() const noexcept {
	return _scheme;
}

ref<Url::this_type> Url::setScheme(string_view scheme_) {
	_scheme = scheme_;
	return *this;
}

bool Url::hasPath() const noexcept {
	return not _path.empty();
}

cref<Path> Url::path() const noexcept {
	return _path;
}

ref<Url::this_type> Url::setPath(mref<Path> path_) {
	_path = std::move(path_);
	return *this;
}

bool Url::empty() const noexcept {
	return _scheme.empty() && _path.empty();
}

Opt<Utf8String> Url::encode() const {
	auto text = _path.toUtf8();
	if (not text.has_value() || _scheme.empty()) {
		return text;
	}

	auto scheme = fromByteString(_scheme);
	if (not scheme.has_value()) {
		return None;
	}

	scheme->append(u8"://").append(*text);
	return scheme;
}

string Url::encodeNative() const {
	if (not _scheme.empty()) {
		return _scheme + "://" + static_cast<String>(_path);
	}
	return static_cast<String>(_path);
}
