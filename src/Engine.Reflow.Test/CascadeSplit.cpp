#include "pch.h"

/**/

#include "DeathProbe.hpp"
#include "SliderFixture.hpp"
#include "TestWindowManager.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		// The track of the blend, 100 px of travel
		constexpr f32 blendWidth = 112.F;
		constexpr f32 handleWidth = 12.F;

		struct Sent {
			InputChangePhase phase = InputChangePhase::eCommit;
			uikit::CascadeSplitValue value {};
		};

		// The borders by the formula, near 0.5 and far 320, four cascades
		[[nodiscard]] uikit::CascadeSplitValue formula(const f32 lambda_);

		// The value the setters write
		[[nodiscard]] uikit::CascadeSplitValue spacedBy(const f32 far_, const f32 lambda_, const u32 count_);

		// Notes on its death where the first border of the track was by then
		struct RespaceProbe {
			sptr<SliderTrack> track {};
			f64& positionAtDeath;

			~RespaceProbe();
		};

		struct CascadeSplit :
			public ReflowModule::SliderFixture<Sent> {
			sptr<uikit::CascadeSplit> split {};
			f32 near = 0.5F;
			f32 far = 320.F;
			f32 axisWidth = 331.5F;

			void SetUp() override;

			[[nodiscard]] sptr<SliderTrack> sliderTrack() const override;

			/** A new split under the provider, 1 px of its axis is (far_ - near_) / (axisWidth_ - 12) m. */
			void attach(const f32 near_, const f32 far_, const u32 count_, const f32 axisWidth_);

			void show(const uikit::CascadeSplitValue value_);

			[[nodiscard]] s32 borderX(const u32 border_) const;

			[[nodiscard]] s32 borderY() const;

			[[nodiscard]] s32 blendX(const f64 position_) const;

			[[nodiscard]] s32 blendY() const;

			void press(const s32 x_, const s32 y_);

			void drag(const s32 x_, const s32 y_, const u16 modifier_ = 0u);

			void release(const s32 x_, const s32 y_);

			/** A click on the handle itself, which changes nothing. */
			void focusBorder(const u32 border_);

			void focusBlend();

			/** A click on "Linear", or on "Log". */
			void clickWord(const bool log_);

			/** Moves a border by offset_ px and releases it. */
			void pull(const u32 border_, const s32 offset_);

			/** Borders, handles in use and labels of lambda 0.5 and near 0.5. */
			void expectSpaced(const f32 far_, const u32 count_) const;
		};
	}

	TEST_F(CascadeSplit, StartsOnTheFormula) {

		const auto value = split->value();
		EXPECT_EQ(value.lambda, 0.5F);
		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_NEAR(value.borders[i], formula(0.5F).borders[i], 1e-2F);
		}
		EXPECT_EQ(split->blend()->value(), 0.5);
		EXPECT_FALSE(split->isChanged());
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(CascadeSplit, LambdaMovesAllBorders) {

		show({ { 100.F, 200.F, 300.F }, 1.F });

		press(blendX(0.5), blendY());
		release(blendX(0.5), blendY());

		const auto value = split->value();
		EXPECT_NEAR(value.borders[0], 41.445F, 1e-2F);
		EXPECT_NEAR(value.borders[1], 86.450F, 1e-2F);
		EXPECT_NEAR(value.borders[2], 151.873F, 1e-2F);
		EXPECT_EQ(value.lambda, 0.5F);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(count(InputChangePhase::eCancel), 0);
	}

	TEST_F(CascadeSplit, HandMoveKeepsLambda) {

		const auto start = split->value();
		pull(1u, 20);

		const auto moved = split->value();
		EXPECT_EQ(moved.lambda, 0.5F);
		EXPECT_NEAR(moved.borders[1], start.borders[1] + 20.F, 1e-2F);
		// Bit for bit
		EXPECT_EQ(moved.borders[0], start.borders[0]);
		EXPECT_EQ(moved.borders[2], start.borders[2]);
		for (const auto& entry : sent) {
			EXPECT_EQ(entry.value.borders[0], start.borders[0]);
			EXPECT_EQ(entry.value.borders[2], start.borders[2]);
		}
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);

		focusBlend();
		tap(::hg::engine::input::key::right);
		EXPECT_NEAR(split->value().lambda, 0.51F, 1e-4F);
		EXPECT_NEAR(split->value().borders[1], formula(0.51F).borders[1], 1e-2F);
		EXPECT_EQ(count(InputChangePhase::eCommit), 2);
	}

	TEST_F(CascadeSplit, BordersKeepTheirDistance) {

		pull(0u, 300);
		EXPECT_NEAR(split->value().borders[0], 84.853F, 1e-2F);
	}

	TEST_F(CascadeSplit, BordersStepByKeys) {

		const auto start = split->value();
		focusBorder(0u);
		EXPECT_TRUE(sent.empty());

		tap(::hg::engine::input::key::right);
		EXPECT_NEAR(split->value().borders[0], start.borders[0] + 3.195F, 1e-3F);
		tap(::hg::engine::input::key::home);
		EXPECT_NEAR(split->value().borders[0], 0.5F + 1.5975F, 1e-3F);
		tap(::hg::engine::input::key::home);
		EXPECT_EQ(count(InputChangePhase::eCommit), 2);
		tap(::hg::engine::input::key::end);
		EXPECT_NEAR(split->value().borders[0], start.borders[1] - 1.5975F, 1e-3F);
		EXPECT_EQ(split->value().borders[1], start.borders[1]);
		EXPECT_EQ(split->value().lambda, 0.5F);
		EXPECT_EQ(count(InputChangePhase::eCommit), 3);
	}

	TEST_F(CascadeSplit, CloseBordersAreNotPushed) {

		// 1 px is 3 m and the first border is closer to near than the distance of 5 m
		attach(0.1F, 1000.F, 4u, 345.3F);
		const auto close = uikit::CascadeSplitValue { { 1.F, 10.F, 100.F }, 1.F };
		show(close);

		auto x = borderX(0u);
		press(x, borderY());
		drag(x + 4, borderY(), ::hg::engine::input::mod::shift);
		release(x + 4, borderY());
		EXPECT_NEAR(split->value().borders[0], 2.2F, 1e-2F);

		show(close);
		sent.clear();
		x = borderX(0u);
		press(x, borderY());
		drag(x - 4, borderY(), ::hg::engine::input::mod::shift);
		release(x - 4, borderY());
		EXPECT_EQ(split->value().borders[0], 1.F);
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(CascadeSplit, CancelRestoresBordersAndLambda) {

		pull(1u, 20);
		const auto moved = split->value();
		sent.clear();

		press(blendX(0.5), blendY());
		drag(blendX(0.8), blendY());
		EXPECT_NE(split->value(), moved);
		tap(::hg::engine::input::key::escape);
		release(blendX(0.8), blendY());

		EXPECT_EQ(split->value(), moved);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
		EXPECT_EQ(sent.back().value, moved);
	}

	TEST_F(CascadeSplit, BlendDraggedBackCancels) {

		pull(1u, 20);
		const auto moved = split->value();
		sent.clear();

		press(blendX(0.5), blendY());
		drag(blendX(0.8), blendY());
		drag(blendX(0.5), blendY());
		release(blendX(0.5), blendY());

		EXPECT_EQ(split->value(), moved);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
	}

	TEST_F(CascadeSplit, OneGestureAtATime) {

		const auto start = split->value();
		auto x = borderX(1u);
		press(x, borderY());
		drag(x + 20, borderY());

		// A key on the blend ends the drag of the border with its cancel first
		router.focus(window, split->blend()->track()->handle(0u));
		tap(::hg::engine::input::key::right);
		release(x + 20, borderY());

		EXPECT_FALSE(split->isDragging());
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_NEAR(split->value().borders[1], formula(split->value().lambda).borders[1], 1e-2F);
		EXPECT_NE(split->value().borders[1], start.borders[1]);

		// And the other way round
		sent.clear();
		const auto before = split->value();
		press(blendX(static_cast<f64>(before.lambda)), blendY());
		drag(blendX(0.9), blendY());
		router.focus(window, split->track()->handle(1u));
		tap(::hg::engine::input::key::right);
		release(blendX(0.9), blendY());

		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		EXPECT_EQ(split->value().lambda, before.lambda);
		EXPECT_NEAR(split->value().borders[1], before.borders[1] + 3.195F, 1e-3F);
	}

	TEST_F(CascadeSplit, ThreeCascadesHaveTwoBorders) {

		attach(0.5F, 320.F, 3u, 331.5F);
		EXPECT_EQ(split->value().borders[2], 0.F);

		show({ { 10.F, 20.F, 30.F }, 0.5F });
		EXPECT_EQ(split->value(), (uikit::CascadeSplitValue { { 10.F, 20.F, 0.F }, 0.5F }));
		split->setDefaultValue(uikit::CascadeSplitValue { { 10.F, 20.F, 30.F }, 0.5F });
		EXPECT_FALSE(split->isChanged());

		focusBlend();
		tap(::hg::engine::input::key::right);
		EXPECT_EQ(split->value().borders[2], 0.F);
		EXPECT_GT(split->value().borders[1], split->value().borders[0]);
	}

	TEST_F(CascadeSplit, DefaultComparesTheWholeValue) {

		const auto fallback = split->value();
		split->setDefaultValue(fallback);
		EXPECT_FALSE(split->isChanged());
		show({ fallback.borders, 0.75F });
		EXPECT_TRUE(split->isChanged());

		show(fallback);
		pull(2u, 20);
		EXPECT_TRUE(split->isChanged());

		sent.clear();
		split->reset();
		EXPECT_EQ(split->value(), fallback);
		EXPECT_FALSE(split->isChanged());
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
		EXPECT_EQ(split->blend()->value(), 0.5);
	}

	TEST_F(CascadeSplit, MixedHoldsForBoth) {

		split->setMixed(true);
		EXPECT_TRUE(split->isMixed());
		EXPECT_TRUE(split->blend()->isMixed());

		const auto x = borderX(1u);
		press(x, borderY());
		drag(x + 20, borderY());
		EXPECT_FALSE(split->isMixed());
		EXPECT_FALSE(split->blend()->isMixed());
		tap(::hg::engine::input::key::escape);
		release(x + 20, borderY());
		EXPECT_TRUE(split->isMixed());
		EXPECT_TRUE(split->blend()->isMixed());
	}

	TEST_F(CascadeSplit, BoundValueKeepsAPress) {

		auto bound = Signal<uikit::CascadeSplitValue> { split->value() };
		bindSlot<attr::InputData::value>(*split, bound.source());
		runBindings();
		tick(window);

		const auto x = borderX(1u);
		press(x, borderY());
		bound.set({ { 40.F, 100.F, 200.F }, 0.25F });
		runBindings();
		tick(window);
		EXPECT_EQ(split->blend()->value(), 0.25);
		EXPECT_TRUE(sent.empty());

		// The drag starts at the new value
		drag(x + 10, borderY());
		release(x + 10, borderY());
		EXPECT_NEAR(sent.back().value.borders[1], 110.F, 1e-2F);
		EXPECT_EQ(sent.back().value.borders[0], 40.F);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}

	TEST_F(CascadeSplit, ShowsBadValuesAndStillEdits) {

		constexpr auto nan = std::numeric_limits<f32>::quiet_NaN();
		constexpr auto inf = std::numeric_limits<f32>::infinity();

		struct Case {
			std::array<f32, 3> borders;
			u32 good;
		};

		// Out of order, outside near and far, not finite
		constexpr Case cases[] {
			{ { 200.F, 100.F, 250.F }, 1u },
			{ { -5.F, 500.F, 100.F }, 2u },
			{ { nan, 100.F, inf }, 1u }
		};

		for (const auto& entry : cases) {
			SCOPED_TRACE(testing::Message() << "first " << entry.borders[0]);

			attach(0.5F, 320.F, 4u, 331.5F);
			show({ entry.borders, 0.5F });
			sent.clear();
			for (u32 i = 0u; i < 3u; ++i) {
				const auto shown = split->value().borders[i];
				EXPECT_EQ(std::bit_cast<u32>(shown), std::bit_cast<u32>(entry.borders[i]));
			}

			pull(entry.good, 10);
			EXPECT_NEAR(split->value().borders[entry.good], 110.F, 1e-2F);
			EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		}
	}

	TEST_F(CascadeSplit, KeysNeverMoveABorderAgainstTheirDirection) {

		namespace key = ::hg::engine::input::key;
		show({ { -5.F, 100.F, 500.F }, 0.5F });
		sent.clear();

		router.focus(window, split->track()->handle(2u));
		tap(key::right);
		tap(key::end);
		router.focus(window, split->track()->handle(0u));
		tap(key::left);
		tap(key::home);
		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(split->value().borders[0], -5.F);
		EXPECT_EQ(split->value().borders[2], 500.F);

		// Back towards the range, from the end of it
		tap(key::right);
		EXPECT_NEAR(split->value().borders[0], 3.695F, 1e-3F);
		router.focus(window, split->track()->handle(2u));
		tap(key::left);
		EXPECT_NEAR(split->value().borders[2], 316.805F, 1e-3F);
		EXPECT_EQ(count(InputChangePhase::eCommit), 2);
	}

	TEST_F(CascadeSplit, ShowsABadLambdaAndStillMovesBorders) {

		for (const auto lambda : { std::numeric_limits<f32>::quiet_NaN(), 2.F }) {
			SCOPED_TRACE(testing::Message() << "lambda " << lambda);

			attach(0.5F, 320.F, 4u, 331.5F);
			sent.clear();
			show({ { 10.F, 100.F, 200.F }, lambda });
			EXPECT_TRUE(sent.empty());
			EXPECT_EQ(std::bit_cast<u32>(split->value().lambda), std::bit_cast<u32>(lambda));

			pull(1u, 10);
			EXPECT_NEAR(split->value().borders[1], 110.F, 1e-2F);
			EXPECT_EQ(std::bit_cast<u32>(split->value().lambda), std::bit_cast<u32>(lambda));
			EXPECT_EQ(count(InputChangePhase::eCommit), 1);
		}
	}

	TEST_F(CascadeSplit, BoundValueKeepsABlendDrag) {

		auto bound = Signal<uikit::CascadeSplitValue> { split->value() };
		bindSlot<attr::InputData::value>(*split, bound.source());
		runBindings();
		tick(window);

		press(blendX(0.5), blendY());
		drag(blendX(0.8), blendY());
		const auto events = sent.size();
		bound.set({ { 40.F, 100.F, 200.F }, 0.25F });
		runBindings();
		tick(window);
		EXPECT_EQ(sent.size(), events);
		// Held back for as long as the blend is dragged
		EXPECT_NEAR(split->value().lambda, 0.8F, 1e-2F);
		EXPECT_NEAR(split->blend()->value(), 0.8, 1e-2);

		drag(blendX(0.9), blendY());
		release(blendX(0.9), blendY());
		EXPECT_NEAR(split->value().lambda, 0.9F, 1e-2F);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}

	TEST_F(CascadeSplit, BoundValueKeepsABlendPress) {

		auto bound = Signal<uikit::CascadeSplitValue> { split->value() };
		bindSlot<attr::InputData::value>(*split, bound.source());
		runBindings();
		tick(window);

		const auto x = blendX(0.5);
		press(x, blendY());
		bound.set({ { 40.F, 100.F, 200.F }, 0.25F });
		runBindings();
		tick(window);
		EXPECT_EQ(split->blend()->value(), 0.25);
		EXPECT_TRUE(sent.empty());

		release(x, blendY());
		EXPECT_EQ(split->value().lambda, 0.25F);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
	}

	TEST_F(CascadeSplit, LockedTakesNoFocus) {

		using lock_fn = void (*)(uikit::CascadeSplit&);
		constexpr lock_fn locks[] {
			[](uikit::CascadeSplit& split_) { split_.disable(); },
			[](uikit::CascadeSplit& split_) { split_.setReadOnly(true); },
			[](uikit::CascadeSplit& split_) { split_.onBindingMissing(attr::InputData::value, true); }
		};

		// Unlocked, a press gives the focus
		focusBorder(1u);
		EXPECT_TRUE(split->track()->handle(1u)->state().isFocus());
		focusBlend();
		EXPECT_TRUE(split->blend()->track()->handle(0u)->state().isFocus());

		for (const auto lock : locks) {

			attach(0.5F, 320.F, 4u, 331.5F);
			const auto start = split->value();
			sent.clear();
			lock(*split);
			tick(window);

			const auto x = borderX(1u);
			press(x, borderY());
			drag(x + 20, borderY());
			release(x + 20, borderY());
			EXPECT_FALSE(split->track()->handle(1u)->state().isFocus());

			press(blendX(0.5), blendY());
			drag(blendX(0.8), blendY());
			release(blendX(0.8), blendY());
			EXPECT_FALSE(split->blend()->track()->handle(0u)->state().isFocus());

			EXPECT_EQ(split->value(), start);
			EXPECT_TRUE(sent.empty());
		}
	}

	TEST_F(CascadeSplit, LocksOutliveADroppingHandler) {

		const std::function<void(uikit::CascadeSplit&)> locks[] {
			[](uikit::CascadeSplit& split_) { split_.disable(); },
			[](uikit::CascadeSplit& split_) { split_.setReadOnly(true); },
			[](uikit::CascadeSplit& split_) { split_.onBindingMissing(attr::InputData::value, true); }
		};

		auto disabledAtDeath = false;
		for (const auto& lock : locks) {
			for (const auto blend : { false, true }) {
				SCOPED_TRACE(testing::Message() << "blend " << blend);

				attach(0.5F, 320.F, 4u, 331.5F);
				sent.clear();
				const auto x = blend ? blendX(0.5) : borderX(1u);
				const auto y = blend ? blendY() : borderY();
				press(x, y);
				drag(x + 20, y);

				disabledAtDeath = false;
				auto probe = make_sptr<ReflowModule::DeathProbe>(trackDisabled(split->track()), disabledAtDeath);
				::hg::discard = split->onInputChange(
					[probe = std::move(probe)](ref<const InputChangeEvent>) {
						return EventResponse::eUnhandled;
					}
				);
				const auto weak = wptr<uikit::CascadeSplit> { split };
				then = [this](const InputChangePhase phase_) {
					if (phase_ == InputChangePhase::eCancel) {
						provider->setChild(makeCascadeSplit(0.5F, 320.F, 2u));
						split = nullptr;
					}
				};

				const auto raw = split.get();
				lock(*raw);
				then = {};

				EXPECT_EQ(count(InputChangePhase::eCancel), 1);
				EXPECT_TRUE(weak.expired());
				EXPECT_TRUE(disabledAtDeath);
				release(x + 20, y);
			}
		}
	}

	TEST_F(CascadeSplit, SettleEditCancelsBoth) {

		const auto start = split->value();
		press(blendX(0.5), blendY());
		drag(blendX(0.8), blendY());
		EXPECT_TRUE(split->isEditing());
		split->settleEdit();
		EXPECT_FALSE(split->isEditing());
		EXPECT_EQ(split->value(), start);
		release(blendX(0.8), blendY());

		const auto x = borderX(1u);
		press(x, borderY());
		drag(x + 20, borderY());
		split->setValue({ { 40.F, 100.F, 200.F }, 0.25F });
		release(x + 20, borderY());
		EXPECT_EQ(split->value(), (uikit::CascadeSplitValue { { 40.F, 100.F, 200.F }, 0.25F }));
		EXPECT_EQ(count(InputChangePhase::eCancel), 2);
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
		EXPECT_EQ(split->blend()->value(), 0.25);
	}

	TEST_F(CascadeSplit, RangeAndCountFollowTheFormula) {

		split->setDefaultValue(split->value());
		EXPECT_FALSE(split->isChanged());

		split->setRange(0.5F, 100.F);
		EXPECT_EQ(split->value(), spacedBy(100.F, 0.5F, 4u));
		EXPECT_FALSE(split->isChanged());

		split->setCount(3u);
		EXPECT_EQ(split->value(), spacedBy(100.F, 0.5F, 3u));
		EXPECT_FALSE(split->isChanged());

		split->setCount(4u);
		EXPECT_EQ(split->value(), spacedBy(100.F, 0.5F, 4u));
		EXPECT_TRUE(sent.empty());
	}

	TEST_F(CascadeSplit, SameRangeKeepsMovedBorders) {

		pull(1u, 20);
		const auto moved = split->value();

		split->setRange(0.5F, 320.F);
		split->setCount(4u);
		EXPECT_EQ(split->value(), moved);
	}

	TEST_F(CascadeSplit, LabelsShowWholeMetres) {

		const std::array<StringView, 5> expected { "0", "41", "86", "152", "320 m" };
		for (u32 i = 0u; i < 5u; ++i) {
			EXPECT_EQ(split->label(i)->getText(), expected[i]);
		}

		// A label is no control
		const auto start = split->value();
		const auto& state = split->label(2u)->getLayoutState();
		const auto x = static_cast<s32>(state.layoutOffset.x + state.layoutSize.x / 2.F);
		const auto y = static_cast<s32>(state.layoutOffset.y + state.layoutSize.y / 2.F);
		press(x, y);
		release(x, y);
		EXPECT_EQ(split->value(), start);
		EXPECT_TRUE(sent.empty());
		EXPECT_FALSE(split->label(2u)->isFocusable());

		split->setRange(0.5F, 100.F);
		EXPECT_EQ(split->label(4u)->getText(), "100 m");
		split->setCount(2u);
		EXPECT_EQ(split->label(2u)->getText(), "100 m");
		EXPECT_EQ(split->label(3u)->getText(), "");
		EXPECT_EQ(split->label(4u)->getText(), "");
	}

	TEST_F(CascadeSplit, OverlappingLabelsHide) {

		const auto centre = [](ref<const sptr<uikit::Text>> label_) {
			const auto& state = label_->getLayoutState();
			return state.layoutOffset.x + state.layoutSize.x / 2.F;
		};
		const auto& axis = split->track()->getLayoutState();

		for (u32 i = 0u; i < 5u; ++i) {
			EXPECT_TRUE(split->label(i)->state().isVisible()) << i;
		}
		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_NEAR(centre(split->label(i + 1u)), static_cast<f32>(borderX(i)), 1.F) << i;
		}
		EXPECT_EQ(split->label(0u)->getLayoutState().layoutOffset.x, axis.layoutOffset.x);
		EXPECT_EQ(centre(split->label(4u)) + 15.F, axis.layoutOffset.x + axis.layoutSize.x);
		const auto rowBottom = blendY();

		show(spacedBy(320.F, 1.F, 4u));
		constexpr std::array shown { true, false, false, true, true };
		for (u32 i = 0u; i < 5u; ++i) {
			EXPECT_EQ(split->label(i)->state().isVisible(), shown[i]) << i;
		}
		EXPECT_EQ(blendY(), rowBottom);

		// A border label gives way to the far one
		show({ { 41.F, 86.F, 319.F }, 0.5F });
		EXPECT_FALSE(split->label(3u)->state().isVisible());
		EXPECT_TRUE(split->label(4u)->state().isVisible());
	}

	TEST_F(CascadeSplit, LabelsFollowALiveDrag) {

		const auto x = borderX(1u);
		press(x, borderY());
		drag(x + 20, borderY());
		tick(window);
		EXPECT_EQ(split->label(2u)->getText(), std::format("{:.0f}", split->value().borders[1]));
		const auto& state = split->label(2u)->getLayoutState();
		EXPECT_NEAR(state.layoutOffset.x + state.layoutSize.x / 2.F, static_cast<f32>(x + 20), 1.F);
		release(x + 20, borderY());
	}

	TEST_F(CascadeSplit, LabelsFollowWithinOneMetre) {

		// About 30 px to a metre, so the drag keeps the text
		attach(0.5F, 10.F, 4u, 300.F);
		const auto row = split->label(2u)->parent();
		const auto text = string { split->label(2u)->getText() };
		const auto centre = [this]() {
			const auto& state = split->label(2u)->getLayoutState();
			return state.layoutOffset.x + state.layoutSize.x / 2.F;
		};

		const auto x = borderX(1u);
		press(x, borderY());
		drag(x + 5, borderY());
		tick(window);
		EXPECT_EQ(split->label(2u)->getText(), text);
		EXPECT_NEAR(centre(), static_cast<f32>(x + 5), 1.F);

		release(x + 5, borderY());
		EXPECT_NEAR(centre(), static_cast<f32>(x + 5), 1.F);

		split->tick();
		EXPECT_FALSE(row->state().isAnyPending());
	}

	TEST_F(CascadeSplit, TheHeldAndFocusedLabelStays) {

		const auto visible = [this](const u32 label_) {
			return split->label(label_)->state().isVisible();
		};
		// Three borders within 20 px, only the first of their labels fits
		show({ { 100.F, 110.F, 120.F }, 0.5F });
		ASSERT_FALSE(visible(2u));

		const auto x = borderX(1u);
		press(x, borderY());
		tick(window);
		EXPECT_TRUE(visible(2u));
		EXPECT_FALSE(visible(1u));
		EXPECT_FALSE(visible(3u));
		EXPECT_TRUE(visible(0u));
		EXPECT_TRUE(visible(4u));

		release(x, borderY());
		tick(window);
		EXPECT_TRUE(visible(2u));
		EXPECT_FALSE(visible(1u));

		focusBlend();
		tick(window);
		EXPECT_FALSE(visible(2u));
		EXPECT_TRUE(visible(1u));
	}

	TEST_F(CascadeSplit, TheFocusedLabelHidesTheEnds) {

		const auto visible = [this](const u32 label_) {
			return split->label(label_)->state().isVisible();
		};

		show({ { 5.F, 86.F, 300.F }, 0.5F });
		ASSERT_TRUE(visible(0u));
		ASSERT_FALSE(visible(3u));

		focusBorder(2u);
		tick(window);
		EXPECT_TRUE(visible(3u));
		EXPECT_FALSE(visible(4u));
		const auto& axis = split->track()->getLayoutState();
		const auto& state = split->label(3u)->getLayoutState();
		EXPECT_LE(state.layoutOffset.x + state.layoutSize.x, axis.layoutOffset.x + axis.layoutSize.x);

		focusBorder(0u);
		tick(window);
		EXPECT_TRUE(visible(1u));
		EXPECT_FALSE(visible(0u));
		EXPECT_TRUE(visible(4u));

		// The only border of two cascades
		split->setCount(2u);
		show({ { 310.F }, 0.5F });
		focusBlend();
		tick(window);
		ASSERT_FALSE(visible(1u));

		focusBorder(0u);
		tick(window);
		EXPECT_TRUE(visible(1u));
		EXPECT_FALSE(visible(2u));
		EXPECT_TRUE(visible(0u));
	}

	TEST_F(CascadeSplit, LabelsAreFilledBeforeTheFirstTick) {

		const auto fresh = makeCascadeSplit(0.5F, 320.F, 4u);
		EXPECT_EQ(fresh->label(0u)->getText(), "0");
		EXPECT_EQ(fresh->label(4u)->getText(), "320 m");

		fresh->label(0u)->parent()->applyLayout(state);
		EXPECT_TRUE(fresh->label(0u)->state().isVisible());
	}

	TEST_F(CascadeSplit, ABlurListenerMayCallASetter) {

		struct Case {
			std::function<void(uikit::CascadeSplit&)> inner {};
			f32 far = 320.F;
			u32 count = 2u;
		};

		const std::array<Case, 2> cases {
			Case { [](uikit::CascadeSplit& split_) { split_.setCount(4u); }, 320.F, 4u },
			Case { [](uikit::CascadeSplit& split_) { split_.setRange(0.5F, 100.F); }, 100.F, 2u }
		};

		TestWindowManager::install(window);
		for (const auto& entry : cases) {

			attach(0.5F, 320.F, 4u, 331.5F);
			focusBorder(2u);

			auto runs = 0;
			::hg::discard = split->track()->handle(2u)->onBlur([this, &entry, &runs](ref<const FocusEvent>) {
				if (runs++ == 0) {
					entry.inner(*split);
				}
				return EventResponse::eUnhandled;
			});

			split->setCount(2u);
			tick(window);

			EXPECT_GT(runs, 0);
			expectSpaced(entry.far, entry.count);
		}
		TestWindowManager::uninstall(window);
	}

	TEST_F(CascadeSplit, ABlurListenerMayRemoveTheHandleWhichTakesTheFocus) {

		TestWindowManager::install(window);
		focusBorder(2u);
		::hg::discard = split->track()->handle(2u)->onBlur([this](ref<const FocusEvent>) {
			split->setCount(2u);
			return EventResponse::eUnhandled;
		});

		split->setCount(3u);
		tick(window);

		EXPECT_TRUE(split->track()->handle(0u)->state().isFocus());
		EXPECT_FALSE(split->track()->handle(1u)->state().isFocus());
		TestWindowManager::uninstall(window);
	}

	TEST_F(CascadeSplit, AScopeForgetsARemovedHandle) {

		const auto scope = make_sptr<FocusScope>(FocusScopeKind::ePanel);
		mount(scope);
		scope->setContent(provider);
		tick(window);
		focusBorder(2u);
		ASSERT_EQ(scope->remembered(), split->track()->handle(2u));
		router.focus(window, window);

		split->setCount(2u);

		EXPECT_EQ(scope->remembered(), nullptr);
	}

	TEST_F(CascadeSplit, TheBlendStandsBetweenGaps) {

		const auto& ends = *split->blend()->parent()->children();
		ASSERT_EQ(ends.size(), 5u);
		EXPECT_EQ(ends[2], split->blend());
	}

	TEST_F(CascadeSplit, ABlurListenerMayDropTheSplit) {

		TestWindowManager::install(window);
		focusBorder(2u);

		const auto track = split->track();
		const auto label = split->label(2u);
		const auto beyond = split->label(3u);
		const auto weak = wptr<uikit::CascadeSplit> { split };
		auto runs = 0;
		::hg::discard = track->handle(2u)->onBlur([this, &label, &runs](ref<const FocusEvent>) {
			// All is written before the focus moves
			EXPECT_EQ(label->getText(), "320 m");
			++runs;
			provider->setChild(makeCascadeSplit(0.5F, 320.F, 2u));
			split = nullptr;
			return EventResponse::eUnhandled;
		});

		const auto raw = split.get();
		raw->setCount(2u);

		EXPECT_EQ(runs, 1);
		EXPECT_TRUE(weak.expired());
		EXPECT_FALSE(track->handle(1u)->state().isVisible());
		EXPECT_NEAR(track->position(0u), (spacedBy(320.F, 0.5F, 2u).borders[0] - 0.5F) / 319.5F, 1e-5);
		EXPECT_EQ(label->getText(), "320 m");
		EXPECT_EQ(beyond->getText(), "");
		TestWindowManager::uninstall(window);
	}

	TEST_F(CascadeSplit, SettersKeepAChangeOfTheListener) {

		const std::array<std::pair<std::function<void()>, std::function<void()>>, 2> cases {
			std::pair<std::function<void()>, std::function<void()>> {
				[this]() { split->setRange(0.5F, 100.F); },
				[this]() { split->setCount(3u); }
			},
			std::pair<std::function<void()>, std::function<void()>> {
				[this]() { split->setCount(3u); },
				[this]() { split->setRange(0.5F, 100.F); }
			}
		};

		for (const auto& [outer, inner] : cases) {

			attach(0.5F, 320.F, 4u, 331.5F);
			const auto x = borderX(1u);
			press(x, borderY());
			drag(x + 20, borderY());
			then = [&inner](const InputChangePhase phase_) {
				if (phase_ == InputChangePhase::eCancel) {
					inner();
				}
			};

			outer();
			then = {};
			tick(window);

			expectSpaced(100.F, 3u);
			release(x + 20, borderY());
		}
	}

	TEST_F(CascadeSplit, SettersCancelTheGestureFirst) {

		const auto start = split->value();

		press(blendX(0.5), blendY());
		drag(blendX(0.8), blendY());
		split->setRange(0.5F, 100.F);
		EXPECT_EQ(count(InputChangePhase::eCancel), 1);
		EXPECT_EQ(sent.back().value, start);
		EXPECT_EQ(split->value(), spacedBy(100.F, 0.5F, 4u));
		release(blendX(0.8), blendY());

		const auto x = borderX(1u);
		press(x, borderY());
		drag(x + 20, borderY());
		split->setCount(3u);
		EXPECT_EQ(count(InputChangePhase::eCancel), 2);
		EXPECT_EQ(sent.back().value, spacedBy(100.F, 0.5F, 4u));
		EXPECT_EQ(split->value(), spacedBy(100.F, 0.5F, 3u));
		release(x + 20, borderY());
		EXPECT_EQ(count(InputChangePhase::eCommit), 0);
	}

	TEST_F(CascadeSplit, SettersOutliveADroppingHandler) {

		const std::array<std::function<void(uikit::CascadeSplit&)>, 2> setters {
			[](uikit::CascadeSplit& split_) { split_.setRange(0.5F, 100.F); },
			[](uikit::CascadeSplit& split_) { split_.setCount(2u); }
		};

		for (const auto& setter : setters) {

			attach(0.5F, 320.F, 4u, 331.5F);
			sent.clear();
			const auto x = borderX(1u);
			press(x, borderY());
			drag(x + 20, borderY());

			const auto before = split->track()->position(0u);
			auto positionAtDeath = before;
			::hg::discard = split->onInputChange(
				[probe = make_sptr<RespaceProbe>(split->track(), positionAtDeath)](ref<const InputChangeEvent>) {
					return EventResponse::eUnhandled;
				}
			);
			const auto weak = wptr<uikit::CascadeSplit> { split };
			then = [this](const InputChangePhase phase_) {
				if (phase_ == InputChangePhase::eCancel) {
					provider->setChild(makeCascadeSplit(0.5F, 320.F, 2u));
					split = nullptr;
				}
			};

			const auto raw = split.get();
			const auto y = borderY();
			setter(*raw);
			then = {};

			EXPECT_EQ(count(InputChangePhase::eCancel), 1);
			EXPECT_TRUE(weak.expired());
			EXPECT_NE(positionAtDeath, before);
			release(x + 20, y);
		}
	}

	TEST_F(CascadeSplit, ABindingWinsOverTheSetters) {

		const auto boundValue = uikit::CascadeSplitValue { { 40.F, 100.F, 200.F }, 0.25F };
		auto bound = Signal<uikit::CascadeSplitValue> { boundValue };
		bindSlot<attr::InputData::value>(*split, bound.source());
		runBindings();
		tick(window);

		split->setRange(0.5F, 100.F);
		EXPECT_EQ(split->value(), spacedBy(100.F, 0.25F, 4u));

		split->setCount(3u);
		EXPECT_EQ(split->value(), spacedBy(100.F, 0.25F, 3u));

		bound.set({ { 10.F, 20.F, 30.F }, 0.25F });
		runBindings();
		tick(window);
		EXPECT_EQ(split->value().borders[0], 10.F);
	}

	TEST_F(CascadeSplit, ANotFiniteLambdaGivesNotFiniteBorders) {

		show({ { 40.F, 100.F, 200.F }, std::numeric_limits<f32>::quiet_NaN() });
		split->setRange(0.5F, 100.F);
		split->setCount(3u);
		tick(window);
		EXPECT_TRUE(std::isnan(split->value().borders[0]));
		EXPECT_EQ(split->label(1u)->getText(), "nan");
		EXPECT_EQ(split->label(3u)->getText(), "100 m");
	}

	TEST_F(CascadeSplit, ARemovedHandleGivesUpFocusAndPresses) {

		TestWindowManager::install(window);
		focusBorder(2u);
		const auto x = borderX(2u);
		const auto third = split->track()->handle(2u);
		ASSERT_TRUE(third->state().isFocus());

		split->setCount(2u);
		tick(window);
		EXPECT_FALSE(third->state().isVisible());
		EXPECT_FALSE(third->state().isFocus());
		EXPECT_TRUE(split->track()->handle(0u)->state().isFocus());

		// Where the third handle was
		const auto before = split->value().borders[0];
		press(x, borderY());
		release(x, borderY());
		EXPECT_GT(split->value().borders[0], before);
		EXPECT_EQ(split->value().borders[2], 0.F);

		split->setCount(4u);
		EXPECT_TRUE(third->state().isVisible());
		TestWindowManager::uninstall(window);
	}

	/**/

	namespace {
		uikit::CascadeSplitValue formula(const f32 lambda_) {
			auto result = uikit::CascadeSplitValue { {}, lambda_ };
			for (u32 i = 0u; i < 3u; ++i) {
				const auto p = static_cast<f32>(i + 1u) / 4.F;
				const auto linear = 0.5F + 319.5F * p;
				result.borders[i] = lambda_ * (0.5F * std::pow(640.F, p) - linear) + linear;
			}
			return result;
		}

		uikit::CascadeSplitValue spacedBy(const f32 far_, const f32 lambda_, const u32 count_) {
			auto result = uikit::CascadeSplitValue { {}, lambda_ };
			for (u32 i = 0u; i + 1u < count_; ++i) {
				result.borders[i] = ::hg::engine::graphics::cascadeSplitDepth(0.5F, far_, lambda_, i, count_);
			}
			return result;
		}

		RespaceProbe::~RespaceProbe() {
			positionAtDeath = track->position(0u);
		}

		void CascadeSplit::SetUp() {

			RouterFixture::SetUp();
			window->setClientSize(math::vec2 { 400.F, 240.F });
			attach(near, far, 4u, axisWidth);
		}

		sptr<SliderTrack> CascadeSplit::sliderTrack() const {
			return split->blend()->track();
		}

		void CascadeSplit::attach(const f32 near_, const f32 far_, const u32 count_, const f32 axisWidth_) {

			near = near_;
			far = far_;
			axisWidth = axisWidth_;

			constexpr auto absolute = [](const f32 value_) {
				return ReflowUnit { ReflowUnitType::eAbsolute, value_ };
			};

			auto theme = sliderTheme(blendWidth);
			theme.addComponentStyle(UikitComponentNames::cascadeTrack, sized(axisWidth_, 28.F));
			theme.addComponentStyle(UikitComponentNames::cascadeBorder, handleStyle());

			auto label = theming::ComponentStyle {};
			label.box.with<attr::BoxLayout::minWidth>(absolute(30.F));
			label.box.with<attr::BoxLayout::maxWidth>(absolute(30.F));
			theme.addComponentStyle(UikitComponentNames::cascadeLabel, hg::move(label));

			theme.addComponentStyle(UikitComponentNames::cascadeEndText, sized(40.F, 16.F));

			useTheme(::hg::move(theme));
			mount(provider);

			split = makeCascadeSplit(near_, far_, count_);
			provider->setChild(split);
			provider->cascadeContextChange(false);
			tick(window);

			::hg::discard = split->onInputChange(
				[this](ref<const InputChangeEvent> event_) {
					sent.emplace_back(event_.phase, split->value());
					if (then) {
						then(event_.phase);
					}
					return EventResponse::eUnhandled;
				}
			);
		}

		void CascadeSplit::show(const uikit::CascadeSplitValue value_) {
			split->setValue(value_);
			tick(window);
		}

		s32 CascadeSplit::borderX(const u32 border_) const {
			const auto position = (split->value().borders[border_] - near) / (far - near);
			const auto x = split->track()->getLayoutState().layoutOffset.x + handleWidth / 2.F +
				std::clamp(position, 0.F, 1.F) * (axisWidth - handleWidth);
			return static_cast<s32>(std::lround(x));
		}

		s32 CascadeSplit::borderY() const {
			return static_cast<s32>(split->track()->getLayoutState().layoutOffset.y + 14.F);
		}

		s32 CascadeSplit::blendX(const f64 position_) const {
			const auto left = split->blend()->track()->getLayoutState().layoutOffset.x;
			return static_cast<s32>(std::lround(static_cast<f64>(left + handleWidth / 2.F) +
				position_ * static_cast<f64>(blendWidth - handleWidth)));
		}

		s32 CascadeSplit::blendY() const {
			return static_cast<s32>(split->blend()->track()->getLayoutState().layoutOffset.y + 14.F);
		}

		void CascadeSplit::press(const s32 x_, const s32 y_) {
			::hg::discard = mouse(x_, y_, true, ::hg::engine::input::mouse::left);
		}

		void CascadeSplit::drag(const s32 x_, const s32 y_, const u16 modifier_) {
			::hg::discard = move(
				static_cast<float>(x_),
				static_cast<float>(y_),
				::hg::engine::input::mouse::left,
				modifier_
			);
		}

		void CascadeSplit::release(const s32 x_, const s32 y_) {
			::hg::discard = mouse(x_, y_, false, ::hg::engine::input::mouse::left);
			tick(window);
		}

		void CascadeSplit::focusBorder(const u32 border_) {
			const auto x = borderX(border_);
			press(x, borderY());
			release(x, borderY());
		}

		void CascadeSplit::clickWord(const bool log_) {
			const auto& state = split->word(log_)->getLayoutState();
			const auto x = static_cast<s32>(std::lround(state.layoutOffset.x + state.layoutSize.x / 2.F));
			const auto y = static_cast<s32>(std::lround(state.layoutOffset.y + state.layoutSize.y / 2.F));
			press(x, y);
			release(x, y);
			tick(window);
		}

		void CascadeSplit::focusBlend() {
			const auto x = blendX(static_cast<f64>(split->value().lambda));
			press(x, blendY());
			release(x, blendY());
		}

		void CascadeSplit::pull(const u32 border_, const s32 offset_) {
			const auto x = borderX(border_);
			press(x, borderY());
			drag(x + offset_, borderY());
			release(x + offset_, borderY());
		}

		void CascadeSplit::expectSpaced(const f32 far_, const u32 count_) const {

			const auto expected = spacedBy(far_, 0.5F, count_);
			EXPECT_EQ(split->value(), expected);

			for (u32 i = 0u; i < 3u; ++i) {
				EXPECT_EQ(split->track()->handle(i)->state().isVisible(), i + 1u < count_) << i;
			}
			for (u32 i = 0u; i + 1u < count_; ++i) {
				const auto depth = expected.borders[i];
				EXPECT_NEAR(split->track()->position(i), (depth - 0.5F) / (far_ - 0.5F), 1e-5) << i;
				EXPECT_EQ(split->label(i + 1u)->getText(), std::format("{:.0f}", depth)) << i;
			}
			EXPECT_EQ(split->label(count_)->getText(), std::format("{:.0f} m", far_));
			for (u32 i = count_ + 1u; i < 5u; ++i) {
				EXPECT_EQ(split->label(i)->getText(), "") << i;
				EXPECT_FALSE(split->label(i)->state().isVisible()) << i;
			}
		}
	}

	TEST_F(CascadeSplit, ResetEndsAnOpenDrag) {

		const auto fallback = split->value();
		split->setDefaultValue(fallback);

		for (const auto blend : { false, true }) {
			SCOPED_TRACE(blend ? "blend drag" : "border drag");
			show({ fallback.borders, 0.75F });

			const auto x = blend ? blendX(0.2) : borderX(1u);
			const auto y = blend ? blendY() : borderY();
			press(x, y);
			drag(x + 20, y);
			sent.clear();

			split->reset();
			drag(x + 40, y);
			release(x + 40, y);

			EXPECT_EQ(split->value(), fallback);
			ASSERT_EQ(sent.size(), 1u);
			EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
			EXPECT_EQ(sent.back().value, fallback);
		}
	}

	TEST_F(CascadeSplit, ResetSendsNothingForAMissingBinding) {

		const auto fallback = split->value();
		split->setDefaultValue(fallback);
		show({ fallback.borders, 0.75F });
		split->onBindingMissing(attr::InputData::value, true);
		sent.clear();

		split->reset();

		EXPECT_TRUE(sent.empty());
		EXPECT_EQ(split->value().lambda, 0.75F);
	}

	TEST_F(CascadeSplit, CancelledBlendDragStaysMixed) {

		split->setMixed(true);

		press(blendX(0.5), blendY());
		drag(blendX(0.8), blendY());
		EXPECT_FALSE(split->isMixed());
		EXPECT_FALSE(split->blend()->isMixed());
		tap(::hg::engine::input::key::escape);
		release(blendX(0.8), blendY());

		EXPECT_TRUE(split->isMixed());
		EXPECT_TRUE(split->blend()->isMixed());
	}

	TEST_F(CascadeSplit, EnableTakesInputAgain) {

		const auto before = split->value();
		split->disable();
		split->enable();

		pull(1u, 20);
		EXPECT_NE(split->value().borders, before.borders);

		press(blendX(0.2), blendY());
		release(blendX(0.2), blendY());
		EXPECT_NE(split->value().lambda, before.lambda);
	}

	TEST_F(CascadeSplit, TheWordsSetTheEndsOfTheBlend) {

		clickWord(false);
		EXPECT_EQ(split->blend()->value(), 0.0);
		EXPECT_EQ(split->value().lambda, 0.F);
		EXPECT_NEAR(split->value().borders[1], formula(0.F).borders[1], 1e-2F);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
		clickWord(false);
		EXPECT_EQ(sent.size(), 1u);

		clickWord(true);
		EXPECT_EQ(split->value().lambda, 1.F);
		EXPECT_NEAR(split->value().borders[1], formula(1.F).borders[1], 1e-2F);
		ASSERT_EQ(sent.size(), 2u);
		EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
		clickWord(true);
		EXPECT_EQ(sent.size(), 2u);
	}

	TEST_F(CascadeSplit, TheWordsDoNothingWhileLocked) {

		split->disable();
		EXPECT_FALSE(split->word(false)->isEnabled());
		clickWord(false);
		EXPECT_EQ(split->value().lambda, 0.5F);

		split->enable();
		split->setReadOnly(true);
		clickWord(false);
		EXPECT_EQ(split->value().lambda, 0.5F);
		EXPECT_TRUE(sent.empty());

		split->setReadOnly(false);
		clickWord(false);
		EXPECT_EQ(split->value().lambda, 0.F);
	}

	TEST_F(CascadeSplit, LockedWordsAreLockedAsTheBlend) {

		const auto expectWords = [this](const bool enabled_) {
			EXPECT_EQ(split->word(false)->isEnabled(), enabled_);
			EXPECT_EQ(split->word(true)->isEnabled(), enabled_);
		};

		split->setReadOnly(true);
		expectWords(false);
		split->enable();
		expectWords(false);
		split->setReadOnly(false);
		expectWords(true);

		split->onBindingMissing(attr::InputData::value, true);
		expectWords(false);
		split->setReadOnly(true);
		split->onBindingMissing(attr::InputData::value, false);
		expectWords(false);
		split->setReadOnly(false);
		expectWords(true);

		split->disable();
		split->setReadOnly(false);
		expectWords(false);
	}

	TEST_F(CascadeSplit, AWordSpacesTheBordersOfAHandMove) {

		clickWord(true);
		pull(1u, -20);
		EXPECT_NE(split->value().borders[1], formula(1.F).borders[1]);
		sent.clear();

		clickWord(true);
		EXPECT_NEAR(split->value().borders[1], formula(1.F).borders[1], 1e-2F);
		ASSERT_EQ(sent.size(), 1u);
		EXPECT_EQ(sent.back().phase, InputChangePhase::eCommit);
		clickWord(true);
		EXPECT_EQ(sent.size(), 1u);

		// Mixed is a change, the same value or not
		split->setMixed(true);
		clickWord(true);
		EXPECT_FALSE(split->isMixed());
		EXPECT_EQ(sent.size(), 2u);
	}

	TEST_F(CascadeSplit, AWordEndsTheMixedState) {

		split->setMixed(true);
		clickWord(true);
		EXPECT_FALSE(split->isMixed());
		EXPECT_FALSE(split->blend()->isMixed());
		EXPECT_EQ(split->value().lambda, 1.F);
		EXPECT_EQ(count(InputChangePhase::eCommit), 1);
	}
}
