#include "Collapse.hpp"

#include "FoldHeader.hpp"

import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg::editor::ui;
using namespace hg;

Collapse::Collapse() :
	Collapse(ReflowClassList {}, nullptr) {}

Collapse::Collapse(mref<engine::reflow::ReflowClassList> classList_, mref<SharedPtr<Widget>> parent_) :
	InheritMeta(::hg::move(classList_), ::hg::move(parent_)),
	Atom(
		{},
		{
			BoxLayoutAttributes {
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				0.F, 1.F,
				/**/
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				0.F, 1.F,
				/**/
				Padding {},
				ReflowPlacement::eMiddleCenter
			}
		},
		{}
	),
	_collapsed(),
	_children() {
	bindAttributeOwner(this);
}

Collapse::~Collapse() {
	if (const auto fold = Cast<FoldHeader>(_children.getChild<0>())) {
		fold->onClick = nullptr;
	}
}

string Collapse::getTag() const noexcept {
	return std::format(R"(Collapse <{:#x}>)", reinterpret_cast<u64>(this));
}

void Collapse::collapse() {
	_collapsed = true;
	markAsPending(true, true);

	// A commit sent while the body settles may drop this fold
	const auto self = shared_from_this();
	const auto header = _children.getChild<0>();
	if (const auto fold = Cast<FoldHeader>(header)) {
		fold->setCollapsed(true);
	}

	const auto body = _children.getChild<1uL>();
	if (body != nullptr && body != NullWidget::instance()) {
		// A commit or blur listener may open the fold or replace the body, which this close must then leave alone
		const auto overtaken = [this, &body] { return not _collapsed || _children.getChild<1uL>() != body; };
		settleEdits(body);
		if (overtaken()) {
			return;
		}

		moveFocusOut(body, header);
		if (overtaken()) {
			return;
		}

		body->state().unset(WidgetStateFlagBits::eVisible);
		body->markAsPending(true, true);
	}
}

void Collapse::expand() {
	_collapsed = false;
	markAsPending(true, true);

	if (const auto fold = Cast<FoldHeader>(_children.getChild<0>())) {
		fold->setCollapsed(false);
	}

	const auto body = _children.getChild<1uL>();
	if (body != nullptr && body != NullWidget::instance()) {
		body->state().set(WidgetStateFlagBits::eVisible);
		body->markAsPending(true, true);
	}
}

bool Collapse::isCollapsed() const noexcept {
	return _collapsed;
}

void Collapse::setCollapsed(const bool collapsed_) {
	collapsed_ ? collapse() : expand();
}

const ptr<const FixedChildren<3>> Collapse::children() const noexcept {
	return &_children;
}

void Collapse::setHeader(mref<SharedPtr<Widget>> header_) {

	if (header_ == nullptr) {
		header_ = NullWidget::instance();
	}
	if (header_ == _children.getChild<0>()) {
		return;
	}

	if (header_ != NullWidget::instance()) {
		header_->setParent(shared_from_this());
	}

	const auto prev = _children.setChild<0>(::hg::move(header_));
	if (prev != nullptr && prev != NullWidget::instance()) {
		prev->setParent(nullptr);
		if (const auto fold = Cast<FoldHeader>(prev)) {
			fold->onClick = nullptr;
		}
	}

	if (const auto fold = Cast<FoldHeader>(_children.getChild<0>())) {
		fold->setCollapsed(_collapsed);
		fold->onClick = [this] {
			// The handler may drop this fold or replace itself
			const auto self = shared_from_this();
			setCollapsed(not _collapsed);
			if (const auto toggle = onToggle) {
				toggle(_collapsed);
			}
		};
	}

	markAsPending(true, true);
}

void Collapse::setContent(mref<SharedPtr<Widget>> content_) {

	if (content_ == nullptr) {
		content_ = NullWidget::instance();
	}
	const auto old = _children.getChild<1>();
	if (content_ == old) {
		return;
	}

	// A commit sent while the old body settles may drop this fold
	const auto self = shared_from_this();
	if (old != nullptr && old != NullWidget::instance()) {
		settleEdits(old);
		moveFocusOut(old, _children.getChild<0>());
	}

	// Content set by a commit or blur listener meanwhile wins
	if (_children.getChild<1>() != old) {
		return;
	}

	if (content_ != NullWidget::instance()) {
		content_->setParent(shared_from_this());
	}

	const auto prev = _children.setChild<1>(::hg::move(content_));
	if (prev != nullptr && prev != NullWidget::instance()) {
		prev->setParent(nullptr);
	}

	if (_collapsed)
		collapse();
	else
		expand();
}

void Collapse::setFooter(mref<SharedPtr<Widget>> footer_) {

	if (footer_ == nullptr) {
		footer_ = NullWidget::instance();
	}
	if (footer_ == _children.getChild<2>()) {
		return;
	}

	if (footer_ != NullWidget::instance()) {
		footer_->setParent(shared_from_this());
	}

	const auto prev = _children.setChild<2>(::hg::move(footer_));
	if (prev != nullptr && prev != NullWidget::instance()) {
		prev->setParent(nullptr);
	}

	markAsPending(true, true);
}

void Collapse::render(const ptr<engine::reflow::ReflowCommandBuffer> cmd_) {

	// No clip: the header's focus ring is drawn outside this fold, and a closed body is not drawn
	for (const auto& child : _children) {

		if (child->state().isVisible() && not cmd_->scissorCull(
			child->getLayoutState().layoutOffset,
			child->getLayoutState().layoutSize
		)) {
			child->render(cmd_);
		}

	}
}

