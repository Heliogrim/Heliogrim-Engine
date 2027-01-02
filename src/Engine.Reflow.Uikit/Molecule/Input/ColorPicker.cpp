#include "ColorPicker.hpp"

#include "ColorArea.hpp"
#include "ColorBar.hpp"
#include "SegmentGroup.hpp"
#include "SliderHandle.hpp"
#include "SliderTrack.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"
#include "../../Data/Show.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

ColorPicker::ColorPicker(mref<SharedPtr<Widget>> content_, ColorPickerOptions options_) :
	InheritMeta(hg::move(content_), ReflowClassList {}, nullptr),
	_options(hg::move(options_)),
	_picked(math::dvec3 { 1., 1., 1. }),
	_before(1., 1., 1.),
	_keptBy(nullptr),
	_focusWaits(false) {}

ColorPicker::~ColorPicker() = default;

string ColorPicker::getTag() const noexcept {
	return std::format(R"(ColorPicker <{:#x}>)", reinterpret_cast<u64>(this));
}

ColorPicker::value_type ColorPicker::value() const noexcept {
	return _picked.linear();
}

void ColorPicker::open(ref<const math::dvec3> linear_) {
	// Without the copy the cancel of a drag puts nothing back and sends nothing
	_kept = None;
	cancelParts();

	// A channel which is not finite would stay in the colour through every later pick
	const auto finite = [](const f64 channel_) { return std::isfinite(channel_) ? channel_ : 0.; };
	_picked = PickedColor { math::dvec3 { finite(linear_.x), finite(linear_.y), finite(linear_.z) } };
	_before = _picked.linear();
	writeParts(nullptr);
}

void ColorPicker::setTab(const ColorPickerTab tab_) {
	_focusWaits = false;
	if (tab_ == tab()) {
		return;
	}

	// A listener of the cancel may drop the picker
	const auto self = shared_from_this();
	cancelParts();

	_tabs->select(static_cast<u32>(tab_));
	::hg::discard = _tab.set(tab_);
}

ColorPickerTab ColorPicker::tab() const noexcept {
	return _tab.value();
}

SharedPtr<uikit::ColorArea> ColorPicker::area() const noexcept {
	return _pages[static_cast<size_t>(tab())].area;
}

SharedPtr<uikit::SliderTrack> ColorPicker::bar() const noexcept {
	return _pages[static_cast<size_t>(tab())].bar;
}

SharedPtr<Widget> ColorPicker::entry() const noexcept {
	if (tab() == ColorPickerTab::eRgb) {
		return _tabs;
	}

	return area();
}

void ColorPicker::focusEntry() {
	focusNow();
}

bool ColorPicker::shouldTick() const noexcept {
	return _focusWaits;
}

void ColorPicker::tick() {
	if (_focusWaits) {
		focusNow();
	}
}

ColorPicker::listen_handle_type ColorPicker::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply ColorPicker::invokeOnPreviewMouseButtonDown(ref<const MouseEvent> event_) {
	_focusWaits = false;
	return InheritMeta::invokeOnPreviewMouseButtonDown(event_);
}

void ColorPicker::build(mref<SharedPtr<Widget>> layout_) {

	const auto layout = std::static_pointer_cast<VerticalLayout>(layout_);
	const auto weak = wptr<ColorPicker> { std::static_pointer_cast<ColorPicker>(shared_from_this()) };

	_tabs = makeSegmentGroup({ String { "Temperature" }, String { "RGB" }, String { "HSV" } });
	_tabs->onChange = [weak](const u32 index_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			picker->setTab(static_cast<ColorPickerTab>(index_));
		}
	};
	layout->addChild(_tabs);

	for (const auto tab : { ColorPickerTab::eTemperature, ColorPickerTab::eRgb, ColorPickerTab::eHsv }) {
		auto shown = _tab.source() | map([tab](const ColorPickerTab now_) { return now_ == tab; });
		layout->addChild(
			makeShow(
				hg::move(shown),
				[weak, tab]() -> SharedPtr<Widget> {
					if (const auto picker = weak.lock(); picker != nullptr) {
						return picker->buildPage(tab);
					}

					return make_sptr<VerticalLayout>();
				}
			)
		);
	}
}

SharedPtr<Widget> ColorPicker::buildPage(const ColorPickerTab tab_) {

	auto layout = make_sptr<VerticalLayout>(ReflowClassList { UikitComponentNames::colorPickerPage }, nullptr);
	if (tab_ == ColorPickerTab::eRgb) {
		return layout;
	}

	const auto weak = wptr<ColorPicker> { std::static_pointer_cast<ColorPicker>(shared_from_this()) };
	auto area = makeColorArea();
	auto bar = tab_ == ColorPickerTab::eTemperature ? makeKelvinBar() : makeHueBar();

	area->onMove = [weak, tab_](const math::dvec2 position_, const InputChangePhase phase_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			picker->onAreaMove(tab_, position_, phase_);
		}
	};
	bar->onMove = [weak, tab_](const u32, const f64 position_, const InputChangePhase phase_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			picker->onBarMove(tab_, position_, phase_);
		}
	};
	bar->onStep = [weak, tab_](const u32, const f64 steps_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			// One degree of hue, or a hundredth of the travel of the Kelvin bar
			const auto step = tab_ == ColorPickerTab::eHsv ? 1. / 360. : 0.01;
			const auto& moved = picker->_pages[static_cast<size_t>(tab_)].bar;
			picker->keyBar(tab_, moved->position(0u) + steps_ * step);
		}
	};
	bar->onEdge = [weak, tab_](const u32, const bool upper_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			picker->keyBar(tab_, upper_ ? 1. : 0.);
		}
	};

	layout->addChild(area);
	layout->addChild(bar);
	_pages[static_cast<size_t>(tab_)] = Page { hg::move(area), hg::move(bar) };

	writeParts(nullptr);
	return layout;
}

