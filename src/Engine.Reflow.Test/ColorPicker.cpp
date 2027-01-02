#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Organism/Tooltip/TooltipService.hpp>

#include "SliderFixture.hpp"
#include "TestWindowManager.hpp"
#include "WidgetTestKit.hpp"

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
				theme.addComponentStyle(UikitComponentNames::fieldRowMessage, sized(40.F, 12.F));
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
						// A test may drop the picker in an event
						sent.emplace_back(Sent { picker != nullptr ? picker->value() : math::dvec3 {}, event_.phase });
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

			// Text which the input method has not committed yet
			void compose(const StringView text_) {
				router.route(window, ::hg::engine::input::event::TextInputEvent { String { text_ }, true });
			}

			// Presses the number of the hue and moves past the threshold of a scrub
			void scrubHue() {
				const auto centre = centreOf(picker->number(0u));
				const auto at = std::pair { static_cast<s32>(centre.x), static_cast<s32>(centre.y) };
				mouseAt(at, true);
				moveTo({ at.first + 30, at.second });
			}

			// A focus anew selects all, so the text replaces what the field shows
			void type(ref<const sptr<Widget>> field_, const StringView text_) {
				router.blur(window);
				router.focus(window, field_);
				::hg::discard = text(text_);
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

		[[nodiscard]] bool showsText(ref<const sptr<Widget>> root_, const StringView text_) {
			return textIn(root_, text_) != nullptr;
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
				const auto centre = centreOf(target);
				const auto at = std::pair { static_cast<s32>(centre.x), static_cast<s32>(centre.y) };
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
		const auto root = picker->children()->front()->children()->front();
		const auto column = (*root->children())[1];
		const auto inset = column->children()->front();
		const auto tabs = Cast<uikit::SegmentGroup>(inset->children()->front());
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

		then = [this, weak](const InputChangePhase) {
			provider->setChild(make_sptr<uikit::VerticalLayout>());
			picker.reset();
			EXPECT_FALSE(weak.expired());
		};
		// Without the router, which holds the path of an event itself
		auto* const raw = picker->area().get();
		raw->invokeOnMouseButtonDown(
			MouseEvent { math::ivec2 { at.first, at.second }, ::hg::engine::input::mouse::left, 0u, true }
		);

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
			sent.clear();
			enter(0u, typed);
			// Enter closes the picker, the number itself sends nothing
			ASSERT_EQ(sent.size(), 1u);
			EXPECT_EQ(sent[0].phase, InputChangePhase::eCommit);
			expectEqual(picker->value(), value);
			EXPECT_EQ(picker->number(0u)->value(), 128.);
		}

		// Only the typed channel is replaced
		sent.clear();
		enter(0u, "129");
		ASSERT_EQ(sent.size(), 2u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eLive);
		EXPECT_EQ(picker->value().x, math::srgbToLinear(math::dvec3 { 129. / 255. }).x);
		EXPECT_EQ(picker->value().y, value.y);
		EXPECT_EQ(picker->value().z, value.z);
	}

	TEST_F(ColorPicker, TypedNumbersOfHsvKeepTheOthers) {
		show(uikit::ColorPickerTab::eHsv);
		picker->open(colorOf(0xBF8F60u));
		const auto value = picker->value();

		enter(0u, "30");
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eCommit);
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
			auto weak = wptr<uikit::ColorPicker> { picker };
			::hg::discard = picker->onInputChange(
				[this, &weak](ref<const InputChangeEvent>) {
					provider->setChild(make_sptr<uikit::VerticalLayout>());
					picker.reset();
					EXPECT_FALSE(weak.expired());
					return EventResponse::eConsumed;
				}
			);
			provider->setChild(picker);
			runBindings();
			show(uikit::ColorPickerTab::eRgb);

			router.focus(window, picker->number(0u));
			::hg::discard = text("20");
			if (byTab) {
				picker->setTab(uikit::ColorPickerTab::eHsv);

			} else {
				// Only the field is held, the router would hold the picker too
				const auto field = picker->number(0u);
				field->invokeOnKeyDown(KeyboardEvent { key_code::enter, true, 0u });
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
			sptr<Widget> { picker->hexField() },
			sptr<Widget> { picker->kelvinField() },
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
		const auto buttons = allOf<uikit::ActionButton>(picker);
		ASSERT_FALSE(buttons.empty());
		const auto& button = buttons.front();
		EXPECT_FALSE(button->isEnabled());

		const auto& layout = button->getLayoutState();
		::hg::discard = move(layout.layoutOffset.x + 5.F, layout.layoutOffset.y + 5.F);
		const auto start = std::chrono::steady_clock::time_point {} + std::chrono::seconds { 1000 };
		tooltips->tick(start);
		tooltips->tick(start + std::chrono::milliseconds { 500 });
		ASSERT_TRUE(tooltips->isOpen());

		EXPECT_TRUE(showsText(window, "Not available yet."));
	}

	TEST_F(ColorPicker, SameTextIsNoEdit) {
		picker->open(math::kelvinToLinear(5600.));
		const auto shown = picker->value();
		EXPECT_EQ(picker->hexField()->value(), "#FFEEE4");
		EXPECT_EQ(picker->kelvinField()->value(), "5600 K");

		for (const auto text_ : { "#FFEEE4", "ffeee4" }) {
			SCOPED_TRACE(text_);
			type(picker->hexField(), text_);
			tap(key_code::enter);
			expectEqual(picker->value(), shown);
			EXPECT_EQ(picker->hexField()->value(), "#FFEEE4");
		}

		// Shown rounded to 10 K
		picker->open(math::kelvinToLinear(5603.));
		const auto near = picker->value();
		for (const auto text_ : { "5600 K", "5600" }) {
			SCOPED_TRACE(text_);
			type(picker->kelvinField(), text_);
			tap(key_code::enter);
			expectEqual(picker->value(), near);
			EXPECT_EQ(picker->kelvinField()->value(), "5600 K");
		}

		for (const auto& event : sent) {
			EXPECT_EQ(event.phase, InputChangePhase::eCommit);
		}
	}

	TEST_F(ColorPicker, EmptyKelvinFieldNamesItself) {
		picker->open(math::kelvinToLinear(5600.));
		tick(window);
		EXPECT_FALSE(showsText(window, "Kelvin"));

		// Blue has no temperature, and the name is no value
		picker->open(colorOf(0x0000FFu));
		tick(window);
		EXPECT_TRUE(showsText(window, "Kelvin"));
		router.focus(window, picker->kelvinField());
		tap(key_code::enter);
		EXPECT_EQ(picker->kelvinField()->value(), "");
		EXPECT_EQ(picker->kelvinField()->message(), "");
	}

	TEST_F(ColorPicker, TypedKelvinReadsTheSame) {
		// Blue has no temperature, and no text is no edit there
		picker->open(colorOf(0x0000FFu));
		EXPECT_EQ(picker->kelvinField()->value(), "");
		router.focus(window, picker->kelvinField());
		tap(key_code::enter);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eCommit);
		EXPECT_EQ(picker->kelvinField()->message(), "");

		// A half grey, as the temperature keeps the brightness
		picker->open({ 0.5, 0.5, 0.5 });
		sent.clear();
		type(picker->kelvinField(), "5600");
		tap(key_code::enter);
		const auto expected = math::kelvinToLinear(5600.);
		expectNear(picker->value(), { 0.5 * expected.x, 0.5 * expected.y, 0.5 * expected.z }, 1e-12);
		EXPECT_EQ(picker->kelvinField()->value(), "5600 K");
		EXPECT_EQ(picker->hexField()->value(), math::formatHexColor(math::linearToSrgb(picker->value())));

		for (const auto* const typed : { "3000 K", "3000k", " 3000 " }) {
			SCOPED_TRACE(typed);
			picker->open({ 1., 1., 1. });
			type(picker->kelvinField(), typed);
			tap(key_code::enter);
			expectNear(picker->value(), math::kelvinToLinear(3000.), 1e-12);
			EXPECT_EQ(picker->kelvinField()->value(), "3000 K");
		}

		type(picker->hexField(), "336699");
		tap(key_code::enter);
		EXPECT_EQ(picker->hexField()->value(), "#336699");
		EXPECT_EQ(picker->kelvinField()->value(), "");

		// Hex takes the rest of the row
		const auto hex = picker->hexField()->getLayoutState().layoutOffset.x;
		EXPECT_GT(picker->kelvinField()->getLayoutState().layoutOffset.x - hex, 100.F);
	}

	TEST_F(ColorPicker, EnterWithInvalidHexStays) {
		constexpr auto cases = std::array {
			std::pair { true, "zz" },
			std::pair { false, "1000" },
			std::pair { false, "10001 K" },
			std::pair { false, "nan" }
		};
		for (const auto& [hex, typed] : cases) {
			SCOPED_TRACE(typed);
			picker->open(math::kelvinToLinear(5600.));
			const auto shown = picker->value();
			const auto field = hex ? picker->hexField() : picker->kelvinField();

			type(field, typed);
			tap(key_code::enter);

			EXPECT_TRUE(sent.empty());
			expectEqual(picker->value(), shown);
			EXPECT_TRUE(isFocused(field));
			EXPECT_TRUE(
				field->message().starts_with(
					hex ? "Not a color, for example #FFE1BD." : "Must be between 1900 and 10000 K."
				)
			);
		}
	}

	TEST_F(ColorPicker, EnterStaysForRefusedTextWhichLostTheFocus) {
		type(picker->hexField(), "zz");
		tap(key_code::tab);
		tap(key_code::enter);
		EXPECT_TRUE(sent.empty());
		EXPECT_NE(picker->hexField()->message(), "");

		// A later field which commits does not outweigh it
		type(picker->kelvinField(), "zz");
		type(picker->kelvinField(), "5000");
		router.blur(window);
		type(picker->hexField(), "zz");
		router.blur(window);
		type(picker->kelvinField(), "3000");
		sent.clear();
		tap(key_code::enter);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eLive);

		sent.clear();
		type(picker->hexField(), "336699");
		tap(key_code::enter);
		ASSERT_EQ(sent.size(), 2u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eLive);
		EXPECT_EQ(sent[1].phase, InputChangePhase::eCommit);
	}

	TEST_F(ColorPicker, EnterAfterATabChangeIgnoresRefusedTextOfTheOldPage) {
		for (const auto click : { true, false }) {
			SCOPED_TRACE(click);
			show(uikit::ColorPickerTab::eRgb);
			const auto red = picker->number(0u);
			type(red, "999");
			EXPECT_TRUE(red->isDirty());

			const auto groups = allOf<uikit::SegmentGroup>(picker);
			ASSERT_FALSE(groups.empty());
			const auto& group = groups.front();
			if (click) {
				// The third of three segments
				const auto& layout = group->getLayoutState();
				const auto at = std::pair {
					static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x * 5.F / 6.F),
					static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F)
				};
				mouseAt(at, true);
				mouseAt(at, false);

			} else {
				router.focus(window, group);
				tap(key_code::right);
			}
			runBindings();
			ASSERT_EQ(picker->tab(), uikit::ColorPickerTab::eHsv);

			sent.clear();
			tap(key_code::enter);
			ASSERT_EQ(sent.size(), 1u);
			EXPECT_EQ(sent[0].phase, InputChangePhase::eCommit);
		}
	}

	TEST_F(ColorPicker, EnterLeavesACompositionAndAScrubAlone) {
		router.focus(window, picker->hexField());
		compose("12");
		EXPECT_TRUE(picker->isEditing());
		tap(key_code::enter);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);

		picker->open(math::kelvinToLinear(5600.));
		show(uikit::ColorPickerTab::eHsv);
		scrubHue();
		EXPECT_TRUE(picker->isEditing());
		tap(key_code::enter);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
		mouseAt({ 0, 0 }, false);
	}

	TEST_F(ColorPicker, AListenerMayDropThePicker) {
		for (const auto enters : { true, false }) {
			SCOPED_TRACE(enters);
			if (picker == nullptr) {
				SetUp();
			}

			const auto weak = wptr<uikit::ColorPicker> { picker };
			type(picker->hexField(), "336699");
			sent.clear();
			then = [this, weak](const InputChangePhase phase_) {
				if (phase_ == InputChangePhase::eLive) {
					provider->setChild(uikit::makeInputText());
					picker.reset();
					EXPECT_FALSE(weak.expired());
				}
			};
			if (enters) {
				tap(key_code::enter);
				ASSERT_EQ(sent.size(), 2u);
				EXPECT_EQ(sent[1].phase, InputChangePhase::eCommit);

			} else {
				router.blur(window);
				ASSERT_EQ(sent.size(), 1u);
			}
			EXPECT_EQ(picker, nullptr);
			EXPECT_TRUE(weak.expired());
			then = nullptr;
		}
	}

	TEST_F(ColorPicker, AListenerOfATakenTextMayDropThePicker) {
		const auto weak = wptr<uikit::ColorPicker> { picker };
		mouseAt(inArea(50, 25), true);
		type(picker->hexField(), "336699");
		sent.clear();
		then = [this, weak](const InputChangePhase) {
			then = nullptr;
			provider->setChild(make_sptr<uikit::VerticalLayout>());
			picker.reset();
			EXPECT_FALSE(weak.expired());
		};

		auto* const raw = picker.get();
		raw->invokeOnPreviewMouseButtonDown(
			MouseEvent { math::ivec2 {}, ::hg::engine::input::mouse::left, 0u, true }
		);

		EXPECT_EQ(picker, nullptr);
		EXPECT_TRUE(weak.expired());
	}

	TEST_F(ColorPicker, ATypedMinusZeroIsShownWithoutTheSign) {
		show(uikit::ColorPickerTab::eHsv);
		picker->open(colorOf(0xBF8F60u));
		enter(1u, "-0");
		picker->bar()->onMove(0u, 0.1, InputChangePhase::eCommit);

		EXPECT_FALSE(std::signbit(picker->number(1u)->value()));
	}

	TEST_F(ColorPicker, ARightPressKeepsTheTypedTextOpen) {
		mouseAt(inArea(50, 25), true);
		type(picker->hexField(), "336699");
		sent.clear();

		::hg::discard = picker->invokeOnPreviewMouseButtonDown(MouseEvent { math::ivec2 {}, 2u, 0u, true });

		EXPECT_TRUE(sent.empty());
	}

	TEST_F(ColorPicker, EnterAppliesTypedTextFirst) {
		type(picker->hexField(), "336699");
		tap(key_code::enter);
		ASSERT_EQ(sent.size(), 2u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eLive);
		EXPECT_EQ(sent[1].phase, InputChangePhase::eCommit);
		expectNear(picker->value(), math::srgbToLinear(math::dvec3 { 0.2, 0.4, 0.6 }), 1e-12);
		expectEqual(sent[1].value, picker->value());

		// Tab and blur only apply
		sent.clear();
		type(picker->hexField(), "112233");
		tap(key_code::tab);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eLive);

		sent.clear();
		type(picker->kelvinField(), "3000");
		router.blur(window);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eLive);
	}

	TEST_F(ColorPicker, EnterOnATabCommits) {
		const auto groups = allOf<uikit::SegmentGroup>(picker);
		ASSERT_FALSE(groups.empty());
		const auto& group = groups.front();
		const auto widgets = allOf<Widget>(group);
		const auto found = std::ranges::find_if(widgets, [](ref<const sptr<Widget>> it_) { return it_->isFocusable(); });
		ASSERT_NE(found, widgets.end());
		const auto& stop = *found;

		for (const auto enter : { key_code::enter, key_code::kpEnter }) {
			SCOPED_TRACE(static_cast<s32>(enter));
			sent.clear();
			router.focus(window, stop);
			tap(enter);
			EXPECT_EQ(sent.size(), 1u);
			if (not sent.empty()) {
				EXPECT_EQ(sent[0].phase, InputChangePhase::eCommit);
			}
		}
	}

	TEST_F(ColorPicker, EnterOnARecentPicks) {
		recent->add(colorOf(0x336699u));
		picker->open({ 1., 1., 1. });

		router.focus(window, picker->recents()[0u]);
		tap(key_code::enter);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eLive);
		expectNear(picker->value(), *math::tintOf(colorOf(0x336699u)), 1e-12);
	}

	TEST_F(ColorPicker, EscTakesOneLayer) {
		enum class Case {
			eDragged,
			ePressed,
			eTyped,
			eUntouched,
			eComposed,
			eScrubbed
		};

		for (const auto layer : {
			Case::eDragged,
			Case::ePressed,
			Case::eTyped,
			Case::eUntouched,
			Case::eComposed,
			Case::eScrubbed
		}) {
			SCOPED_TRACE(static_cast<s32>(layer));
			picker->open(math::kelvinToLinear(5600.));
			runBindings();
			const auto at = std::pair { barX(picker->bar()->position(0u)), barY() };
			if (layer == Case::eDragged || layer == Case::ePressed) {
				mouseAt(at, true);
				if (layer == Case::eDragged) {
					moveTo({ at.first + 30, at.second });
				}

			} else if (layer == Case::eScrubbed) {
				show(uikit::ColorPickerTab::eHsv);
				scrubHue();

			} else {
				router.blur(window);
				router.focus(window, picker->hexField());
				if (layer == Case::eTyped) {
					::hg::discard = text("12");

				} else if (layer == Case::eComposed) {
					compose("12");
				}
			}
			EXPECT_EQ(picker->isEditing(), layer != Case::eUntouched);
			sent.clear();

			tap(key_code::escape);

			const auto cancels = std::ranges::count(sent, InputChangePhase::eCancel, &Sent::phase);
			EXPECT_EQ(cancels, layer == Case::eUntouched ? 1 : 0);
			// The field took back what was typed
			EXPECT_FALSE(picker->hexField()->isDirty());
			EXPECT_EQ(picker->hexField()->value(), "#FFEEE4");
			if (layer == Case::eDragged || layer == Case::ePressed) {
				mouseAt(at, false);
			}
		}
	}

	TEST_F(ColorPicker, EnterUnderAHeldHandleStays) {
		picker->open(math::kelvinToLinear(5600.));
		const auto at = std::pair { barX(picker->bar()->position(0u)), barY() };

		mouseAt(at, true);
		tap(key_code::enter);
		EXPECT_TRUE(sent.empty());

		mouseAt(at, false);
		sent.clear();
		tap(key_code::enter);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent[0].phase, InputChangePhase::eCommit);
	}

	TEST_F(ColorPicker, SettleDropsTheDragAndKeepsTheText) {
		picker->open(math::kelvinToLinear(5600.));
		const auto shown = picker->value();
		const auto at = std::pair { barX(picker->bar()->position(0u)), barY() };
		EXPECT_FALSE(picker->isEditing());

		mouseAt(at, true);
		EXPECT_TRUE(picker->isEditing());
		moveTo({ at.first + 30, at.second });
		picker->settleEdit();
		EXPECT_FALSE(picker->isEditing());
		expectEqual(picker->value(), shown);
		mouseAt(at, false);

		type(picker->hexField(), "336699");
		EXPECT_TRUE(picker->isEditing());
		picker->settleEdit();
		EXPECT_FALSE(picker->isEditing());
		expectNear(picker->value(), colorOf(0x336699u), 1e-12);

		type(picker->kelvinField(), "7");
		picker->settleEdit();
		EXPECT_FALSE(picker->isEditing());
		EXPECT_EQ(picker->kelvinField()->message(), "");
	}

	TEST_F(ColorPicker, TypedTextGoesWithATabAndNotIntoAnOpen) {
		type(picker->hexField(), "336699");
		show(uikit::ColorPickerTab::eHsv);
		expectNear(picker->value(), colorOf(0x336699u), 1e-12);

		type(picker->hexField(), "112233");
		sent.clear();
		picker->open({ 1., 1., 1. });
		router.blur(window);
		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(picker->hexField()->value(), "#FFFFFF");
		EXPECT_EQ(picker->hexField()->valueText()->getText(), "#FFFFFF");
	}

	TEST_F(ColorPicker, FreeSpaceKeepsTheFocus) {
		// Right of the area, which is narrower than the picker
		const auto free = inArea(200, 50);

		router.focus(window, picker->kelvinField());
		mouseAt(free, true);
		mouseAt(free, false);
		EXPECT_TRUE(isFocused(picker->kelvinField()));

		type(picker->hexField(), "12");
		mouseAt(free, true);
		mouseAt(free, false);
		EXPECT_TRUE(isFocused(picker->hexField()));
		EXPECT_TRUE(picker->hexField()->isDirty());
		EXPECT_EQ(picker->hexField()->valueText()->getText(), "12");
		EXPECT_TRUE(sent.empty());

		router.blur(window);
		mouseAt(free, true);
		mouseAt(free, false);
		EXPECT_TRUE(isFocused(picker->entry()));
	}

	TEST_F(ColorPicker, PressOnAPartTakesTheTypedTextFirst) {
		enum class Case {
			eHexArea,
			eHexBar,
			eRedGreenTrack,
			eRedGreenHandle,
			eGreenGreenTrack,
			eRefusedHexArea,
			eKelvinArea
		};

		struct Shown {
			Vector<Sent> sent;
			math::dvec3 value;
			math::dvec2 area;
			f64 bar;
			math::dvec3 numbers;
			String hex;
			String kelvin;
		};

		for (const auto part : {
			Case::eHexArea,
			Case::eHexBar,
			Case::eRedGreenTrack,
			Case::eRedGreenHandle,
			Case::eGreenGreenTrack,
			Case::eRefusedHexArea,
			Case::eKelvinArea
		}) {
			SCOPED_TRACE(static_cast<s32>(part));
			const auto rgb = part == Case::eRedGreenTrack || part == Case::eRedGreenHandle ||
				part == Case::eGreenGreenTrack;
			show(rgb ? uikit::ColorPickerTab::eRgb : uikit::ColorPickerTab::eTemperature);

			// The reference blurs before the press, so the typed text is taken first for sure
			const auto run = [&](const bool blurFirst_) {
				router.blur(window);
				picker->open(colorOf(0xBF8F60u));
				tick(window);

				const auto field = part == Case::eKelvinArea ? sptr<Widget> { picker->kelvinField() } :
					not rgb ? sptr<Widget> { picker->hexField() } :
					sptr<Widget> { picker->number(part == Case::eGreenGreenTrack ? 1u : 0u) };
				// SliderField drops the open text of its own number
				if (not blurFirst_ || part != Case::eGreenGreenTrack) {
					type(field, part == Case::eRefusedHexArea ? "zz" : part == Case::eKelvinArea ? "3000" :
						rgb ? "20" : "336699");
				}
				sent.clear();
				if (blurFirst_) {
					router.blur(window);
				}

				if (part == Case::eHexBar) {
					const auto at = std::pair { barX(0.8), barY() };
					mouseAt(at, true);
					mouseAt(at, false);

				} else if (not rgb) {
					mouseAt(inArea(20, 20), true);
					mouseAt(inArea(20, 20), false);

				} else {
					const auto tracks = allOf<uikit::SliderTrack>(picker);
					if (tracks.size() < 2uz) {
						ADD_FAILURE() << "no green track";
						return Shown {};
					}

					const auto track = sptr<Widget> { tracks[1] };
					const auto handle = tracks[1]->handle(0u);
					const auto& layout = (part == Case::eRedGreenHandle ? sptr<Widget> { handle } : track)->getLayoutState();
					const auto at = std::pair {
						static_cast<s32>(
							layout.layoutOffset.x +
							layout.layoutSize.x * (part == Case::eRedGreenHandle ? 0.5F : 0.9F)
						),
						static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F)
					};
					mouseAt(at, true);
					if (part == Case::eRedGreenHandle) {
						moveTo({ at.first + 30, at.second });
						mouseAt({ at.first + 30, at.second }, false);

					} else {
						mouseAt(at, false);
					}
				}
				tick(window);

				return Shown {
					.sent = sent,
					.value = picker->value(),
					.area = picker->area() != nullptr ? picker->area()->areaPosition() : math::dvec2 {},
					.bar = picker->bar() != nullptr ? picker->bar()->position(0u) : 0.,
					.numbers = rgb ?
						math::dvec3 { picker->number(0u)->value(), picker->number(1u)->value(), picker->number(2u)->value() } :
						math::dvec3 {},
					.hex = String { picker->hexField()->valueText()->getText() },
					.kelvin = String { picker->kelvinField()->valueText()->getText() }
				};
			};

			const auto expected = run(true);
			const auto actual = run(false);

			const auto typed = part != Case::eGreenGreenTrack && part != Case::eRefusedHexArea;
			EXPECT_GE(expected.sent.size(), typed ? 2uz : 1uz);
			EXPECT_EQ(actual.sent.size(), expected.sent.size());
			for (auto i = 0uz; i < std::min(actual.sent.size(), expected.sent.size()); ++i) {
				SCOPED_TRACE(i);
				EXPECT_EQ(actual.sent[i].phase, expected.sent[i].phase);
				expectEqual(actual.sent[i].value, expected.sent[i].value);
			}
			expectEqual(actual.value, expected.value);
			EXPECT_EQ(actual.area, expected.area);
			EXPECT_EQ(actual.bar, expected.bar);
			expectEqual(actual.numbers, expected.numbers);
			EXPECT_EQ(actual.hex, expected.hex);
			EXPECT_EQ(actual.kelvin, expected.kelvin);
		}
	}

	TEST_F(ColorPicker, ListenerMayChangeThePickerInsideTheCommitOfAPress) {
		const auto next = colorOf(0x336699u);
		picker->open(next);
		mouseAt(inArea(20, 20), true);
		mouseAt(inArea(20, 20), false);
		const auto clicked = picker->value();

		picker->open(colorOf(0xBF8F60u));
		type(picker->hexField(), "112233");
		sent.clear();
		then = [this, &next](const InputChangePhase) {
			then = nullptr;
			picker->open(next);
		};
		mouseAt(inArea(20, 20), true);
		mouseAt(inArea(20, 20), false);
		expectEqual(picker->value(), clicked);

		type(picker->hexField(), "112233");
		sent.clear();
		const auto weak = wptr<uikit::ColorPicker> { picker };
		then = [this](const InputChangePhase) {
			then = nullptr;
			provider->setChild(uikit::makeInputText());
			picker.reset();
		};
		const auto at = inArea(20, 20);
		mouseAt(at, true);
		mouseAt(at, false);
		EXPECT_TRUE(weak.expired());
		EXPECT_EQ(sent.size(), 1uz);
	}

	TEST_F(ColorPicker, PressOnAPartMovesTheFocus) {
		enum class Part {
			eHex,
			eKelvin,
			eHue,
			eRedNumber,
			eBar,
			eArea,
			eRedTrack
		};

		constexpr auto parts = std::array {
			Part::eHex,
			Part::eKelvin,
			Part::eHue,
			Part::eRedNumber,
			Part::eBar,
			Part::eArea,
			Part::eRedTrack
		};

		for (const auto part : parts) {
			SCOPED_TRACE(static_cast<s32>(part));
			const auto rgb = part == Part::eRedNumber || part == Part::eRedTrack;
			show(
				rgb ? uikit::ColorPickerTab::eRgb :
				part == Part::eHue ? uikit::ColorPickerTab::eHsv :
				uikit::ColorPickerTab::eTemperature
			);
			runBindings();
			picker->open(colorOf(0x336699u));
			const auto fromHex = part == Part::eBar || part == Part::eArea || part == Part::eRedTrack;
			router.blur(window);
			router.focus(
				window,
				fromHex ? sptr<Widget> { picker->hexField() } :
				part == Part::eRedNumber ? picker->entry() :
				sptr<Widget> { picker->area() }
			);

			auto target = sptr<Widget> {};
			auto at = std::pair<s32, s32> {};
			const auto within = [](ref<const sptr<Widget>> widget_, const s32 x_, const s32 y_) {
				const auto offset = widget_->getLayoutState().layoutOffset;
				return std::pair { static_cast<s32>(offset.x) + x_, static_cast<s32>(offset.y) + y_ };
			};
			if (part == Part::eHex) {
				target = picker->hexField();
				at = within(target, 5, 10);

			} else if (part == Part::eKelvin) {
				target = picker->kelvinField();
				at = within(target, 20, 10);

			} else if (part == Part::eHue || part == Part::eRedNumber) {
				target = picker->number(0u);
				at = within(target, 20, 10);

			} else if (part == Part::eBar) {
				target = picker->bar()->handle(0u);
				at = { barX(0.8), barY() };

			} else if (part == Part::eArea) {
				target = picker->area();
				at = inArea(20, 20);

			} else {
				// The handle of the red slider is the entry of RGB, its track is around it
				target = picker->entry();
				const auto tracks = allOf<uikit::SliderTrack>(picker);
				const auto track = std::ranges::find_if(
					tracks,
					[&target](ref<const sptr<uikit::SliderTrack>> it_) { return sptr<Widget> { it_->handle(0u) } == target; }
				);
				ASSERT_NE(track, tracks.end());
				at = within(*track, 90, 14);
			}

			mouseAt(at, true);
			EXPECT_TRUE(isFocused(target));
			mouseAt(at, false);
			EXPECT_TRUE(isFocused(target));
		}
	}

	TEST_F(ColorPicker, FooterShowsTheFirstMessageOfItsFields) {
		show(uikit::ColorPickerTab::eHsv);
		const auto y = [this] {
			return picker->recents()[0u]->getLayoutState().layoutOffset.y;
		};
		const auto without = y();

		// Last in the order first, so each one takes the line from the one before
		const auto fields = std::array<sptr<Widget>, 4uz> {
			picker->number(1u),
			picker->number(0u),
			picker->kelvinField(),
			picker->hexField()
		};
		auto messages = std::array<String, 4uz> {};
		for (auto i = 0uz; i < fields.size(); ++i) {
			SCOPED_TRACE(i);
			type(fields[i], i < 2uz ? "1000" : "zz");
			router.blur(window);
			messages[i] = i < 2uz ?
				String { picker->number(i == 0uz ? 1u : 0u)->message() } :
				String { i == 2uz ? picker->kelvinField()->message() : picker->hexField()->message() };
			ASSERT_FALSE(messages[i].empty());
			// A message is not taken over during an event
			EXPECT_FALSE(showsText(picker, messages[i]));
			tick(window);
			EXPECT_TRUE(showsText(picker, messages[i]));
			EXPECT_GT(y(), without);
		}

		for (auto i = fields.size(); i > 0uz; --i) {
			SCOPED_TRACE(i - 1uz);
			EXPECT_TRUE(showsText(picker, messages[i - 1uz]));
			router.focus(window, fields[i - 1uz]);
			tap(key_code::escape);
			tick(window);
			EXPECT_FALSE(showsText(picker, messages[i - 1uz]));
		}
		EXPECT_EQ(y(), without);
	}

	TEST_F(ColorPicker, FooterMessageGoesWithTheRefusedText) {
		auto message = String {};
		const auto refuse = [this, &message] {
			type(picker->hexField(), "zz");
			router.blur(window);
			message = String { picker->hexField()->message() };
			tick(window);
			EXPECT_TRUE(showsText(picker, message));
		};

		refuse();
		type(picker->hexField(), "#336699");
		router.blur(window);
		tick(window);
		EXPECT_FALSE(showsText(picker, message));

		refuse();
		picker->open(colorOf(0x336699u));
		tick(window);
		EXPECT_FALSE(showsText(picker, message));

		// A page which is hidden has no say, the tab change drops what it refused
		show(uikit::ColorPickerTab::eHsv);
		type(picker->number(0u), "1000");
		router.blur(window);
		message = String { picker->number(0u)->message() };
		tick(window);
		EXPECT_TRUE(showsText(picker, message));
		show(uikit::ColorPickerTab::eRgb);
		EXPECT_FALSE(showsText(picker, message));
		show(uikit::ColorPickerTab::eHsv);
		EXPECT_FALSE(showsText(picker, message));

		// Refused while its page is hidden
		const auto hidden = picker->number(0u);
		picker->setTab(uikit::ColorPickerTab::eRgb);
		hidden->setEditText("1000");
		hidden->updateValueAndValidity(true, true);
		tick(window);
		ASSERT_FALSE(hidden->message().empty());
		EXPECT_FALSE(showsText(picker, String { hidden->message() }));
	}
}
