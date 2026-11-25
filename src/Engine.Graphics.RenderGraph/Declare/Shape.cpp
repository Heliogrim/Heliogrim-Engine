#include "Shape.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

Shape::Shape(const StringView name_, Vector<SlotId> orderedSlots_) :
	_name(name_),
	_slots(std::move(orderedSlots_)) {}

Shape::~Shape() = default;

StringView Shape::name() const noexcept {
	return _name;
}

ref<const Vector<SlotId>> Shape::slots() const noexcept {
	return _slots;
}
