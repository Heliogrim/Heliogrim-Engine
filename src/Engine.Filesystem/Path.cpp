#include "Path.hpp"

#include <Engine.Common/String/Utf8String.hpp>

import Engine.Common;

using namespace hg::engine::fs;
using namespace hg;

Opt<Path> Path::fromUtf8(const Utf8StringView text_) {
	return pathFromUtf8(text_).map([](auto&& path_) { return Path { ::hg::move(path_) }; });
}

Opt<Utf8String> Path::toUtf8() const {
	return ::hg::toUtf8(std::filesystem::path { _value });
}

Opt<String> Path::toUtf8Bytes() const {
	return toUtf8().map([](const auto& text_) { return toByteString(text_); });
}

Opt<Utf8String> Path::name() const {
	return ::hg::toUtf8(std::filesystem::path { _value }.filename());
}

bool Path::hasParent() const noexcept {
	return std::filesystem::path { _value }.has_parent_path();
}

Path::this_type Path::parentPath() const {
	return Path { std::filesystem::path { _value }.parent_path() };
}

Opt<Utf8String> Path::parentName() const {
	return parentPath().name();
}

ref<Path::this_type> Path::push(cref<this_type> path_) {
	auto tmp = std::filesystem::path { std::move(_value) };
	tmp /= path_._value;
	_value = tmp;
	return *this;
}

ref<Path::this_type> Path::push(mref<this_type> path_) {
	auto tmp = std::filesystem::path { std::move(_value) };
	tmp /= std::move(path_._value);
	_value = tmp;
	return *this;
}

ref<Path::this_type> Path::pop() {
	*this = parentPath();
	return *this;
}

ref<Path::this_type> Path::pop(u32 count_) {
	for (; count_ > 0; --count_) {
		this->pop();
	}
	return *this;
}
