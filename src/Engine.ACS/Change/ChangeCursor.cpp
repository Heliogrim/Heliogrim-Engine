#include "ChangeCursor.hpp"

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

ChangeCursor::ChangeCursor(const ChangeReaderId reader_) noexcept :
	_reader(reader_) {}

void ChangeCursor::skipTo(const ChangeNumber number_) noexcept {
	if (_read) {
		_seen = std::max(_seen, number_);
	}
}

void ChangeCursor::debugReadUpTo(const ChangeNumber number_) noexcept {
	_seen = number_;
	_read = true;
}
