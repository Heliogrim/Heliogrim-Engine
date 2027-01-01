#include "InputSegment.hpp"

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

uikit::InputSegment::InputSegment(SharedPtr<SegmentGroup> visual_) :
	InheritMeta(::hg::move(visual_)) {
	getContent()->onChange = [this](const u32 index_) {
		pick(index_);
	};
}

uikit::InputSegment::~InputSegment() = default;

string uikit::InputSegment::getTag() const noexcept {
	return std::format(R"(InputSegment <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::InputSegment::setMixedValues(Vector<u32> values_) {
	_mixedValues = ::hg::move(values_);
	setMixed(true);
}

bool uikit::InputSegment::highlightValue(const StringView part_) {
	return getContent()->highlight(part_);
}

void uikit::InputSegment::present() {
	if (not _mixed) {
		_mixedValues.clear();
	}

	getContent()->select(_missing || _mixed ? Opt<u32> { None } : Some(value()));
	getContent()->mark(_missing ? Vector<u32> {} : _mixedValues);
}

SharedPtr<uikit::InputSegment> uikit::makeInputSegment(Vector<String> labels_) {
	auto visual = makeSegmentGroup(::hg::move(labels_));
	auto input = make_sptr<InputSegment>(clone(visual));
	visual->setParent(input);
	return input;
}
