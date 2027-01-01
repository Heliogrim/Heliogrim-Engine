#include "CommandOutput.hpp"

#include "CleanText.hpp"

import Editor.Agent.Protocol;
import Engine.Common;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace {
	void appendLine(ref<String> out_, ref<const Vector<String>> cells_);
}

void CommandOutput::setColumns(const std::initializer_list<StringView> columns_) {
	_columns.assign(columns_.begin(), columns_.end());
}

void CommandOutput::addRow(const std::initializer_list<StringView> cells_) {
	auto& row = _rows.emplace_back();
	for (const auto cell : cells_) {
		row.emplace_back(cleanText(cell));
	}
}

void CommandOutput::setNext(const StringView cursor_) {
	_next = cleanText(cursor_);
}

String CommandOutput::toText() const {

	String out {};
	if (not _columns.empty()) {
		appendLine(out, _columns);
	}
	for (const auto& row : _rows) {
		appendLine(out, row);
	}
	if (not _next.empty()) {
		out += "next: ";
		out += _next;
		out += '\n';
	}
	return out;
}

String CommandOutput::toJson() const {

	auto writer = JsonWriter {};
	writer.beginObject();
	writer.key("rows");
	writer.beginArray();
	for (const auto& row : _rows) {
		writer.beginObject();
		for (auto i = 0uLL; i < std::min(row.size(), _columns.size()); ++i) {
			writer.key(_columns[i]);
			writer.string(row[i]);
		}
		writer.endObject();
	}
	writer.endArray();
	if (not _next.empty()) {
		writer.key("next");
		writer.string(_next);
	}
	writer.endObject();

	auto out = writer.take();
	out += '\n';
	return out;
}

/**/

namespace {
	void appendLine(ref<String> out_, ref<const Vector<String>> cells_) {
		for (auto i = 0uLL; i < cells_.size(); ++i) {
			if (i > 0) {
				out_ += '\t';
			}
			out_ += cells_[i];
		}
		out_ += '\n';
	}
}
