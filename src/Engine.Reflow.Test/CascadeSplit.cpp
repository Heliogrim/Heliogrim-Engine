#include "pch.h"

/**/

#include "DeathProbe.hpp"
#include "SliderFixture.hpp"

import Engine.Common;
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

			/** Moves a border by offset_ px and releases it. */
			void pull(const u32 border_, const s32 offset_);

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
}