void ColorPicker::focusNow() {
	const auto target = entry();
	// A hidden page is outside of the tree until the tick after its show, and so is an unmounted picker
	_focusWaits = target == nullptr || root() == nullptr || target->root() != root();
	if (_focusWaits) {
		return;
	}

	// The blur of another widget may drop the picker
	const auto self = shared_from_this();
	target->focus();
}

void ColorPicker::onAreaMove(const ColorPickerTab tab_, const math::dvec2 position_, const InputChangePhase phase_) {
	change(
		_pages[static_cast<size_t>(tab_)].area.get(),
		phase_,
		[this, position_] {
			const auto hsv = _picked.hsv();
			// Straight up and down keeps the tint
			if (position_.x == hsv.y) {
				_picked.setValue(position_.y);

			} else {
				_picked.setHsv({ hsv.x, position_.x, position_.y });
			}
		}
	);
}

void ColorPicker::onBarMove(const ColorPickerTab tab_, const f64 position_, const InputChangePhase phase_) {
	change(
		_pages[static_cast<size_t>(tab_)].bar.get(),
		phase_,
		[this, tab_, position_] {
			if (tab_ == ColorPickerTab::eTemperature) {
				_picked.pickTint(math::kelvinToLinear(kelvinAt(position_)));

			} else {
				const auto hsv = _picked.hsv();
				_picked.setHsv({ position_ * 360., hsv.y, hsv.z });
			}
		}
	);
}

void ColorPicker::keyBar(const ColorPickerTab tab_, const f64 position_) {
	const auto bar = _pages[static_cast<size_t>(tab_)].bar;
	const auto from = bar->position(0u);
	bar->setPosition(0u, position_);

	if (bar->position(0u) != from) {
		onBarMove(tab_, bar->position(0u), InputChangePhase::eCommit);
	}
}

void ColorPicker::change(const ptr<const Widget> part_, const InputChangePhase phase_, FnRef<void()> apply_) {

	// Held, as a listener may drop the picker
	const auto self = shared_from_this();

	if (phase_ == InputChangePhase::eCancel) {
		const auto restores = _kept.has_value() && _keptBy == part_;
		if (restores) {
			_picked = *_kept;
			_kept = None;
		}

		// The part has moved back to the start of its drag, even if it does not own the kept copy
		writeParts(nullptr);
		if (restores) {
			emit(InputChangePhase::eLive);
		}
		return;
	}

	if (phase_ == InputChangePhase::eCommit && _kept.has_value() && _keptBy == part_) {
		// The end of a drag, every position of which was applied
		_kept = None;
		return;
	}

	// A part whose release got lost gives the copy up to the next one
	if (phase_ == InputChangePhase::eLive && (not _kept.has_value() || _keptBy != part_)) {
		_kept = _picked;
		_keptBy = part_;
	}

	const auto before = _picked;
	apply_();

	// On black a new tint changes no channel
	if (_picked.linear() != before.linear() || _picked.tint() != before.tint() || _picked.hsv() != before.hsv()) {
		writeParts(part_);
		emit(InputChangePhase::eLive);
	}
}

void ColorPicker::cancelParts() {
	for (const auto& page : _pages) {
		if (page.area != nullptr) {
			page.area->cancelDrag();
		}
		if (page.bar != nullptr) {
			page.bar->cancelDrag();
		}
	}
}

void ColorPicker::writeParts(const ptr<const Widget> skip_) {

	const auto hsv = _picked.hsv();
	const auto kelvin = math::kelvinOf(_picked.tint());

	for (auto i = 0uz; i < _pages.size(); ++i) {
		const auto& [area, bar] = _pages[i];

		if (area != nullptr) {
			area->setHue(hsv.x);
			if (area.get() != skip_) {
				area->setAreaPosition({ hsv.y, hsv.z });
			}
		}

		if (bar == nullptr || bar.get() == skip_) {
			continue;
		}

		if (static_cast<ColorPickerTab>(i) == ColorPickerTab::eHsv) {
			bar->setPosition(0u, hsv.x / 360.);

		} else if (kelvin.has_value()) {
			bar->setPosition(0u, kelvinPosition(*kelvin));
		}
	}
}

void ColorPicker::emit(const InputChangePhase phase_) {
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this(), phase_ });
}

/**/

SharedPtr<uikit::ColorPicker> uikit::makeColorPicker(ColorPickerOptions options_) {

	auto layout = make_sptr<VerticalLayout>(ReflowClassList { UikitComponentNames::colorPicker }, nullptr);
	auto picker = make_sptr<uikit::ColorPicker>(clone(layout), hg::move(options_));

	layout->setParent(picker);
	picker->build(hg::move(layout));

	return picker;
}
