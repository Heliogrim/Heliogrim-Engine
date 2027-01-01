#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

#include "BindingFixture.hpp"
#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace ReflowModule;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		namespace keys = ::hg::engine::input::key;
		namespace mod = ::hg::engine::input::mod;

		constexpr auto inf = std::numeric_limits<f64>::infinity();
	}

	class InputVec :
		public RouterFixture {
	public:
		sptr<uikit::InputVec> vec;
		u32 commits = 0u;
		Vector<InputChangePhase> phases;

	public:
		// The vector in a column of the given width
		void layout(const f32 width_) {
			const auto column = make_sptr<uikit::VerticalLayout>();
			column->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, width_ });
			column->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, width_ });
			column->addChild(vec);
			vec->setParent(column);
			window->setClientSize(math::vec2 { 400.F, 240.F });
			mount(column);
		}

		void make(const u32 axes_) {
			const auto icon = make_sptr<uikit::Image>();
			vec = uikit::makeInputVec(axes_, "m", icon);
			mount(vec);

			::hg::discard = vec->onInputChange([this](ref<const InputChangeEvent> event_) {
				phases.push_back(event_.phase);
				commits += event_.phase == InputChangePhase::eCommit ? 1u : 0u;
				return EventResponse::eConsumed;
			});
		}

		void commit(ref<const sptr<uikit::InputFloat>> axis_, const StringView text_) {
			router.focus(window, axis_);
			text(text_);
			key(keys::enter);
		}

		[[nodiscard]] static math::dvec3 vector(const f64 x_, const f64 y_, const f64 z_) {
			return math::dvec3 { x_, y_, z_ };
		}

		// The letter on the tab of one axis, empty without a tab
		[[nodiscard]] static String tabText(ref<const sptr<Widget>> widget_) {
			if (widget_->getStaticClassList().contains(uikit::UikitComponentNames::vectorTabText)) {
				return String { Cast<uikit::Text>(widget_)->getText() };
			}

			for (const auto& child : *widget_->children()) {
				if (auto found = tabText(child); not found.empty()) {
					return found;
				}
			}
			return {};
		}
	};

	TEST_F(InputVec, FieldsShareTheWidthEqually) {
		for (const auto axes : { 2u, 3u }) {
			for (const auto width : { 201.F, 257.F, 333.F, 376.F }) {
				make(axes);
				vec->setValue(vector(0., -12345.678, -12345.678));
				layout(width);

				const auto first = vec->axis(0u)->getLayoutState();
				for (u32 i = 1u; i < axes; ++i) {
					const auto next = vec->axis(i)->getLayoutState();
					EXPECT_EQ(next.layoutOffset.y, first.layoutOffset.y) << axes << " at " << width;
					EXPECT_NEAR(next.layoutSize.x, first.layoutSize.x, 0.5F) << axes << " at " << width;
					EXPECT_GT(next.layoutSize.x, 1.F) << axes << " at " << width;
				}
			}
		}
	}

	TEST_F(InputVec, RowIsAsHighAsOneField) {
		make(3u);
		layout(333.F);

		const auto one = vec->axis(0u)->getLayoutState().layoutSize.y;
		EXPECT_GT(one, 0.F);
		EXPECT_EQ(vec->getLayoutState().layoutSize.y, one);
	}

	TEST_F(InputVec, OneCommitPerAxisEdit) {
		make(3u);
		commit(vec->axis(1u), "5");

		EXPECT_EQ(vec->value(), vector(0., 5., 0.));
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, LinkedEditIsOneCommit) {
		make(3u);
		vec->setValue(vector(1., 1., 1.));
		vec->setLinked(true);
		commit(vec->axis(0u), "2");

		EXPECT_EQ(vec->value(), vector(2., 2., 2.));
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, ResetSendsOneCommit) {
		make(3u);
		vec->setDefaultValue(vector(1., 2., 3.));
		vec->setValue(vector(4., 5., 6.));
		vec->setLinked(true);
		vec->reset();

		EXPECT_EQ(vec->value(), vector(1., 2., 3.));
		EXPECT_EQ(phases.size(), 1u);
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, ResetClearsARejectedAxis) {
		make(3u);
		vec->setLimits(0., 10.);
		vec->setDefaultValue(vector(1., 1., 1.));
		vec->setValue(vector(1., 1., 1.));
		commit(vec->axis(1u), "-4");
		tick(window);
		EXPECT_TRUE(vec->message().starts_with("Y: "));

		vec->reset();
		tick(window);
		EXPECT_FALSE(vec->axis(1u)->isDirty());
		EXPECT_TRUE(vec->message().empty());
	}

	TEST_F(InputVec, LettersCanBeReplaced) {
		vec = uikit::makeInputVec(3u, {}, nullptr, "RGB");
		mount(vec);
		vec->setLimits(0., 10.);

		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_EQ(vec->letter(i), StringView { "RGB" }.substr(i, 1uz));
			EXPECT_EQ(tabText(vec->axis(i)), vec->letter(i));
		}

		commit(vec->axis(1u), "-4");
		tick(window);
		EXPECT_TRUE(vec->message().starts_with("G: "));

		// Only the letters of existing axes are kept
		EXPECT_TRUE(uikit::makeInputVec(2u)->letter(2u).empty());
	}

	TEST_F(InputVec, ChangedNeedsDefault) {
		make(3u);
		vec->setValue(vector(1., 2., 3.));
		EXPECT_FALSE(vec->isChanged());
		vec->reset();
		EXPECT_EQ(commits, 0u);

		vec->setDefaultValue(vector(1., 2., 4.));
		EXPECT_TRUE(vec->isChanged());
		vec->setDefaultValue(vector(1., 2., 3.));
		EXPECT_FALSE(vec->isChanged());
	}

	TEST_F(InputVec, MixedAxisIsMixedVector) {
		make(3u);
		EXPECT_FALSE(vec->isMixed());
		vec->setMixed(2u, true);
		EXPECT_TRUE(vec->isMixed());
		EXPECT_TRUE(vec->axis(2u)->isMixed());
		EXPECT_FALSE(vec->axis(0u)->isMixed());
	}

	TEST_F(InputVec, TabGoesXYZ) {
		make(3u);
		router.focus(window, vec->axis(0u));
		key(keys::tab);
		EXPECT_TRUE(vec->axis(1u)->state().isFocus());
		key(keys::tab);
		EXPECT_TRUE(vec->axis(2u)->state().isFocus());
		key(keys::tab);
		EXPECT_TRUE(vec->linkButton()->state().isFocus());
		EXPECT_FALSE(vec->isFocusable());
	}

	TEST_F(InputVec, ReadOnlyReachesTheAxes) {
		make(3u);
		vec->setReadOnly(true);
		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_TRUE(vec->axis(i)->isReadOnly());
		}
		vec->setReadOnly(false);
		EXPECT_FALSE(vec->axis(2u)->isReadOnly());
	}

	TEST_F(InputVec, DisabledReachesTheAxes) {
		make(3u);
		vec->disable();
		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_FALSE(vec->axis(i)->isEnabled());
		}
		vec->enable();
		EXPECT_TRUE(vec->axis(2u)->isEnabled());
	}

	TEST_F(InputVec, MissingValueEmptiesAxes) {
		make(3u);
		vec->setValue(vector(1., 2., 3.));
		tick(window);

		vec->onBindingMissing(attr::InputData::value, true);

		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_FALSE(vec->axis(i)->isEnabled());
			EXPECT_TRUE(vec->axis(i)->edit().displayText().empty());
		}
	}

	TEST_F(InputVec, SettleCancelsAnAxisScrub) {
		make(3u);
		vec->axis(1u)->scrubBy(20.F, 0u);
		settleEdits(vec);

		EXPECT_FALSE(vec->axis(1u)->isScrubbing());
		EXPECT_EQ(vec->value(), vector(0., 0., 0.));
		EXPECT_EQ(commits, 0u);
		EXPECT_EQ(std::ranges::count(phases, InputChangePhase::eCancel), 1);
	}

	TEST_F(InputVec, BoundValueReachesTheAxes) {
		make(3u);
		auto bound = vector(1., 2., 3.);
		engine::reflow::bindSlot<engine::reflow::attr::InputData::value>(
			*vec,
			engine::reflow::poll<math::dvec3>([&bound] { return bound; })
		);
		runBindings();
		tick(window);
		EXPECT_EQ(vec->axis(2u)->value(), 3.);

		vec->axis(0u)->scrubBy(20.F, 0u);
		const auto scrubbed = vec->axis(0u)->value();
		bound = vector(7., 8., 9.);
		runBindings();
		tick(window);
		EXPECT_EQ(vec->axis(0u)->value(), scrubbed);
		EXPECT_EQ(vec->axis(1u)->value(), 2.);
		EXPECT_EQ(vec->value().z, 3.);
		vec->axis(0u)->endScrub(InputChangePhase::eCommit);
	}

	TEST_F(InputVec, ListenerMayDropTheVector) {
		// Not make(), its listener would consume the event first
		vec = uikit::makeInputVec(3u, "m", make_sptr<uikit::Image>());
		mount(vec);
		auto axis = vec->axis(0u);
		const wptr<uikit::InputVec> dropped = vec;
		bool ran = false;
		::hg::discard = vec->onInputChange([this, &ran](ref<const InputChangeEvent>) {
			ran = true;
			vec->setValue(vector(9., 9., 9.));
			window->setContent(a);
			vec.reset();
			return EventResponse::eConsumed;
		});

		axis->scrubBy(20.F, 0u);
		axis->endScrub(InputChangePhase::eCommit);

		EXPECT_TRUE(ran);
		EXPECT_TRUE(dropped.expired());
	}

	TEST_F(InputVec, TwoAxesIgnoreZ) {
		make(2u);

		vec->setValue(vector(2., 4., 7.));

		EXPECT_EQ(vec->value(), vector(2., 4., 0.));

		vec->setDefaultValue(vector(2., 4., 8.));

		EXPECT_FALSE(vec->isChanged());
		vec->setLinked(true);
		commit(vec->axis(0u), "3");
		EXPECT_EQ(vec->value(), vector(3., 6., 0.));
	}

	TEST_F(InputVec, OneAxisResetsAlone) {
		make(3u);
		vec->setDefaultValue(vector(1., 1., 1.));
		vec->setValue(vector(2., 2., 2.));
		vec->setLinked(true);
		vec->resetAxis(1u);

		EXPECT_EQ(vec->value(), vector(2., 1., 2.));
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, AnAxisAtItsDefaultResetsWithoutCommit) {
		make(3u);
		vec->setDefaultValue(vector(1., 1., 1.));
		vec->setValue(vector(2., 1., 2.));
		vec->setLinked(true);
		vec->resetAxis(1u);

		EXPECT_EQ(vec->value(), vector(2., 1., 2.));
		EXPECT_EQ(commits, 0u);
		EXPECT_TRUE(vec->isLinked());
	}

	TEST_F(InputVec, LinkScalesTheOthers) {
		make(3u);
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);
		EXPECT_TRUE(vec->isLinked());
		commit(vec->axis(0u), "3");

		EXPECT_EQ(vec->value(), vector(3., 6., 12.));
		EXPECT_EQ(vec->axis(2u)->value(), 12.);
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, LinkFromZeroStaysFinite) {
		make(3u);
		vec->setLinked(true);
		commit(vec->axis(0u), "3");
		EXPECT_EQ(vec->value(), vector(3., 3., 3.));

		vec->setValue(vector(0., 2., 4.));
		commit(vec->axis(0u), "3");
		EXPECT_EQ(vec->value(), vector(3., 2., 4.));
	}

	TEST_F(InputVec, LinkedTypingPastALimitIsRejected) {
		make(3u);
		vec->setLimits(0., 10.);
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);
		commit(vec->axis(0u), "3");

		EXPECT_EQ(vec->value(), vector(1., 2., 4.));
		EXPECT_EQ(commits, 0u);
		EXPECT_TRUE(vec->axis(0u)->isDirty());
	}

	TEST_F(InputVec, LinkedScrubStopsWhereTheProportionHolds) {
		make(3u);
		vec->setLimits(0., 10.);
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);

		vec->axis(0u)->scrubBy(10000.F, 0u);

		EXPECT_EQ(vec->value(), vector(2.5, 5., 10.));
		vec->axis(0u)->endScrub(InputChangePhase::eCommit);
		EXPECT_EQ(vec->value(), vector(2.5, 5., 10.));
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, UnlinkingRestoresTheLimits) {
		make(3u);
		vec->setLimits(0., 10.);
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);
		vec->setLinked(false);
		commit(vec->axis(0u), "9");

		EXPECT_EQ(vec->value(), vector(9., 2., 4.));
	}

	TEST_F(InputVec, LinkedCancelRestoresAll) {
		make(3u);
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);
		vec->axis(0u)->scrubBy(50.F, 0u);
		EXPECT_NE(vec->value(), vector(1., 2., 4.));
		vec->axis(0u)->endScrub(InputChangePhase::eCancel);

		EXPECT_EQ(vec->value(), vector(1., 2., 4.));
		EXPECT_EQ(vec->axis(2u)->value(), 4.);
	}

	TEST_F(InputVec, LinkPausesWhileMixed) {
		make(3u);
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);
		vec->setMixed(1u, true);
		EXPECT_FALSE(vec->linkButton()->isEnabled());
		commit(vec->axis(0u), "3");
		EXPECT_EQ(vec->value(), vector(3., 2., 4.));

		vec->setMixed(1u, false);
		EXPECT_TRUE(vec->linkButton()->isEnabled());
	}

	TEST_F(InputVec, LinkIgnoresTheEditThatEndsMixed) {
		make(3u);
		vec->setValue(vector(1., 2., 3.));
		vec->setLinked(true);
		vec->setMixed(0u, true);

		commit(vec->axis(0u), "5");

		EXPECT_EQ(vec->value(), vector(5., 2., 3.));
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, LinkIgnoresMixedSetOnTheAxis) {
		make(3u);
		vec->setValue(vector(1., 2., 3.));
		vec->setLinked(true);
		tick(window);
		vec->axis(0u)->setMixed(true);
		tick(window);

		commit(vec->axis(0u), "5");

		EXPECT_EQ(vec->value(), vector(5., 2., 3.));
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, LinkedScrubScalesFromTheStart) {
		make(3u);
		vec->setStep(1.);
		vec->setLimits(0., 100.);
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);

		vec->axis(0u)->scrubBy(10.F, 0u);
		EXPECT_EQ(vec->value(), vector(2., 4., 8.));
		const auto limits = vec->axis(0u)->getDataAttributes().valueOf<attr::InputData::limits>();
		tick(window);

		vec->axis(0u)->scrubBy(20.F, 0u);
		EXPECT_EQ(vec->value(), vector(3., 6., 12.));
		EXPECT_EQ(vec->axis(0u)->getDataAttributes().valueOf<attr::InputData::limits>().min, limits.min);
		EXPECT_EQ(vec->axis(0u)->getDataAttributes().valueOf<attr::InputData::limits>().max, limits.max);
		vec->axis(0u)->scrubBy(-10.F, 0u);
		EXPECT_EQ(vec->value(), vector(0., 0., 0.));
		vec->axis(0u)->scrubBy(10.F, 0u);
		EXPECT_EQ(vec->value(), vector(2., 4., 8.));

		vec->axis(0u)->endScrub(InputChangePhase::eCommit);
	}

	TEST_F(InputVec, TypedTextHoldsBackOnlyItsOwnAxis) {
		make(3u);
		auto bound = vector(1., 2., 3.);
		engine::reflow::bindSlot<engine::reflow::attr::InputData::value>(
			*vec,
			engine::reflow::poll<math::dvec3>([&bound] { return bound; })
		);
		runBindings();
		tick(window);

		router.focus(window, vec->axis(0u));
		text("5");
		bound = vector(7., 8., 9.);
		runBindings();
		tick(window);
		EXPECT_EQ(vec->axis(0u)->edit().displayText(), "5");
		EXPECT_EQ(vec->axis(1u)->value(), 8.);
		EXPECT_EQ(vec->axis(2u)->value(), 9.);

		key(keys::enter);
		EXPECT_EQ(vec->value(), vector(5., 8., 9.));
		EXPECT_EQ(commits, 1u);
	}

	TEST_F(InputVec, EscapeShowsTheLatestBoundValue) {
		make(3u);
		auto bound = vector(1., 2., 3.);
		engine::reflow::bindSlot<engine::reflow::attr::InputData::value>(
			*vec,
			engine::reflow::poll<math::dvec3>([&bound] { return bound; })
		);
		runBindings();
		tick(window);

		router.focus(window, vec->axis(0u));
		text("5");
		bound = vector(7., 8., 9.);
		runBindings();
		tick(window);
		key(keys::escape);
		tick(window);
		EXPECT_EQ(vec->axis(0u)->value(), 7.);
		EXPECT_EQ(vec->axis(0u)->edit().displayText(), "7");
		EXPECT_EQ(commits, 0u);
	}

	TEST_F(InputVec, MissingValueDropsTypedText) {
		make(3u);
		vec->setValue(vector(1., 2., 3.));
		tick(window);
		router.focus(window, vec->axis(0u));
		text("5");

		vec->onBindingMissing(attr::InputData::value, true);
		tick(window);

		EXPECT_TRUE(vec->axis(0u)->edit().displayText().empty());
		EXPECT_FALSE(vec->axis(0u)->isEnabled());
		EXPECT_TRUE(vec->axis(1u)->edit().displayText().empty());
		EXPECT_FALSE(vec->axis(1u)->isEnabled());
	}

	TEST_F(InputVec, BoundNaNIsNoChange) {
		make(3u);
		layout(333.F);
		vec->setValue(vector(std::numeric_limits<f64>::quiet_NaN(), 2., 3.));
		tick(window);
		tick(window);

		::hg::discard = vec->axis(0u)->clearLayoutPending();
		::hg::discard = vec->axis(0u)->clearRenderPending();

		vec->tick();

		EXPECT_FALSE(vec->axis(0u)->state().isLayoutOrRenderPending());
	}

	TEST_F(InputVec, MissingValueCommitsNoTypedText) {
		make(3u);
		vec->setValue(vector(1., 2., 3.));
		tick(window);

		router.focus(window, vec->axis(0u));
		text("5");
		vec->onBindingMissing(attr::InputData::value, true);
		tick(window);
		key(keys::enter);

		EXPECT_EQ(commits, 0u);
		EXPECT_EQ(vec->value(), vector(1., 2., 3.));
	}

	TEST_F(InputVec, MissingValueCommitsNothingOnBlur) {
		make(3u);
		vec->setValue(vector(1., 2., 3.));
		tick(window);

		router.focus(window, vec->axis(0u));
		text("5");
		vec->onBindingMissing(attr::InputData::value, true);
		tick(window);
		router.blur(window);

		EXPECT_EQ(commits, 0u);
		EXPECT_EQ(vec->value(), vector(1., 2., 3.));
	}

	TEST_F(InputVec, AxisResetWithoutDefaultKeepsTheScrub) {
		make(3u);
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);

		vec->axis(0u)->scrubBy(50.F, 0u);
		EXPECT_NE(vec->value(), vector(1., 2., 4.));
		vec->resetAxis(0u);
		vec->axis(0u)->endScrub(InputChangePhase::eCancel);

		EXPECT_EQ(vec->value(), vector(1., 2., 4.));
	}

	TEST_F(InputVec, LinkSkipsAValueWhichIsNotFinite) {
		make(3u);
		vec->setValue(vector(1., 1e300, 1.));
		vec->setLinked(true);

		commit(vec->axis(0u), "10000000000");

		EXPECT_EQ(vec->value(), vector(1e10, 1e300, 1e10));
	}

	TEST_F(InputVec, MissingVectorDoesNotReset) {
		make(3u);
		vec->setDefaultValue(vector(1., 1., 1.));
		vec->setValue(vector(2., 2., 2.));
		vec->onBindingMissing(attr::InputData::value, true);
		tick(window);

		vec->reset();
		vec->resetAxis(0u);

		EXPECT_EQ(commits, 0u);
		EXPECT_EQ(vec->value(), vector(2., 2., 2.));
	}

	TEST_F(InputVec, ResetAxisDuringAScrubForgetsTheEdit) {
		make(3u);
		vec->setDefaultValue(vector(1., 1., 1.));
		vec->setValue(vector(1., 2., 4.));
		vec->setLinked(true);
		vec->axis(0u)->scrubBy(20.F, 0u);
		vec->resetAxis(0u);

		vec->setValue(vector(2., 2., 2.));
		commit(vec->axis(0u), "4");
		EXPECT_EQ(vec->value(), vector(4., 4., 4.));
	}

	TEST_F(InputVec, LinkButtonFollowsTheVectorState) {
		make(3u);
		vec->linkButton()->onClick();
		EXPECT_TRUE(vec->isLinked());

		vec->disable();
		EXPECT_FALSE(vec->linkButton()->isEnabled());
		vec->enable();
		EXPECT_TRUE(vec->linkButton()->isEnabled());

		vec->setReadOnly(true);
		EXPECT_FALSE(vec->linkButton()->isEnabled());
		vec->setReadOnly(false);
		EXPECT_TRUE(vec->linkButton()->isEnabled());

		vec->onBindingMissing(attr::InputData::value, true);
		EXPECT_FALSE(vec->linkButton()->isEnabled());
		vec->onBindingMissing(attr::InputData::value, false);
		EXPECT_TRUE(vec->linkButton()->isEnabled());
	}

	TEST_F(InputVec, LinkedScrubKeepsRoundingInsideTheLimits) {
		make(3u);
		vec->setStep(1.);
		vec->setLimits(0., 100.);
		vec->setValue(vector(1., 11., 1.));
		vec->setLinked(true);

		// 11 * ((100 / 11) / 1) rounds to just past 100
		vec->axis(0u)->scrubBy(10000.F, 0u);

		EXPECT_EQ(vec->value().y, 100.);
	}

	TEST_F(InputVec, AxisResetAtTheDefaultEndsTheOpenEdit) {
		make(3u);
		vec->setDefaultValue(vector(1., 1., 1.));
		vec->setValue(vector(1., 1., 1.));
		router.focus(window, vec->axis(0u));
		text("5");

		vec->resetAxis(0u);

		EXPECT_FALSE(vec->axis(0u)->isEditing());
		EXPECT_EQ(vec->axis(0u)->edit().displayText(), "1");
		EXPECT_EQ(vec->value(), vector(1., 1., 1.));
	}

	TEST_F(InputVec, HighlightMarksEveryAxis) {
		make(3u);
		vec->setValue(vector(1.5, 2., 1.25));
		tick(window);

		EXPECT_TRUE(vec->highlightValue("1."));
		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_EQ(vec->axis(i)->valueText()->highlighted(), "1.") << i;
		}
		EXPECT_FALSE(vec->axis(1u)->highlightValue("1."));
	}

	TEST_F(InputVec, AxisLetterIsNoHit) {
		make(3u);
		vec->setValue(vector(1.5, 2., 1.25));
		tick(window);
		ASSERT_EQ(vec->letter(0u), "X");
		ASSERT_TRUE(vec->highlightValue("2"));

		EXPECT_FALSE(vec->highlightValue("x"));
	}

	TEST_F(InputVec, ClearedOnEveryAxis) {
		make(3u);
		vec->setValue(vector(1.5, 2., 1.25));
		tick(window);
		ASSERT_TRUE(vec->highlightValue("1."));

		EXPECT_FALSE(vec->highlightValue(""));
		for (u32 i = 0u; i < 3u; ++i) {
			EXPECT_TRUE(vec->axis(i)->valueText()->highlighted().empty()) << i;
		}
	}

	TEST_F(InputVec, ScrubOfAnAxisIsInUse) {
		make(3u);
		EXPECT_FALSE(vec->isInUse());

		vec->axis(1u)->scrubBy(20.F, 0u);
		EXPECT_TRUE(vec->isInUse());

		vec->axis(1u)->endScrub(InputChangePhase::eCommit);
		EXPECT_FALSE(vec->isInUse());
	}

	TEST(InputVecLimits, EditedAxisOutsideTheLimits) {
		const auto overlapping = uikit::linkedLimits({ 20., 1., 1. }, 0u, 3u, { 0., 10. });
		EXPECT_EQ(overlapping.x, 0.);
		EXPECT_EQ(overlapping.y, 10.);

		// No value of the edited axis keeps the second one inside, the own limits stay
		const auto disjoint = uikit::linkedLimits({ 100., 5., 5. }, 0u, 3u, { 5., 10. });
		EXPECT_EQ(disjoint.x, 5.);
		EXPECT_EQ(disjoint.y, 10.);
	}

	TEST(InputVecLimits, NarrowsToTheFirstAxisAtItsLimit) {
		const auto limits = uikit::linkedLimits({ 1., 2., 4. }, 0u, 3u, { 0., 10. });
		EXPECT_EQ(limits.x, 0.);
		EXPECT_EQ(limits.y, 2.5);
	}

	TEST(InputVecLimits, NegativeFactorSwapsTheBounds) {
		const auto limits = uikit::linkedLimits({ 1., -2., 0. }, 0u, 3u, { -10., 10. });
		EXPECT_EQ(limits.x, -5.);
		EXPECT_EQ(limits.y, 5.);
	}

	TEST(InputVecLimits, ZeroAndOutsideDoNotNarrow) {
		const auto zero = uikit::linkedLimits({ 0., 2., 4. }, 0u, 3u, { 0., 10. });
		EXPECT_EQ(zero.y, 10.);
		const auto others = uikit::linkedLimits({ 1., 0., 40. }, 0u, 3u, { 0., 10. });
		EXPECT_EQ(others.x, 0.);
		EXPECT_EQ(others.y, 10.);
	}

	TEST(InputVecLimits, TwoAxesIgnoreTheThird) {
		const auto limits = uikit::linkedLimits({ 1., 2., 100. }, 0u, 2u, { -inf, inf });
		EXPECT_EQ(limits.x, -inf);
		EXPECT_EQ(limits.y, inf);
		EXPECT_EQ(uikit::linkedLimits({ 1., 2., 8. }, 0u, 2u, { 0., 10. }).y, 5.);
	}
}
