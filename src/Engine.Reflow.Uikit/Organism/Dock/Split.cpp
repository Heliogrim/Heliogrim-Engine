#include "Split.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>

import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	/**
	 * Grab area between two panels; reports pointer positions along the split axis.
	 */
	class SplitHandle final :
		public InheritMeta<SplitHandle, Surface> {
	public:
		SplitHandle(const bool horizontal_) :
			InheritMeta(),
			horizontal(horizontal_) {
			component = UikitComponentNames::splitHandle;
		}

		bool horizontal;

		std::function<void(float)> onBegin;
		std::function<void(float)> onMove;
		std::function<void()> onEnd;

		bool dragging = false;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override {
			dragging = true;
			onBegin(horizontal ? static_cast<float>(event_._pointer.x) : static_cast<float>(event_._pointer.y));
			return EventReply::handled().withCapture();
		}

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override {
			if (dragging) {
				onMove(horizontal ? event_._pointer.x : event_._pointer.y);
				return EventReply::handled();
			}

			return Surface::invokeOnMouseMove(event_);
		}

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override {
			if (std::exchange(dragging, false)) {
				onEnd();
				return EventReply::handled();
			}

			return Surface::invokeOnMouseButtonUp(event_);
		}
	};
}

Split::Split(const SplitAxis axis_) :
	InheritMeta(ReflowClassList { "[Split]"sv }, nullptr),
	Atom(
		{},
		{
			.layoutAttributes = BoxLayoutAttributes {
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				0.F, 1.F,
				/**/
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				0.F, 1.F,
				/**/
				Padding { 0.F },
				ReflowPlacement::eMiddleCenter
			}
		},
		{}
	),
	_axis(axis_) {
	bindAttributeOwner(this);
}

Split::~Split() = default;

string Split::getTag() const noexcept {
	return std::format(R"(Split <{:#x}>)", reinterpret_cast<u64>(this));
}

void Split::addChild(sptr<Widget> child_, const float fraction_) {

	// shortcut: no renormalisation here, the caller supplies fractions that sum to 1.
	child_->setParent(shared_from_this());
	_panels.push_back(::hg::move(child_));
	_fractions.push_back(fraction_);
	rebuild();
}

void Split::removeChild(nmpt<Widget> child_) {

	const auto where = std::ranges::find_if(
		_panels,
		[&](const auto& panel_) { return panel_.get() == child_.get(); }
	);
	if (where == _panels.end()) {
		return;
	}

	const auto idx = where - _panels.begin();
	(*where)->setParent(nullptr);
	_panels.erase(where);
	_fractions.erase(_fractions.begin() + idx);

	const auto sum = std::accumulate(_fractions.begin(), _fractions.end(), 0.F);
	if (sum > 0.F) {
		for (auto& fraction : _fractions) {
			fraction /= sum;
		}
	}

	rebuild();
}

void Split::setFractions(std::span<const float> fractions_) {

	if (fractions_.size() != _panels.size()) {
		::hg::panic("Split::setFractions: fraction count does not match panel count.");
	}

	const auto sum = std::accumulate(fractions_.begin(), fractions_.end(), 0.F);
	_fractions.assign(fractions_.begin(), fractions_.end());
	if (sum > 0.F) {
		for (auto& fraction : _fractions) {
			fraction /= sum;
		}
	}

	markAsPending(true, true);
}

SplitAxis Split::axis() const noexcept {
	return _axis;
}

std::span<const float> Split::fractions() const {
	return _fractions;
}

const ptr<const Children> Split::children() const {
	return &_children;
}

void Split::render(const ptr<ReflowCommandBuffer> cmd_) {

	const auto layer = ReflowCommandLayer { _layoutState, *cmd_ };

	for (const auto& child : _children) {
		if (child->state().isVisible() && not cmd_->scissorCull(
			child->getLayoutState().layoutOffset,
			child->getLayoutState().layoutSize
		)) {
			child->render(cmd_);
		}
	}
}

PrefetchSizing Split::prefetchSizing(const ReflowAxis axis_, ref<const ReflowState> state_) const {

	const auto& box = getLayoutAttributes();
	return algorithm::prefetch(
		axis_,
		{
			.mainAxis = _axis == SplitAxis::eHorizontal ? ReflowAxis::eXAxis : ReflowAxis::eYAxis,
			.min = algorithm::unitAbsMin(box.valueOf<attr::BoxLayout::minWidth>(), box.valueOf<attr::BoxLayout::minHeight>()),
			.max = algorithm::unitAbsMax(box.valueOf<attr::BoxLayout::maxWidth>(), box.valueOf<attr::BoxLayout::maxHeight>()),
			.gapping = { 0.F, 0.F },
			.padding = box.valueOf<attr::BoxLayout::padding>()
		},
		children()
	);
}

