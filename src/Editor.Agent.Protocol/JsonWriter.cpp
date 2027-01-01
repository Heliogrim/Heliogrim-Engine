#include "JsonWriter.hpp"

import Engine.Common;
import std;

using namespace hg::editor::agent;
using namespace hg;

void JsonWriter::beginObject() {
	value("{");
	_separate = false;
}

void JsonWriter::endObject() {
	_out += '}';
	_separate = true;
}

void JsonWriter::beginArray() {
	value("[");
	_separate = false;
}

void JsonWriter::endArray() {
	_out += ']';
	_separate = true;
}

void JsonWriter::key(const StringView key_) {
	value("");
	quote(key_);
	_out += ':';
	_separate = false;
}

void JsonWriter::string(const StringView value_) {
	value("");
	quote(value_);
}

void JsonWriter::number(const s64 value_) {
	value(std::to_string(value_));
}

void JsonWriter::unsignedNumber(const u64 value_) {
	value(std::to_string(value_));
}

void JsonWriter::null() {
	value("null");
}

String JsonWriter::take() noexcept {
	_separate = false;
	return std::exchange(_out, String {});
}

void JsonWriter::value(const StringView raw_) {
	if (_separate) {
		_out += ',';
	}
	_out += raw_;
	_separate = true;
}

void JsonWriter::quote(const StringView text_) {
	_out += '"';
	for (const auto c : text_) {
		if (c == '"' || c == '\\') {
			_out += '\\';
			_out += c;

		} else if (c == '\n') {
			_out += "\\n";

		} else if (c == '\t') {
			_out += "\\t";

		} else if (c == '\r') {
			_out += "\\r";

		} else if (static_cast<unsigned char>(c) < 0x20) {
			std::format_to(std::back_inserter(_out), "\\u{:04x}", static_cast<unsigned>(c));

		} else {
			_out += c;
		}
	}
	_out += '"';
}