PrefetchSizing Collapse::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {

	const auto& box = getLayoutAttributes();
	auto pb = algorithm::PrefetchBox {
		.mainAxis = ReflowAxis::eYAxis,
		.min = algorithm::unitAbsMin(box.valueOf<attr::BoxLayout::minWidth>(), box.valueOf<attr::BoxLayout::minHeight>()),
		.max = algorithm::unitAbsMax(box.valueOf<attr::BoxLayout::maxWidth>(), box.valueOf<attr::BoxLayout::maxHeight>()),
		.gapping = {},
		.padding = box.valueOf<attr::BoxLayout::padding>()
	};

	auto min = math::fvec2 {};
	auto size = math::fvec2 {};

	const auto& header = _children.getChild<0>();
	if (header != nullptr && header != NullWidget::instance()) {
		min.x = std::max(min.x, header->getLayoutState().prefetchMinSize.x);
		min.y += header->getLayoutState().prefetchMinSize.y;
		size.x = std::max(size.x, header->getLayoutState().prefetchSize.x);
		size.y += header->getLayoutState().prefetchSize.y;
	}

	const auto& content = _children.getChild<1>();
	if (not _collapsed && content != nullptr && content != NullWidget::instance()) {
		min.x = std::max(min.x, content->getLayoutState().prefetchMinSize.x);
		min.y += content->getLayoutState().prefetchMinSize.y;
		size.x = std::max(size.x, content->getLayoutState().prefetchSize.x);
		size.y += content->getLayoutState().prefetchSize.y;
	}

	const auto& footer = _children.getChild<2>();
	if (footer != nullptr && footer != NullWidget::instance()) {
		min.x = std::max(min.x, footer->getLayoutState().prefetchMinSize.x);
		min.y += footer->getLayoutState().prefetchMinSize.y;
		size.x = std::max(size.x, footer->getLayoutState().prefetchSize.x);
		size.y += footer->getLayoutState().prefetchSize.y;
	}

	min += math::fvec2 { pb.padding.x + pb.padding.z, pb.padding.y + pb.padding.w };
	size += math::fvec2 { pb.padding.x + pb.padding.z, pb.padding.y + pb.padding.w };

	return {
		math::compClamp(pb.min, min, pb.max),
		math::compClamp(pb.min, size, pb.max)
	};
}

engine::reflow::PassPrefetchSizing Collapse::passPrefetchSizing(
	engine::reflow::ReflowAxis axis_,
	ref<const engine::reflow::ReflowPassState> passState_
) const {

	const auto& box = getLayoutAttributes<>();
	return {
		algorithm::nextUnit(
			box.valueOf<attr::BoxLayout::minWidth>(),
			box.valueOf<attr::BoxLayout::minHeight>(),
			passState_.referenceSize,
			passState_.prefetchMinSize
		),
		math::compMax(
			algorithm::nextUnit(
				box.valueOf<attr::BoxLayout::minWidth>(),
				box.valueOf<attr::BoxLayout::minHeight>(),
				passState_.referenceSize,
				passState_.prefetchSize
			),
			passState_.prefetchSize
		),
		algorithm::nextUnit(
			box.valueOf<attr::BoxLayout::maxWidth>(),
			box.valueOf<attr::BoxLayout::maxHeight>(),
			passState_.referenceSize,
			algorithm::unitAbsMax(
				box.valueOf<attr::BoxLayout::maxWidth>(),
				box.valueOf<attr::BoxLayout::maxHeight>()
			)
		)
	};
}

math::fvec2 Collapse::computeReferenceSize(engine::reflow::ReflowAxis axis_) const {

	const auto& box = getLayoutAttributes();
	const auto& padding = box.valueOf<attr::BoxLayout::padding>();

	auto result = _layoutState.computeSize;
	result.x -= (padding.x + padding.z);
	result.y -= (padding.y + padding.w);
	return result;
}

void Collapse::computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) {

	const auto& box = getLayoutAttributes();

	// A closed body takes no space; the footer then follows the header
	auto shown = std::array<sptr<Widget>, 2> { _children.getChild<0>(), _children.getChild<2>() };
	if (const auto body = _children.getChild<1>(); _collapsed && body != nullptr) {
		body->getLayoutState().computeSize = {};
	}

	algorithm::compute(
		axis_,
		{
			.mainAxis = ReflowAxis::eYAxis,
			.size = passState_.computeSize,
			.gapping = {},
			.padding = box.valueOf<attr::BoxLayout::padding>()
		},
		_collapsed ? std::span<sptr<Widget>> { shown } : std::span<sptr<Widget>> { _children }
	);
}

void Collapse::applyLayout(ref<ReflowState> state_) {

	const auto& box = getLayoutAttributes();

	algorithm::layout(
		{
			.mainAxis = ReflowAxis::eYAxis,
			.anchor = getLayoutState().layoutOffset,
			.span = getLayoutState().layoutSize,
			.gapping = {},
			.padding = box.valueOf<attr::BoxLayout::padding>(),
			.align = ReflowAlignment::eStart,
			.justify = ReflowSpacing::eStart
		},
		children()
	);
}

math::fvec2 Collapse::getGrowFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightGrow>()
	};
}

math::fvec2 Collapse::getShrinkFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>()
	};
}
