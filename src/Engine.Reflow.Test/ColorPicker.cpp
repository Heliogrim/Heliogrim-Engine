#include "pch.h"

/**/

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

			[[nodiscard]] sptr<uikit::SliderTrack> sliderTrack() const override {
				return picker->bar();
			}

			[[nodiscard]] static theming::Theme pickerTheme(const f32 areaHandle_) {
				auto theme = theming::Theme {};
				theme.addComponentStyle(UikitComponentNames::colorArea, sized(100.F, 100.F));
				theme.addComponentStyle(UikitComponentNames::colorAreaHandle, sized(areaHandle_, areaHandle_));
				theme.addComponentStyle(UikitComponentNames::colorBarTrack, sized(112.F, 28.F));
				theme.addComponentStyle(UikitComponentNames::colorBarHandle, handleStyle());
				return theme;
			}

			void TearDown() override {
				TestWindowManager::uninstall(window);
				SliderFixture::TearDown();
			}

			void SetUp() override {
				SliderFixture::SetUp();
				// A hidden page moves the focus out, which asks for the window manager
				TestWindowManager::install(window);

				picker = makeColorPicker();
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
			eArea
		};

		for (const auto part : { Part::eKelvinBar, Part::eHueBar, Part::eArea }) {
			SCOPED_TRACE(static_cast<s32>(part));

			show(part == Part::eHueBar ? uikit::ColorPickerTab::eHsv : uikit::ColorPickerTab::eTemperature);
			picker->open(colorOf(0xFFE1BDu));
			sent.clear();

			const auto value = picker->value();
			const auto area = picker->area()->areaPosition();
			// The handle of the Kelvin bar follows the tint
			const auto bar = picker->bar()->position(0u);

			if (part == Part::eArea) {
				mouseAt(inArea(20, 20), true);
				moveTo(inArea(70, 60));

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
			EXPECT_EQ(picker->area()->areaPosition(), area);
			EXPECT_EQ(picker->bar()->position(0u), bar);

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
		const auto tabs = Cast<uikit::SegmentGroup>(picker->entry());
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
}