PassPrefetchSizing Split::passPrefetchSizing(const ReflowAxis axis_, ref<const ReflowPassState> passState_) const {

	const auto& box = getLayoutAttributes();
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

math::fvec2 Split::computeReferenceSize(const ReflowAxis axis_) const {

	const auto& padding = getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
	auto result = _layoutState.computeSize;
	result.x -= (padding.x + padding.z);
	result.y -= (padding.y + padding.w);
	return result;
}

void Split::computeSizing(const ReflowAxis axis_, ref<const ReflowPassState> passState_) {

	const auto horizontal = _axis == SplitAxis::eHorizontal;
	const auto isMain = (axis_ == ReflowAxis::eXAxis) == horizontal;
	const auto own = axis_ == ReflowAxis::eXAxis ? passState_.computeSize.x : passState_.computeSize.y;
	const auto panelExtents = extents(own, _fractions);
	const auto handle = handleExtent();

	for (u32 idx = 0; idx < _children.size(); ++idx) {

		auto& size = _children[idx]->getLayoutState().computeSize;
		auto& target = axis_ == ReflowAxis::eXAxis ? size.x : size.y;

		if (not isMain) {
			target = own;

		} else {
			target = (idx % 2uL == 0uL) ? panelExtents[idx / 2uL] : handle;
		}
	}
}

void Split::applyLayout(ref<ReflowState> state_) {

	const auto horizontal = _axis == SplitAxis::eHorizontal;
	auto offset = getLayoutState().layoutOffset;

	for (const auto& child : _children) {

		auto& layout = child->getLayoutState();
		layout.layoutOffset = offset;
		layout.layoutSize = layout.computeSize;

		(horizontal ? offset.x : offset.y) += (horizontal ? layout.computeSize.x : layout.computeSize.y);
	}
}

math::fvec2 Split::getShrinkFactor() const noexcept {
	return { getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>() };
}

math::fvec2 Split::getGrowFactor() const noexcept {
	return { getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), getLayoutAttributes().valueOf<attr::BoxLayout::heightGrow>() };
}

void Split::rebuild() {

	// A drag in flight refers to the old child list.
	_dragIndex = -1L;
	_children.clear();

	for (u32 idx = 0; idx < _panels.size(); ++idx) {
		_children.push_back(_panels[idx]);

		if (idx + 1 >= _panels.size()) {
			break;
		}

		auto handle = make_sptr<SplitHandle>(_axis == SplitAxis::eHorizontal);
		handle->onBegin = [this, idx](const float pointer_) { beginDrag(idx, pointer_); };
		handle->onMove = [this](const float pointer_) { dragTo(pointer_); };
		handle->onEnd = [this] { endDrag(); };
		handle->setParent(shared_from_this());
		_children.push_back(sptr<Widget> { handle });
	}

	markAsPending(true, true);
}

void Split::beginDrag(const u32 handle_, const float pointer_) {
	_dragIndex = static_cast<s32>(handle_);
	_dragStart = pointer_;
	_dragFractions = _fractions;
}

void Split::dragTo(const float pointer_) {

	const auto total = mainLength();
	if (_dragIndex < 0 || total <= 0.F) {
		return;
	}

	const auto idx = static_cast<u32>(_dragIndex);
	const auto start = extents(total, _dragFractions);

	// Both neighbours keep at least minPanelExtent.
	const auto delta = std::max(
		minPanelExtent - start[idx],
		std::min(pointer_ - _dragStart, start[idx + 1] - minPanelExtent)
	);

	_fractions = _dragFractions;
	_fractions[idx] += delta / total;
	_fractions[idx + 1] -= delta / total;

	markAsPending(true, true);
}

void Split::endDrag() {

	if (std::exchange(_dragIndex, -1L) >= 0 && onResized) {
		onResized(_fractions);
	}
}

float Split::mainLength() const noexcept {
	return _axis == SplitAxis::eHorizontal ? _layoutState.layoutSize.x : _layoutState.layoutSize.y;
}

float Split::handleExtent() const noexcept {
	// The handles share one component style, so the first one speaks for all.
	if (_children.size() < 2uz) {
		return splitHandleSize;
	}

	// Odd children are always the SplitHandles built in rebuild().
	::hg::assertd(Cast<SplitHandle>(_children[1].get()) != nullptr);
	const auto& box = static_cast<const SplitHandle&>(*_children[1]).getLayoutAttributes();
	const auto horizontal = _axis == SplitAxis::eHorizontal;
	const auto min = horizontal ? box.valueOf<attr::BoxLayout::minWidth>() : box.valueOf<attr::BoxLayout::minHeight>();

	return (min.type == ReflowUnitType::eAbsolute && min.value > 0.F) ? min.value : splitHandleSize;
}

Vector<float> Split::extents(const float total_, std::span<const float> fractions_) const {

	auto result = Vector<float> {};
	const auto handle = handleExtent();

	for (u32 idx = 0; idx < fractions_.size(); ++idx) {
		const auto adjacent = (idx > 0 ? 1.F : 0.F) + (idx + 1 < fractions_.size() ? 1.F : 0.F);
		result.push_back(std::max(minPanelExtent, fractions_[idx] * total_ - adjacent * handle / 2.F));
	}
	return result;
}
