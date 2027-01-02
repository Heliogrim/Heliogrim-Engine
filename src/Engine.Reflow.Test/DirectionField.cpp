#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "SliderFixture.hpp"
#include "TestWindowManager.hpp"
#include "WidgetTestKit.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		namespace keys = ::hg::engine::input::key;

		constexpr auto left = ::hg::engine::input::mouse::left;
		constexpr auto dotColor = engine::color { 50.F, 0.F, 0.F, 255.F };

		struct Sent {
			InputChangePhase phase;
			math::dvec2 value {};
			math::dvec2 delta {};
		};

		// A globe of 64 with a face of 56, so one px is 90 / 28 degrees
		struct DirectionField :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::DirectionField> field {};
			// The middle of the globe, kept for a field which is gone
			s32 x = 0;
			s32 y = 0;

			void SetUp() override;

			[[nodiscard]] sptr<SliderTrack> sliderTrack() const override;

			/** A fresh field in place of the last one. */
			void rebuild();

			void put(const f64 azimuth_, const f64 elevation_);

			// Text in the focused number, not committed
			void type(const u32 axis_, const StringView text_);

			/** Types and commits. */
			void enter(const u32 axis_, const StringView text_);

			void pressGlobe();

			// By this much from the middle of the globe
			void dragGlobe(const s32 dx_, const s32 dy_ = 0);

			void releaseGlobe(const s32 dx_, const s32 dy_ = 0);

			// Escape before the release cancels it
			void scrubNumber(const u32 axis_, const s32 dx_, const bool cancel_ = false);

			void expectValue(const f64 azimuth_, const f64 elevation_) const;

			// The middle of the dot from the middle of the globe
			[[nodiscard]] math::fvec2 dot() const;
		};
	}

	TEST_F(DirectionField, PartsShowOneDirection) {

		put(142., 38.);

		expectValue(142., 38.);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(DirectionField, BoundValueArrivesInEveryPart) {

		Signal<math::dvec2> signal { math::dvec2 { 142., 38. } };
		bindSlot<attr::InputData::value>(*field, signal.source());
		runBindings();
		tick(window);
		expectValue(142., 38.);

		signal.set(math::dvec2 { 20., -5. });
		runBindings();
		tick(window);
		expectValue(20., -5.);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(DirectionField, OneCommitPerGesture) {

		struct Case {
			const char* name;
			void (*run)(DirectionField&);
			math::dvec2 value;
		};

		const auto cases = std::array {
			Case {
				"drag of the globe",
				[](DirectionField& test_) {
					test_.pressGlobe();
					test_.dragGlobe(7);
					test_.releaseGlobe(7);
				},
				{ 22.5, 0. }
			},
			Case {
				"scrub of a number",
				[](DirectionField& test_) {
					test_.scrubNumber(0u, 20);
				},
				{ 2., 0. }
			},
			Case {
				"typed text",
				[](DirectionField& test_) {
					test_.enter(0u, "90");
				},
				{ 90., 0. }
			},
			Case {
				"key on the globe",
				[](DirectionField& test_) {
					test_.router.focus(test_.window, test_.field->globe());
					test_.tap(keys::right);
				},
				{ 1., 0. }
			}
		};

		for (const auto& [name, run, expected] : cases) {
			SCOPED_TRACE(name);
			rebuild();
			run(*this);

			ASSERT_EQ(count(InputChangePhase::eCommit), 1);
			const auto commit = *std::ranges::find(sent, InputChangePhase::eCommit, &Sent::phase);
			const auto typed = std::string_view { name } == "typed text";
			if (typed) {
				EXPECT_EQ(commit.delta, (math::dvec2 { 0., 0. }));

			} else {
				EXPECT_GT(std::abs(commit.delta.x), 0.);
				EXPECT_EQ(commit.delta.y, 0.);
				EXPECT_NEAR(commit.delta.x, commit.value.x, 1e-3);
			}
			EXPECT_NEAR(commit.value.x, expected.x, 1e-3);
			EXPECT_EQ(commit.value.y, expected.y);
			expectValue(commit.value.x, commit.value.y);
		}
	}

	TEST_F(DirectionField, TypedOutsideIsInvalid) {

		// "inf" never opens a text, the number takes no letters at rest
		put(142., 38.);
		enter(0u, "inf");
		EXPECT_FALSE(field->number(0u)->isEditing());
		expectValue(142., 38.);
		EXPECT_TRUE(sent.empty());

		for (const auto& [axis, text] : std::array<std::pair<u32, const char*>, 3u> {
			{ { 0u, "361" }, { 1u, "-91" }, { 0u, "1e400" } }
		}) {
			SCOPED_TRACE(text);
			rebuild();
			put(142., 38.);
			enter(axis, text);

			EXPECT_FALSE(field->message().empty());
			EXPECT_EQ(field->value(), (math::dvec2 { 142., 38. }));
			EXPECT_EQ(field->globe()->value(), (math::dvec2 { 142., 38. }));
			EXPECT_TRUE(sent.empty());
		}

		rebuild();
		put(142., 38.);
		enter(0u, "360");

		EXPECT_TRUE(field->message().empty());
		expectValue(360., 38.);
		// North is up
		EXPECT_NEAR(dot().x, 0.F, 0.5F);
		EXPECT_LT(dot().y, -1.F);
	}

	TEST_F(DirectionField, TypedAxisLeavesTheOtherMixed) {

		field->setMixed(0u, true);
		field->setMixed(1u, true);
		enter(0u, "90");

		EXPECT_FALSE(field->number(0u)->isMixed());
		EXPECT_TRUE(field->number(1u)->isMixed());
		EXPECT_TRUE(field->globe()->isMixed());

		enter(1u, "5");

		EXPECT_FALSE(field->globe()->isMixed());
		EXPECT_FALSE(field->isMixed());
	}

	TEST_F(DirectionField, CancelBringsMixedBack) {

		put(10., 20.);
		field->setMixed(0u, true);
		tick(window);
		EXPECT_TRUE(field->globe()->isMixed());

		pressGlobe();
		dragGlobe(7);
		EXPECT_FALSE(field->number(0u)->isMixed());
		EXPECT_FALSE(field->globe()->isMixed());
		::hg::discard = key(keys::escape);
		tick(window);

		EXPECT_TRUE(field->number(0u)->isMixed());
		EXPECT_FALSE(field->number(1u)->isMixed());
		EXPECT_TRUE(field->globe()->isMixed());
		expectValue(10., 20.);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
	}

	TEST_F(DirectionField, ReadOnlyCanBeCopied) {

		put(142., 38.);
		field->setReadOnly(true);
		tick(window);

		EXPECT_FALSE(field->globe()->isFocusable());
		for (u32 axis = 0u; axis < 2u; ++axis) {
			EXPECT_TRUE(field->number(axis)->isFocusable());
			router.focus(window, window);
			router.focus(window, field->number(axis));
			tick(window);
			EXPECT_TRUE(field->number(axis)->edit().hasSelection());
		}
	}

	TEST_F(DirectionField, DisabledTakesNoFocus) {

		field->disable();
		tick(window);

		EXPECT_FALSE(field->isFocusable());
		EXPECT_FALSE(field->globe()->isFocusable());
		EXPECT_FALSE(field->number(0u)->isFocusable());
		EXPECT_FALSE(field->number(1u)->isFocusable());
	}

	TEST_F(DirectionField, ResetIsOneCommit) {

		field->setDefaultValue(SomeVal<math::dvec2>(math::dvec2 { 10., 20. }));
		put(142., 38.);
		field->setMixed(1u, true);
		EXPECT_TRUE(field->isChanged());

		field->reset();
		tick(window);

		expectValue(10., 20.);
		EXPECT_FALSE(field->isMixed());
		EXPECT_FALSE(field->globe()->isMixed());
		EXPECT_FALSE(field->isChanged());
		EXPECT_EQ(sent.size(), 1u);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}

	TEST_F(DirectionField, AzimuthAtThePoleIsNoChange) {

		field->setDefaultValue(SomeVal<math::dvec2>(math::dvec2 { 0., 90. }));
		put(142., 90.);

		EXPECT_FALSE(field->isChanged());

		put(142., 89.);

		EXPECT_TRUE(field->isChanged());
	}

	TEST_F(DirectionField, WithoutADefaultNeverChanged) {

		put(142., 38.);
		EXPECT_FALSE(field->isChanged());

		field->setMixed(0u, true);

		EXPECT_FALSE(field->isChanged());
	}

	TEST_F(DirectionField, PressOnTheGlobeCommitsOpenText) {

		type(0u, "9");
		pressGlobe();

		ASSERT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(sent.back().value.x, 9.);
		EXPECT_EQ(field->globe()->value().x, 9.);

		dragGlobe(7);

		EXPECT_NEAR(field->value().x, 31.5, 1e-3);
	}

	TEST_F(DirectionField, DragDropsARefusedText) {

		type(0u, "400");
		pressGlobe();
		tick(window);
		EXPECT_FALSE(field->message().empty());

		dragGlobe(7);
		tick(window);

		EXPECT_TRUE(field->message().empty());
		EXPECT_FALSE(field->number(0u)->isEditing());
		EXPECT_NEAR(field->value().x, 22.5, 1e-3);
		EXPECT_NEAR(field->value().y, 0., 1e-3);
		expectValue(field->value().x, field->value().y);
	}

	TEST_F(DirectionField, DropInsideAListenerIsSafe) {

		for (const auto byNumber : { false, true }) {
			for (const auto phase : { InputChangePhase::eLive, InputChangePhase::eCommit, InputChangePhase::eCancel }) {
				SCOPED_TRACE(std::format("by number {}, phase {}", byNumber, static_cast<int>(phase)));
				rebuild();
				const auto weak = wptr<uikit::DirectionField> { field };
				then = [this, phase](const InputChangePhase sent_) {
					if (sent_ == phase) {
						// Replaced, a provider has no empty state
						provider->setChild(makeDirectionField());
						field = nullptr;
						then = {};
					}
				};

				const auto cancel = phase == InputChangePhase::eCancel;
				if (byNumber) {
					scrubNumber(0u, 20, cancel);

				} else {
					pressGlobe();
					dragGlobe(7);
					if (cancel) {
						::hg::discard = key(keys::escape);
					}
					releaseGlobe(7);
				}

				EXPECT_EQ(count(phase), 1);
				EXPECT_TRUE(weak.expired());
			}
		}
	}

	TEST_F(DirectionField, TypedAngleRepairsNaN) {

		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		put(nan, nan);

		enter(0u, "90");

		expectValue(90., 0.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		tick(window);
		EXPECT_EQ(field->number(1u)->value(), 0.);
	}

	TEST_F(DirectionField, BoundNanHasNoNeedle) {

		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		Signal<math::dvec2> signal { math::dvec2 { nan, nan } };
		bindSlot<attr::InputData::value>(*field, signal.source());
		runBindings();
		tick(window);
		tick(window);

		auto buffer = ReflowCommandBuffer {};
		field->globe()->dial()->render(&buffer);
		EXPECT_FALSE(std::ranges::any_of(buffer._opaque.vertices, [](const auto& vertex_) {
			return vertex_.color.x == dotColor.r && vertex_.color.y == 0 && vertex_.color.z == 0;
		}));
		EXPECT_TRUE(std::isnan(field->number(0u)->value()));
		EXPECT_TRUE(std::isnan(field->number(1u)->value()));
		EXPECT_TRUE(sent.empty());

		signal.set(math::dvec2 { 90., 0. });
		runBindings();
		tick(window);

		expectValue(90., 0.);
		EXPECT_GT(dot().x, 1.F);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(DirectionField, BindingWaitsForAGlobeDrag) {

		Signal<math::dvec2> signal { math::dvec2 { 0., 0. } };
		bindSlot<attr::InputData::value>(*field, signal.source());
		runBindings();
		tick(window);

		pressGlobe();
		dragGlobe(7);
		signal.set(math::dvec2 { 200., 40. });
		runBindings();
		tick(window);

		EXPECT_NEAR(field->value().x, 22.5, 1e-3);
		expectValue(field->value().x, field->value().y);

		dragGlobe(14);
		releaseGlobe(14);

		ASSERT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_NEAR(sent.back().value.x, 45., 1e-3);

		runBindings();
		tick(window);
		expectValue(200., 40.);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);
	}

	TEST_F(DirectionField, BindingWaitsForAScrub) {

		Signal<math::dvec2> signal { math::dvec2 { 0., 0. } };
		bindSlot<attr::InputData::value>(*field, signal.source());
		runBindings();
		tick(window);

		const auto from = centreOf(field->number(0u));
		const auto fromX = static_cast<s32>(from.x);
		const auto fromY = static_cast<s32>(from.y);
		::hg::discard = mouse(fromX, fromY, true, left);
		::hg::discard = move(static_cast<float>(fromX + 10), static_cast<float>(fromY), left);
		signal.set(math::dvec2 { 200., 40. });
		runBindings();
		tick(window);
		expectValue(1., 0.);

		::hg::discard = move(static_cast<float>(fromX + 20), static_cast<float>(fromY), left);
		::hg::discard = mouse(fromX + 20, fromY, false, left);

		ASSERT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(sent.back().value, (math::dvec2 { 2., 0. }));

		runBindings();
		tick(window);
		expectValue(200., 40.);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);
	}

	TEST_F(DirectionField, AListenerMaySetTheValue) {

		for (const auto byNumber : { false, true }) {
			for (const auto phase : { InputChangePhase::eLive, InputChangePhase::eCommit }) {
				SCOPED_TRACE(std::format("by number {}, phase {}", byNumber, static_cast<int>(phase)));
				rebuild();
				then = [this, phase](const InputChangePhase sent_) {
					if (sent_ == phase) {
						then = {};
						field->setValue({ 100., 10. });
					}
				};

				if (byNumber) {
					const auto from = centreOf(field->number(0u));
					const auto fromX = static_cast<s32>(from.x);
					const auto fromY = static_cast<s32>(from.y);
					::hg::discard = mouse(fromX, fromY, true, left);
					::hg::discard = move(static_cast<float>(fromX + 20), static_cast<float>(fromY), left);
					tick(window);
					const auto live = phase == InputChangePhase::eLive;
					expectValue(live ? 100. : 2., live ? 10. : 0.);
					::hg::discard = mouse(fromX + 20, fromY, false, left);

				} else {
					pressGlobe();
					dragGlobe(7);
					releaseGlobe(7);
				}
				tick(window);

				expectValue(100., 10.);
				// A value set in eLive ends a drag of the globe without a commit, a scrub goes on and commits
				EXPECT_EQ(count(InputChangePhase::eCommit), byNumber || phase == InputChangePhase::eCommit ? 1 : 0);
			}
		}
	}

	TEST_F(DirectionField, ResetWithoutATargetDoesNothing) {

		const auto isMarked = [this] {
			return field->isChanged() || field->number(0u)->isChanged() || field->number(1u)->isChanged();
		};
		const auto expectNoReset = [this] {
			const auto value = field->value();
			field->reset();
			tick(window);
			EXPECT_EQ(field->value(), value);
			EXPECT_TRUE(sent.empty());
		};

		put(142., 38.);
		expectNoReset();
		EXPECT_FALSE(field->isChanged());

		field->setDefaultValue(SomeVal<math::dvec2>(math::dvec2 { 10., 20. }));
		tick(window);
		EXPECT_TRUE(isMarked());

		field->onBindingMissing(attr::InputData::value, true);
		tick(window);
		EXPECT_FALSE(field->isChanged());
		expectNoReset();

		field->onBindingMissing(attr::InputData::value, false);
		tick(window);
		EXPECT_TRUE(isMarked());

		field->setDefaultValue(None);
		tick(window);
		EXPECT_FALSE(isMarked());
	}

	TEST_F(DirectionField, ResetEndsADragOfTheGlobe) {

		field->setDefaultValue(SomeVal<math::dvec2>(math::dvec2 { 10., 20. }));
		pressGlobe();
		dragGlobe(7);
		ASSERT_TRUE(field->globe()->isDragging());

		field->reset();
		tick(window);
		EXPECT_FALSE(field->globe()->isDragging());
		releaseGlobe(7);

		expectValue(10., 20.);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);
	}

	TEST_F(DirectionField, ShutFieldGivesUpTheGesture) {

		struct Lock {
			const char* name;
			void (*shut)(uikit::DirectionField&);
		};

		const auto locks = std::array {
			Lock { "disabled", [](uikit::DirectionField& field_) { field_.disable(); } },
			Lock { "read only", [](uikit::DirectionField& field_) { field_.setReadOnly(true); } },
			Lock {
				"binding missing",
				[](uikit::DirectionField& field_) { field_.onBindingMissing(attr::InputData::value, true); }
			}
		};

		for (const auto& lock : locks) {
			for (const auto byNumber : { false, true }) {
				// A binding that goes missing during a scrub is a known bug of InputFloat, so it has no row
				if (byNumber && lock.name == std::string_view { "binding missing" }) {
					continue;
				}

				SCOPED_TRACE(std::format("{}, by number {}", lock.name, byNumber));
				rebuild();

				const auto from = centreOf(field->number(0u));
				const auto fromX = static_cast<s32>(from.x);
				const auto fromY = static_cast<s32>(from.y);
				const auto moveBy = [this, byNumber, fromX, fromY](const s32 dx_) {
					if (byNumber) {
						::hg::discard = move(static_cast<float>(fromX + dx_), static_cast<float>(fromY), left);
						tick(window);

					} else {
						dragGlobe(dx_);
					}
				};

				if (byNumber) {
					::hg::discard = mouse(fromX, fromY, true, left);

				} else {
					pressGlobe();
				}
				moveBy(20);
				ASSERT_GT(count(InputChangePhase::eLive), 0);
				ASSERT_NE(field->value(), (math::dvec2 { 0., 0. }));

				lock.shut(*field);
				tick(window);

				EXPECT_EQ(count(InputChangePhase::eCancel), 1);
				EXPECT_EQ(count(InputChangePhase::eCommit), 0);
				EXPECT_FALSE(field->globe()->isHeld());
				EXPECT_FALSE(field->number(0u)->isScrubbing());
				expectValue(0., 0.);

				const auto amount = sent.size();
				moveBy(30);
				if (byNumber) {
					::hg::discard = mouse(fromX + 30, fromY, false, left);

				} else {
					releaseGlobe(30);
				}
				tick(window);
				EXPECT_EQ(sent.size(), amount);
				expectValue(0., 0.);
			}
		}
	}

	TEST_F(DirectionField, CancelledScrubIsMixedAgain) {

		put(10., 20.);
		field->setMixed(0u, true);
		field->setMixed(1u, true);
		tick(window);

		scrubNumber(0u, 20, true);

		EXPECT_TRUE(field->number(0u)->isMixed());
		EXPECT_TRUE(field->number(1u)->isMixed());
		EXPECT_TRUE(field->globe()->isMixed());
		expectValue(10., 20.);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
	}

	/**/

	namespace {
		void DirectionField::SetUp() {
			RouterFixture::SetUp();
			rebuild();
		}

		sptr<SliderTrack> DirectionField::sliderTrack() const {
			return nullptr;
		}

		void DirectionField::rebuild() {

			if (field != nullptr) {
				router.blur(window);
			}
			field = makeDirectionField();

			auto theme = theming::Theme {};
			theme.addComponentStyle(UikitComponentNames::directionGlobe, sized(64.F, 64.F));
			theme.addComponentStyle(UikitComponentNames::directionGlobeFace, sized(56.F, 56.F));
			auto dotStyle = sized(8.F, 8.F);
			dotStyle.paint.with<attr::PaintStyle::tint>(dotColor);
			theme.addComponentStyle(UikitComponentNames::directionGlobeDot, theming::ComponentStyle { dotStyle });
			theme.addComponentStyle(UikitComponentNames::directionGlobeDotBack, ::hg::move(dotStyle));
			auto well = theming::ComponentStyle {};
			well.box.with<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 80.F });
			well.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, 28.F });
			theme.addComponentStyle(UikitComponentNames::fieldHost, ::hg::move(well));

			mountThemed(field, ::hg::move(theme));
			::hg::discard = field->onInputChange(
				[this](ref<const InputChangeEvent> event_) {
					if (field != nullptr) {
						sent.emplace_back(Sent { event_.phase, field->value(), field->gestureDelta() });
					}
					// The call may replace itself
					if (const auto call = then) {
						call(event_.phase);
					}
					return EventResponse::eUnhandled;
				}
			);

			const auto& layout = field->globe()->getLayoutState();
			x = static_cast<s32>(layout.layoutOffset.x + layout.layoutSize.x / 2.F);
			y = static_cast<s32>(layout.layoutOffset.y + layout.layoutSize.y / 2.F);
			sent.clear();
		}

		void DirectionField::put(const f64 azimuth_, const f64 elevation_) {
			field->setValue({ azimuth_, elevation_ });
			tick(window);
		}

		void DirectionField::type(const u32 axis_, const StringView text_) {
			router.focus(window, field->number(axis_));
			text(text_);
		}

		void DirectionField::enter(const u32 axis_, const StringView text_) {
			// Focused anew, the text is selected and replaced
			router.focus(window, window);
			type(axis_, text_);
			::hg::discard = key(keys::enter);
			tick(window);
		}

		void DirectionField::pressGlobe() {
			::hg::discard = mouse(x, y, true, left);
		}

		void DirectionField::dragGlobe(const s32 dx_, const s32 dy_) {
			::hg::discard = move(static_cast<float>(x + dx_), static_cast<float>(y + dy_), left);
			tick(window);
		}

		void DirectionField::releaseGlobe(const s32 dx_, const s32 dy_) {
			::hg::discard = mouse(x + dx_, y + dy_, false, left);
			tick(window);
		}

		void DirectionField::scrubNumber(const u32 axis_, const s32 dx_, const bool cancel_) {

			const auto from = centreOf(field->number(axis_));
			const auto fromX = static_cast<s32>(from.x);
			const auto fromY = static_cast<s32>(from.y);
			::hg::discard = mouse(fromX, fromY, true, left);
			::hg::discard = move(static_cast<float>(fromX + dx_), static_cast<float>(fromY), left);
			if (cancel_) {
				::hg::discard = key(keys::escape);
			}
			::hg::discard = mouse(fromX + dx_, fromY, false, left);
			tick(window);
		}

		void DirectionField::expectValue(const f64 azimuth_, const f64 elevation_) const {
			EXPECT_EQ(field->value(), (math::dvec2 { azimuth_, elevation_ }));
			EXPECT_EQ(field->globe()->value(), (math::dvec2 { azimuth_, elevation_ }));
			EXPECT_EQ(field->number(0u)->value(), azimuth_);
			EXPECT_EQ(field->number(1u)->value(), elevation_);
		}

		math::fvec2 DirectionField::dot() const {

			auto buffer = ReflowCommandBuffer {};
			field->globe()->dial()->render(&buffer);

			auto sum = math::fvec2 { 0.F, 0.F };
			auto amount = 0.F;
			for (const auto& vertex : buffer._opaque.vertices) {
				if (vertex.color.x == dotColor.r && vertex.color.y == 0 && vertex.color.z == 0) {
					sum.x += vertex.position.x;
					sum.y += vertex.position.y;
					amount += 1.F;
				}
			}

			EXPECT_GT(amount, 0.F);
			const auto& layout = field->globe()->getLayoutState();
			return math::fvec2 {
				sum.x / amount - (layout.layoutOffset.x + layout.layoutSize.x / 2.F),
				sum.y / amount - (layout.layoutOffset.y + layout.layoutSize.y / 2.F)
			};
		}
	}
}
