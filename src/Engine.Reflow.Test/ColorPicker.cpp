#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Organism/Tooltip/TooltipService.hpp>

#include "SliderFixture.hpp"
#include "TestWindowManager.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		namespace key_code = ::hg::engine::input::key;
		namespace mod = ::hg::engine::input::mod;

		struct Sent {
			math::dvec3 value;
			InputChangePhase phase;
		};

		[[nodiscard]] math::dvec3 colorOf(const u32 hex_) {
			return math::srgbToLinear(
				math::dvec3 { (hex_ >> 16u) & 0xFFu, (hex_ >> 8u) & 0xFFu, hex_ & 0xFFu } / 255.
			);
		}

		// Area of 100 x 100 and bars of 100 px travel, so 1 px is 0.01 on every axis
		struct ColorPicker :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::ColorPicker> picker;
			sptr<uikit::RecentColors> recent = make_sptr<uikit::RecentColors>();
			sptr<uikit::TooltipService> tooltips = make_sptr<uikit::TooltipService>();

			[[nodiscard]] sptr<uikit::SliderTrack> sliderTrack() const override {
				return picker->bar();
			}

			[[nodiscard]] static theming::Theme pickerTheme(const f32 areaHandle_) {
				auto theme = theming::Theme {};
				theme.addComponentStyle(UikitComponentNames::colorArea, sized(100.F, 100.F));
				theme.addComponentStyle(UikitComponentNames::colorAreaHandle, sized(areaHandle_, areaHandle_));
				theme.addComponentStyle(UikitComponentNames::colorBarTrack, sized(112.F, 28.F));
				theme.addComponentStyle(UikitComponentNames::colorBarHandle, handleStyle());
				theme.addComponentStyle(UikitComponentNames::sliderTrack, sized(112.F, 28.F));
				theme.addComponentStyle(UikitComponentNames::sliderHandle, handleStyle());
				theme.addComponentStyle(UikitComponentNames::fieldHost, sized(40.F, 20.F));
				theme.addComponentStyle(UikitComponentNames::colorPickerEyedropper, sized(24.F, 24.F));
				return theme;
			}

			void TearDown() override {
				router.removeObserver(tooltips.get());
				tooltips->clear();
				TestWindowManager::uninstall(window);
				SliderFixture::TearDown();
			}

			void SetUp() override {
				SliderFixture::SetUp();
				// A hidden page moves the focus out, which asks for the window manager
				TestWindowManager::install(window);
				router.addObserver(tooltips.get());

				picker = makeColorPicker({ .recent = recent, .tooltips = tooltips });
				::hg::discard = picker->onInputChange(
					[this](ref<const InputChangeEvent> event_) {
						sent.emplace_back(Sent { picker->value(), event_.phase });
						if (then) {
							then(event_.phase);
						}
						return EventResponse::eConsumed;
					}
				);
				mountThemed(picker, pickerTheme(12.F));
				runBindings();
			}

			void show(const uikit::ColorPickerTab tab_) {
				picker->setTab(tab_);
				runBindings();
			}

			// A pixel of the area, relative to its top left
			[[nodiscard]] std::pair<s32, s32> inArea(const s32 x_, const s32 y_) const {
				const auto offset = picker->area()->getLayoutState().layoutOffset;
				return { static_cast<s32>(offset.x) + x_, static_cast<s32>(offset.y) + y_ };
			}

			// The pixel of the centre of the area handle
			[[nodiscard]] std::pair<s32, s32> areaHandleAt() const {
				const auto position = picker->area()->areaPosition();
				return inArea(
					static_cast<s32>(100. * position.x + 0.5),
					static_cast<s32>(100. * (1. - position.y) + 0.5)
				);
			}

			void mouseAt(const std::pair<s32, s32> at_, const bool down_) {
				::hg::discard = mouse(at_.first, at_.second, down_, ::hg::engine::input::mouse::left);
			}

			void moveTo(const std::pair<s32, s32> at_) {
				::hg::discard = move(
					static_cast<float>(at_.first),
					static_cast<float>(at_.second),
					::hg::engine::input::mouse::left
				);
			}

			[[nodiscard]] s32 barX(const f64 position_) const {
				return static_cast<s32>(picker->bar()->centreOf(position_) + 0.5F);
			}

			[[nodiscard]] s32 barY() const {
				return static_cast<s32>(picker->bar()->getLayoutState().layoutOffset.y) + 14;
			}

			// Focuses a number, types into it and commits
			void enter(const u32 index_, const StringView text_) {
				// A number which kept the focus takes the text behind its own, a new focus selects all
				router.blur(window);
				router.focus(window, picker->number(index_));
				::hg::discard = text(text_);
				tap(key_code::enter);
			}
		};

		void expectNear(ref<const math::dvec3> value_, ref<const math::dvec3> expected_, const f64 error_) {
			EXPECT_NEAR(value_.x, expected_.x, error_);
			EXPECT_NEAR(value_.y, expected_.y, error_);
			EXPECT_NEAR(value_.z, expected_.z, error_);
		}

		void expectEqual(ref<const math::dvec3> value_, ref<const math::dvec3> expected_) {
			EXPECT_EQ(value_.x, expected_.x);
			EXPECT_EQ(value_.y, expected_.y);
			EXPECT_EQ(value_.z, expected_.z);
		}

		void expectNumbers(ref<const uikit::ColorPicker> picker_, ref<const math::dvec3> expected_) {
			for (auto i = 0u; i < 3u; ++i) {
				SCOPED_TRACE(i);
				const auto number = picker_.number(i);
				ASSERT_NE(number, nullptr);
				EXPECT_EQ(number->value(), expected_[i]);
			}
		}

		[[nodiscard]] bool isFocused(ref<const sptr<Widget>> widget_) {
			return static_cast<bool>(widget_->styleStates() & InteractiveStateFlagBits::eFocus);
		}

		[[nodiscard]] sptr<Widget> findWidget(
			ref<const sptr<Widget>> root_,
			ref<const std::function<bool(ref<const sptr<Widget>>)>> matches_
		) {
			if (matches_(root_)) {
				return root_;
			}

			if (const auto children = root_->children(); children != nullptr) {
				for (const auto& child : *children) {
					if (auto found = findWidget(child, matches_); found != nullptr) {
						return found;
					}
				}
			}
			return nullptr;
		}
	}

	TEST_F(ColorPicker, PartsShowOneColour) {
		// A press on a handle of 12 px does not jump, and (0.5, 0.75) is within it
		useTheme(pickerTheme(0.F));
		tick(window);

		picker->open(colorOf(0xBF8F60u));
		EXPECT_TRUE(sent.empty());
		EXPECT_NEAR(picker->area()->areaPosition().x, 0.4974, 1e-4);
		EXPECT_NEAR(picker->area()->areaPosition().y, 0.7490, 1e-4);

		show(uikit::ColorPickerTab::eHsv);
		EXPECT_NEAR(picker->bar()->position(0u), 29.684 / 360., 1e-4);

		picker->bar()->onMove(0u, 30. / 360., InputChangePhase::eCommit);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eLive);

		mouseAt(inArea(50, 25), true);
		mouseAt(inArea(50, 25), false);
		ASSERT_EQ(sent.size(), 2u);
		EXPECT_EQ(sent[1].phase, InputChangePhase::eLive);
		expectNear(picker->value(), { 0.522522, 0.276518, 0.116016 }, 1e-6);
	}

	TEST_F(ColorPicker, CancelledPartRestoresTheColour) {
		enum class Part {
			eKelvinBar,
			eHueBar,
			eArea,
			eRed,
			eHue
		};

		for (const auto part : { Part::eKelvinBar, Part::eHueBar, Part::eArea, Part::eRed, Part::eHue }) {
			SCOPED_TRACE(static_cast<s32>(part));

			show(
				part == Part::eRed ? uikit::ColorPickerTab::eRgb :
				part == Part::eHueBar || part == Part::eHue ? uikit::ColorPickerTab::eHsv :
				uikit::ColorPickerTab::eTemperature
			);
			// The fields start between two bytes, so only the kept copy brings the colour back
			picker->open(part < Part::eRed ? colorOf(0xFFE1BDu) : colorOf(0xBF8F60u) * 0.99);
			sent.clear();

			const auto value = picker->value();
			// The RGB tab has neither
			const auto area = picker->area() != nullptr ? picker->area()->areaPosition() : math::dvec2 {};
			// The handle of the Kelvin bar follows the tint
			const auto bar = picker->bar() != nullptr ? picker->bar()->position(0u) : 0.;
			const auto shown = picker->number(0u) != nullptr ? picker->number(0u)->value() : 0.;

			if (part == Part::eArea) {
				mouseAt(inArea(20, 20), true);
				moveTo(inArea(70, 60));

			} else if (part == Part::eRed || part == Part::eHue) {
				const auto target = part == Part::eRed ? picker->entry() : sptr<Widget> { picker->number(0u) };
				const auto& layout = target->getLayoutState();
				const auto at = std::pair {
					static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x / 2.F),
					static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F)
				};
				mouseAt(at, true);
				moveTo({ at.first + 30, at.second });

			} else {
				mouseAt({ barX(0.8), barY() }, true);
				moveTo({ barX(0.9), barY() });
			}
			ASSERT_FALSE(sent.empty());
			ASSERT_NE(picker->value(), value);

			::hg::discard = key(key_code::escape, 0u);

			expectEqual(picker->value(), value);
			expectEqual(sent.back().value, value);
			EXPECT_EQ(sent.back().phase, InputChangePhase::eLive);
			if (picker->area() != nullptr) {
				EXPECT_EQ(picker->area()->areaPosition(), area);
				EXPECT_EQ(picker->bar()->position(0u), bar);
			}
			if (picker->number(0u) != nullptr) {
				EXPECT_EQ(picker->number(0u)->value(), shown);
			}

			mouseAt({ 0, 0 }, false);
		}
	}

	TEST_F(ColorPicker, TabChangeSendsNothing) {
		picker->open(colorOf(0xBF8F60u));
		const auto value = picker->value();

		for (const auto tab : { uikit::ColorPickerTab::eHsv, uikit::ColorPickerTab::eRgb }) {
			show(tab);
			EXPECT_EQ(picker->tab(), tab);
		}
		EXPECT_EQ(picker->area(), nullptr);

		// The segments change the tab, too
		const auto layout = picker->children()->front();
		const auto tabs = Cast<uikit::SegmentGroup>(layout->children()->front());
		ASSERT_NE(tabs, nullptr);
		tabs->onChange(0u);
		runBindings();

		EXPECT_EQ(picker->tab(), uikit::ColorPickerTab::eTemperature);
		EXPECT_NE(picker->area(), nullptr);
		EXPECT_TRUE(sent.empty());
		expectEqual(picker->value(), value);
	}

	TEST_F(ColorPicker, TabChangeCancelsADrag) {
		picker->open(colorOf(0xBF8F60u));
		const auto value = picker->value();
		const auto area = picker->area();

		mouseAt(inArea(20, 20), true);
		ASSERT_TRUE(area->isHeld());
		ASSERT_NE(picker->value(), value);

		picker->setTab(uikit::ColorPickerTab::eHsv);

		EXPECT_FALSE(area->isHeld());
		expectEqual(picker->value(), value);
	}

	TEST_F(ColorPicker, KelvinBarKeepsTheValue) {
		const auto largest = math::srgbToLinear(0.5);
		picker->open({ largest, largest * 0.5, largest * 0.25 });
		const auto value = picker->value();

		mouseAt({ barX(0.9), barY() }, true);

		ASSERT_NE(picker->value(), value);
		EXPECT_NEAR(std::max({ picker->value().x, picker->value().y, picker->value().z }), 0.214041, 1e-6);
	}

	TEST_F(ColorPicker, DragStraightDownKeepsTheTint) {
		picker->open(colorOf(0xBF8F60u));
		const auto value = picker->value();

		const auto [x, y] = areaHandleAt();
		mouseAt({ x, y }, true);
		ASSERT_TRUE(sent.empty());
		moveTo({ x, y + 30 });

		ASSERT_EQ(sent.size(), 1u);
		ASSERT_LT(picker->value().x, value.x);
		EXPECT_NEAR(picker->value().y / picker->value().x, value.y / value.x, 1e-12);
		EXPECT_NEAR(picker->value().z / picker->value().x, value.z / value.x, 1e-12);
	}

	TEST_F(ColorPicker, BarKeysStep) {
		struct Row {
			u32 key;
			u16 modifier;
			f64 expected;
		};
		constexpr Row hueRows[] {
			{ key_code::right, 0u, 31. },
			{ key_code::right, mod::shift, 30.1 },
			{ key_code::right, mod::ctrl, 40. },
			{ key_code::pageUp, 0u, 40. },
			{ key_code::home, 0u, 0. },
		};
		constexpr Row kelvinRows[] {
			{ key_code::right, 0u, 3237.35 },
			{ key_code::home, 0u, 1900. },
			{ key_code::end, 0u, 10000. },
		};

		const auto run = [this](ref<const Row> row_, const f64 position_) {
			picker->bar()->setPosition(0u, position_);
			// A press on the handle only takes the focus
			mouseAt({ barX(position_), barY() }, true);
			mouseAt({ barX(position_), barY() }, false);
			sent.clear();

			tap(row_.key, row_.modifier);

			ASSERT_EQ(sent.size(), 1u);
			EXPECT_EQ(sent.front().phase, InputChangePhase::eLive);
		};

		show(uikit::ColorPickerTab::eHsv);
		for (const auto& row : hueRows) {
			SCOPED_TRACE(row.expected);
			picker->open(math::srgbToLinear(math::hsvToRgb(math::dvec3 { 30., 0.5, 0.75 })));
			run(row, 30. / 360.);

			EXPECT_NEAR(picker->bar()->position(0u) * 360., row.expected, 1e-9);
			EXPECT_NEAR(math::rgbToHsv(math::linearToSrgb(picker->value())).x, row.expected, 1e-6);
		}

		show(uikit::ColorPickerTab::eTemperature);
		for (const auto& row : kelvinRows) {
			SCOPED_TRACE(row.expected);
			picker->open({ 1., 1., 1. });
			run(row, 0.5);

			const auto kelvin = math::kelvinOf(picker->value());
			ASSERT_TRUE(kelvin.has_value());
			EXPECT_NEAR(*kelvin, row.expected, 0.01);
		}

		// At the end already, so the key which moved the handle above is no edit
		picker->open({ 1., 1., 1. });
		picker->bar()->setPosition(0u, 1.);
		mouseAt({ barX(1.), barY() }, true);
		mouseAt({ barX(1.), barY() }, false);
		sent.clear();
		tap(key_code::end);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(ColorPicker, DraggedPartIsNotWrittenBack) {
		picker->open(colorOf(0xFFE1BDu));

		auto dragged = 0.;
		const auto bar = picker->bar();
		bar->onMove = [&dragged, inner = bar->onMove](
			const u32 index_,
			const f64 position_,
			const InputChangePhase phase_
		) {
			dragged = position_;
			inner(index_, position_, phase_);
		};

		// Ends in the middle, where the way from the colour back to the position is not exact
		mouseAt({ barX(0.), barY() }, true);
		for (auto i = 1; i <= 50; ++i) {
			moveTo({ barX(0.) + i, barY() });
		}
		EXPECT_NEAR(bar->position(0u), 0.5, 1e-2);
		EXPECT_EQ(bar->position(0u), dragged);

		const auto count = sent.size();
		moveTo({ barX(0.) + 50, barY() });
		EXPECT_EQ(sent.size(), count);
		mouseAt({ barX(0.) + 50, barY() }, false);
	}

	TEST_F(ColorPicker, DropInsideAChangeIsSafe) {
		const auto weak = wptr<uikit::ColorPicker> { picker };
		const auto at = inArea(20, 20);

		then = [this](const InputChangePhase) {
			provider->setChild(make_sptr<uikit::VerticalLayout>());
			picker.reset();
		};
		mouseAt(at, true);
		moveTo({ at.first + 10, at.second });
		mouseAt(at, false);

		EXPECT_EQ(sent.size(), 1u);
		EXPECT_TRUE(weak.expired());
	}

	TEST_F(ColorPicker, EntryTakesTheFocusAfterTheFirstTick) {
		picker = makeColorPicker();
		provider->setChild(picker);
		provider->cascadeContextChange(false);
		picker->focusEntry();
		runBindings();

		const auto area = picker->area();
		EXPECT_NE(area, nullptr);
		if (area != nullptr) {
			EXPECT_TRUE(static_cast<bool>(area->styleStates() & InteractiveStateFlagBits::eFocus));
		}
	}

	TEST_F(ColorPicker, AreaOfAHiddenTabWritesTheShownOne) {
		show(uikit::ColorPickerTab::eHsv);
		show(uikit::ColorPickerTab::eTemperature);
		picker->open(colorOf(0xBF8F60u));
		const auto old = picker->area();

		// The pages swap in the next tick
		picker->setTab(uikit::ColorPickerTab::eHsv);
		old->onMove({ 0.25, 0.5 }, InputChangePhase::eCommit);

		ASSERT_NE(picker->area(), old);
		EXPECT_NEAR(picker->area()->areaPosition().x, 0.25, 1e-6);
		EXPECT_NEAR(picker->area()->areaPosition().y, 0.5, 1e-6);
	}

	TEST_F(ColorPicker, LateCancelOfAnotherPartChangesNothing) {
		picker->open(colorOf(0xBF8F60u));

		// The release of the bar gets lost, and the area takes the copy
		mouseAt({ barX(0.8), barY() }, true);
		picker->area()->onMove({ 0.25, 0.5 }, InputChangePhase::eLive);
		const auto value = picker->value();
		const auto handle = picker->bar()->position(0u);
		sent.clear();

		picker->bar()->cancelDrag();

		EXPECT_TRUE(sent.empty());
		expectEqual(picker->value(), value);
		EXPECT_EQ(picker->bar()->position(0u), handle);
	}

	TEST_F(ColorPicker, OpenInADragIsSilent) {
		const auto next = colorOf(0x336699u);
		picker->open(colorOf(0xBF8F60u));
		mouseAt(inArea(20, 20), true);
		ASSERT_EQ(sent.size(), 1u);

		picker->open(next);

		EXPECT_FALSE(picker->area()->isHeld());
		moveTo(inArea(60, 60));
		mouseAt(inArea(60, 60), false);
		EXPECT_EQ(sent.size(), 1u);
		expectEqual(picker->value(), next);

		show(uikit::ColorPickerTab::eRgb);
		picker->open(colorOf(0xBF8F60u));
		const auto& layout = picker->entry()->getLayoutState();
		const auto at = std::pair {
			static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x / 2.F),
			static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F)
		};
		sent.clear();
		mouseAt(at, true);
		moveTo({ at.first + 30, at.second });
		ASSERT_FALSE(sent.empty());

		sent.clear();
		picker->open(next);
		moveTo({ at.first + 50, at.second });
		mouseAt({ at.first + 50, at.second }, false);
		EXPECT_TRUE(sent.empty());
		expectEqual(picker->value(), next);
	}

	TEST_F(ColorPicker, ListenerMayChangeThePickerInsideAChange) {
		const auto next = colorOf(0x336699u);
		struct Row {
			bool reopens;
			size_t events;
		};
		// The cancel of the tab change sends once more, open() does not
		for (const auto& [reopens, events] : { Row { true, 1uz }, Row { false, 2uz } }) {
			SCOPED_TRACE(reopens);
			// Where the parts of the shown tab stand after the change
			show(reopens ? uikit::ColorPickerTab::eTemperature : uikit::ColorPickerTab::eHsv);
			picker->open(reopens ? next : colorOf(0xBF8F60u));
			const auto handle = picker->area()->areaPosition();
			const auto barHandle = picker->bar()->position(0u);

			show(uikit::ColorPickerTab::eTemperature);
			picker->open(colorOf(0xBF8F60u));
			const auto value = picker->value();
			const auto area = picker->area();
			sent.clear();

			auto once = true;
			then = [this, &once, &next, reopens](const InputChangePhase) {
				if (not std::exchange(once, false)) {
					return;
				}

				if (reopens) {
					picker->open(next);

				} else {
					picker->setTab(uikit::ColorPickerTab::eHsv);
				}
			};
			const auto at = inArea(20, 20);
			mouseAt(at, true);
			then = nullptr;

			EXPECT_FALSE(area->isHeld());
			EXPECT_EQ(sent.size(), events);
			expectEqual(picker->value(), reopens ? next : value);
			mouseAt(at, false);

			runBindings();
			EXPECT_EQ(picker->area()->areaPosition(), handle);
			EXPECT_EQ(picker->bar()->position(0u), barHandle);
		}
	}

	TEST_F(ColorPicker, PageBuiltAtValueZeroKeepsHueAndSaturation) {
		picker->open(colorOf(0xBF8F60u));
		const auto value = picker->value();
		const auto saturation = picker->area()->areaPosition().x;
		const auto brightness = picker->area()->areaPosition().y;
		picker->area()->onMove({ saturation, 0. }, InputChangePhase::eCommit);
		expectEqual(picker->value(), { 0., 0., 0. });

		show(uikit::ColorPickerTab::eHsv);

		EXPECT_NEAR(picker->area()->areaPosition().x, saturation, 1e-6);
		EXPECT_EQ(picker->area()->areaPosition().y, 0.);
		EXPECT_NEAR(picker->bar()->position(0u), 29.684 / 360., 1e-4);

		// The tint comes back with the value
		picker->area()->onMove({ picker->area()->areaPosition().x, brightness }, InputChangePhase::eCommit);
		expectNear(picker->value(), value, 1e-6);
	}

	TEST_F(ColorPicker, EntryTakesTheFocusAfterMounting) {
		// The segments of the RGB tab are there before the mount
		picker = makeColorPicker();
		picker->setTab(uikit::ColorPickerTab::eRgb);
		picker->focusEntry();
		provider->setChild(picker);
		provider->cascadeContextChange(false);
		runBindings();

		const auto entry = picker->entry();
		ASSERT_NE(entry, nullptr);
		EXPECT_TRUE(static_cast<bool>(entry->styleStates() & InteractiveStateFlagBits::eFocus));
	}

	TEST_F(ColorPicker, PressAndTabChangeDropTheFocusRequest) {
		for (const auto press : { true, false }) {
			SCOPED_TRACE(press);
			picker = makeColorPicker();
			provider->setChild(picker);
			provider->cascadeContextChange(false);
			picker->focusEntry();

			if (press) {
				::hg::discard = picker->invokeOnPreviewMouseButtonDown(
					MouseEvent { math::ivec2 {}, ::hg::engine::input::mouse::left, 0u, true }
				);

			} else {
				picker->setTab(uikit::ColorPickerTab::eHsv);
			}
			runBindings();
			runBindings();

			const auto area = picker->area();
			ASSERT_NE(area, nullptr);
			EXPECT_FALSE(static_cast<bool>(area->styleStates() & InteractiveStateFlagBits::eFocus));
		}
	}

	TEST_F(ColorPicker, OpenWithNaNKeepsEveryPartFinite) {
		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		constexpr auto infinity = std::numeric_limits<f64>::infinity();

		for (const auto tab : { uikit::ColorPickerTab::eTemperature, uikit::ColorPickerTab::eHsv }) {
			for (const auto bar : { false, true }) {
				SCOPED_TRACE(static_cast<int>(tab) * 2 + static_cast<int>(bar));
				show(tab);
				picker->open({ nan, infinity, 0.5 });
				expectNear(picker->value(), { 0., 0., 0.5 }, 1e-6);
				sent.clear();

				for (auto i = 0; i < 2; ++i) {
					if (bar) {
						picker->bar()->onMove(0u, 0.8, InputChangePhase::eLive);

					} else {
						picker->area()->onMove({ 0.5, 0.5 }, InputChangePhase::eLive);
					}
				}
				EXPECT_EQ(sent.size(), 1u);
			}
		}
	}

	TEST_F(ColorPicker, NumbersShowTheColour) {
		// Set before the pages of the numbers are built
		picker->open(colorOf(0xBF8F60u));

		show(uikit::ColorPickerTab::eRgb);
		expectNumbers(*picker, { 191., 143., 96. });

		show(uikit::ColorPickerTab::eHsv);
		expectNumbers(*picker, { 30., 50., 75. });

		picker->open(colorOf(0x336699u));
		expectNumbers(*picker, { 210., 67., 60. });
		show(uikit::ColorPickerTab::eRgb);
		expectNumbers(*picker, { 51., 102., 153. });
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(ColorPicker, SameNumberIsNoEdit) {
		show(uikit::ColorPickerTab::eRgb);
		picker->open(math::srgbToLinear(math::dvec3 { 127.6, 100.4, 50.2 } / 255.));
		const auto value = picker->value();

		for (const auto* const typed : { "128", "128.2" }) {
			SCOPED_TRACE(typed);
			enter(0u, typed);
			EXPECT_TRUE(sent.empty());
			expectEqual(picker->value(), value);
			EXPECT_EQ(picker->number(0u)->value(), 128.);
		}

		// Only the typed channel is replaced
		enter(0u, "129");
		ASSERT_FALSE(sent.empty());
		EXPECT_EQ(picker->value().x, math::srgbToLinear(math::dvec3 { 129. / 255. }).x);
		EXPECT_EQ(picker->value().y, value.y);
		EXPECT_EQ(picker->value().z, value.z);
	}

	TEST_F(ColorPicker, TypedNumbersOfHsvKeepTheOthers) {
		show(uikit::ColorPickerTab::eHsv);
		picker->open(colorOf(0xBF8F60u));
		const auto value = picker->value();

		enter(0u, "30");
		EXPECT_TRUE(sent.empty());
		expectEqual(picker->value(), value);

		enter(2u, "0");
		expectEqual(picker->value(), { 0., 0., 0. });
		// V alone keeps the tint
		expectNumbers(*picker, { 30., 50., 0. });

		enter(2u, "75");
		expectNear(picker->value(), value, 1e-2);

		// Dimmed, the channels keep their linear ratios, which a new HSV colour would not
		enter(2u, "10");
		expectNear(picker->value(), *math::tintOf(value) * math::srgbToLinear(0.1), 1e-9);
		enter(2u, "75");
		enter(0u, "210");
		expectNumbers(*picker, { 210., 50., 75. });
	}

	TEST_F(ColorPicker, RecentPicksItsTint) {
		show(uikit::ColorPickerTab::eHsv);
		picker->open({ 0., 0., 0. });
		recent->add(colorOf(0x336699u));
		tick(window);

		const auto swatch = picker->recents()[0u];
		ASSERT_TRUE(swatch->color().has_value());
		// RecentColors keeps the tint
		const auto tint = math::tintOf(colorOf(0x336699u));
		expectEqual(*swatch->color(), *tint);
		EXPECT_FALSE(picker->recents()[1u]->color().has_value());

		// On black no channel changes, the parts still get the tint
		swatch->onPick(*swatch->color());
		EXPECT_EQ(sent.size(), 1u);
		expectNumbers(*picker, { 210., 64., 0. });

		// The value of the colour stays
		picker->open({ 1., 1., 1. });
		sent.clear();
		swatch->onPick(*swatch->color());
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.front().phase, InputChangePhase::eLive);
		expectNear(picker->value(), *tint, 1e-6);
	}

	TEST_F(ColorPicker, RecentPicksTheShownColour) {
		picker->open({ 1., 1., 1. });
		recent->add(colorOf(0x336699u));
		tick(window);
		const auto swatch = picker->recents()[0u];

		// The list moves on before the swatches do
		recent->add(colorOf(0x993333u));
		swatch->onPick(*swatch->color());
		expectNear(picker->value(), *math::tintOf(colorOf(0x336699u)), 1e-6);
	}

	TEST_F(ColorPicker, OpenDropsTypedText) {
		for (const auto tab : { uikit::ColorPickerTab::eRgb, uikit::ColorPickerTab::eHsv }) {
			SCOPED_TRACE(static_cast<s32>(tab));
			show(tab);
			picker->open(colorOf(0xBF8F60u));
			sent.clear();

			router.blur(window);
			router.focus(window, picker->number(0u));
			::hg::discard = text("20");

			const auto next = colorOf(0x336699u) * 0.99;
			picker->open(next);
			tick(window);

			EXPECT_TRUE(sent.empty());
			expectEqual(picker->value(), next);
			EXPECT_EQ(
				picker->number(0u)->valueText()->getText(),
				uikit::numberText(picker->number(0u)->value(), uikit::InputFloatPrecision::eF64)
			);
		}
	}

	TEST_F(ColorPicker, OpenDuringANumberScrubSendsNothing) {
		for (const auto tab : { uikit::ColorPickerTab::eRgb, uikit::ColorPickerTab::eHsv }) {
			SCOPED_TRACE(static_cast<s32>(tab));
			show(tab);
			picker->open(colorOf(0xBF8F60u));
			picker->number(1u)->scrubBy(20.F, 0u);
			ASSERT_TRUE(picker->number(1u)->isScrubbing());
			sent.clear();

			const auto next = colorOf(0x336699u) * 0.99;
			picker->open(next);

			EXPECT_TRUE(sent.empty());
			EXPECT_FALSE(picker->number(1u)->isScrubbing());
			expectEqual(picker->value(), next);
		}
	}

	TEST_F(ColorPicker, TabChangeCommitsTypedText) {
		show(uikit::ColorPickerTab::eRgb);
		picker->open(colorOf(0xBF8F60u));
		router.focus(window, picker->number(0u));
		::hg::discard = text("20");

		show(uikit::ColorPickerTab::eHsv);

		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.front().phase, InputChangePhase::eLive);
		EXPECT_EQ(picker->value().x, math::srgbToLinear(math::dvec3 { 20. / 255. }).x);
	}

	TEST_F(ColorPicker, DropInsideANumberChangeIsSafe) {
		for (const auto byTab : { false, true }) {
			SCOPED_TRACE(byTab);
			picker = makeColorPicker({ .recent = recent, .tooltips = tooltips });
			::hg::discard = picker->onInputChange(
				[this](ref<const InputChangeEvent>) {
					provider->setChild(make_sptr<uikit::VerticalLayout>());
					picker.reset();
					return EventResponse::eConsumed;
				}
			);
			provider->setChild(picker);
			runBindings();
			show(uikit::ColorPickerTab::eRgb);
			const auto weak = wptr<uikit::ColorPicker> { picker };

			router.focus(window, picker->number(0u));
			::hg::discard = text("20");
			if (byTab) {
				picker->setTab(uikit::ColorPickerTab::eHsv);

			} else {
				tap(key_code::enter);
			}

			EXPECT_TRUE(weak.expired());
		}
	}

	TEST_F(ColorPicker, CancelWithoutChangeSendsNothing) {
		// On black the area stays where it is, and a Kelvin pick changes the tint alone
		picker->open({ 0., 0., 0. });
		picker->area()->onMove(picker->area()->areaPosition(), InputChangePhase::eLive);
		picker->area()->onMove(picker->area()->areaPosition(), InputChangePhase::eCancel);
		EXPECT_TRUE(sent.empty());

		picker->bar()->onMove(0u, 0.9, InputChangePhase::eLive);
		picker->bar()->onMove(0u, 0.9, InputChangePhase::eCancel);
		EXPECT_EQ(sent.size(), 2u);
	}

	TEST_F(ColorPicker, ChannelsOutsideTheRange) {
		show(uikit::ColorPickerTab::eRgb);

		const auto cases = std::array {
			std::pair { 2., "345" },
			std::pair { -0.1, "-329" },
			std::pair { -0.001, "-3" },
			std::pair { -1e-5, "0" }
		};
		for (const auto& [channel, shown] : cases) {
			SCOPED_TRACE(channel);
			picker->open({ channel, 0.25, 0.5 });
			tick(window);

			EXPECT_EQ(picker->number(0u)->valueText()->getText(), shown);
			EXPECT_EQ(picker->number(1u)->valueText()->getText(), "137");
			EXPECT_EQ(picker->number(2u)->valueText()->getText(), "188");

			enter(1u, "10");
			EXPECT_EQ(picker->value().x, channel);
			EXPECT_EQ(picker->value().y, math::srgbToLinear(math::dvec3 { 10. / 255. }).x);
			EXPECT_EQ(picker->value().z, 0.5);
		}
	}

	TEST_F(ColorPicker, SwatchShowsBeforeAndNow) {
		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		picker->open({ nan, 0.25, 0.5 });
		ASSERT_TRUE(picker->before()->color().has_value());
		expectEqual(*picker->before()->color(), { 0., 0.25, 0.5 });

		picker->open(colorOf(0xBF8F60u));
		const auto value = picker->value();
		expectEqual(*picker->before()->color(), value);
		expectEqual(*picker->now()->color(), value);

		picker->area()->onMove({ 0.25, 0.5 }, InputChangePhase::eCommit);

		ASSERT_NE(picker->value(), value);
		expectEqual(*picker->before()->color(), value);
		expectEqual(*picker->now()->color(), picker->value());
	}

	TEST_F(ColorPicker, TabsKeepOneHeight) {
		auto theme = pickerTheme(12.F);
		theme.addComponentStyle(UikitComponentNames::colorPickerPage, sized(200.F, 180.F));
		useTheme(::hg::move(theme));
		provider->cascadeContextChange(false);
		runBindings();

		// The footer is below the page
		const auto top = picker->before()->getLayoutState().layoutOffset.y;
		for (const auto tab : { uikit::ColorPickerTab::eRgb, uikit::ColorPickerTab::eHsv }) {
			show(tab);
			runBindings();
			EXPECT_EQ(picker->before()->getLayoutState().layoutOffset.y, top);
		}
	}

	TEST_F(ColorPicker, TabOrder) {
		recent->add(colorOf(0x336699u));
		show(uikit::ColorPickerTab::eHsv);
		runBindings();

		router.focus(window, picker->area());
		const auto stops = std::array {
			sptr<Widget> { picker->bar()->handle(0u) },
			sptr<Widget> { picker->number(0u) },
			sptr<Widget> { picker->number(1u) },
			sptr<Widget> { picker->number(2u) },
			sptr<Widget> { picker->recents()[0u] }
		};
		for (const auto& stop : stops) {
			tap(key_code::tab);
			EXPECT_TRUE(isFocused(stop));
		}

		// Past the empty recent colours and the eyedropper, over the tabs to the area again
		tap(key_code::tab);
		tap(key_code::tab);
		EXPECT_TRUE(isFocused(picker->area()));
	}

	TEST_F(ColorPicker, HiddenPageTakesNoFocus) {
		show(uikit::ColorPickerTab::eRgb);
		runBindings();
		const auto hidden = std::array {
			picker->entry(),
			sptr<Widget> { picker->number(0u) }
		};
		show(uikit::ColorPickerTab::eHsv);
		runBindings();

		router.focus(window, picker->area());
		for (auto i = 0; i < 16; ++i) {
			tap(key_code::tab);
			for (const auto& widget : hidden) {
				EXPECT_FALSE(isFocused(widget));
			}
		}
	}

	TEST_F(ColorPicker, EyedropperSaysWhy) {
		const auto button = findWidget(
			picker,
			[](ref<const sptr<Widget>> widget_) { return Cast<uikit::ActionButton>(widget_) != nullptr; }
		);
		ASSERT_NE(button, nullptr);
		EXPECT_FALSE(Cast<uikit::ActionButton>(button)->isEnabled());

		const auto& layout = button->getLayoutState();
		::hg::discard = move(layout.layoutOffset.x + 5.F, layout.layoutOffset.y + 5.F);
		const auto start = std::chrono::steady_clock::time_point {} + std::chrono::seconds { 1000 };
		tooltips->tick(start);
		tooltips->tick(start + std::chrono::milliseconds { 500 });
		ASSERT_TRUE(tooltips->isOpen());

		const auto reason = findWidget(
			window,
			[](ref<const sptr<Widget>> widget_) {
				const auto text = Cast<uikit::Text>(widget_);
				return text != nullptr && text->getText() == "Not available yet.";
			}
		);
		EXPECT_NE(reason, nullptr);
	}
}
