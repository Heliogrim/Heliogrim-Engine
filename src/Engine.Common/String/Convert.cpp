#include "Convert.hpp"

#include <stdlib.h>

import Engine.Asserts;
import Engine.Common;
import std;

using namespace hg;

std::string hg::pathToUtf8(ref<const std::filesystem::path> path_) {
	const auto u8 = path_.generic_u8string();
	return std::string { reinterpret_cast<const char*>(u8.data()), u8.size() };
}

#ifdef WIN32

std::wstring hg::stringToWString(ref<const std::string> string_) {
	auto result = std::wstring {};
	result.resize(string_.size());

	auto size = std::size_t {};
	::mbstowcs_s(&size, result.data(), result.size() + 1uLL, string_.c_str(), string_.size());
	return result;
}

#else

std::wstring hg::stringToWString(ref<const std::string> string_) {
	::hg::todo_panic();
}

#endif
