#include "pch.h"

/**/

#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"
#include "PropertyFixture.hpp"

import Editor.UI;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim.Actors;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace service = ::hg::editor::ui::service;

namespace hg::test {
	class LightDirection :
		public LightFields {
	protected:
		ActorPair<DirectionalLightComponent> lights = spawnPair<DirectionalLightComponent>();
		Signal<acs::ComponentKey> key { service::keyOf(lights.first) };
		sptr<service::PropertyTarget> target = make_sptr<service::PropertyTarget>(key.source());
		sptr<uikit::DirectionField> field = uikit::makeDirectionField();
		FieldHost host;

		LightDirection() {
			service::bindLightDirection(*field, target);
		}

		/* One frame shows the light */
		void show() {
			showThemed(host, field);
			host.frames(1u);
		}

		void expectShown(const f64 azimuth_, const f64 elevation_) const {
			EXPECT_EQ(field->value(), (math::dvec2 { azimuth_, elevation_ }));
		}

		/* Drags part_ from its middle by 30 px, runs during_, and ends with Esc or by letting go */
		void drag(ref<const sptr<engine::reflow::Widget>> part_, const bool cancel_, FnRef<void()> during_) {

			ASSERT_GT(part_->getLayoutState().layoutSize.x, 0.F);
			const auto at = middleOf(part_);

			TestWindowManager::install();
			{
				const auto& manager = WindowManager::get();
				manager->registerWindow(host.window);

				button(host, at, true);
				manager->route(
					host.window,
					engine::input::event::MouseMoveEvent {
						math::fvec2 { static_cast<f32>(at.x + 30), static_cast<f32>(at.y) }, math::fvec2 { 0.F }, 1u, 0u
					}
				);
				host.frames(1u);
				during_();

				if (cancel_) {
					::hg::discard = part_->invokeOnKeyDown(
						engine::input::event::KeyboardEvent { engine::input::key::escape, true, 0u }
					);
				}
				button(host, at, false);
				manager->unregisterWindow(host.window.get());
			}
			WindowManager::destroy();

			host.frames(1u);
		}
	};

	TEST_F(LightDirection, ShownMatchesTheRenderedDirection) {

		for (auto azimuth = 0; azimuth < 360; azimuth += 5) {
			for (auto elevation = -90; elevation <= 90; elevation += 5) {
				const auto angles = math::dvec2 { static_cast<f64>(azimuth), static_cast<f64>(elevation) };
				/* The ray of DirectionalLightModel */
				const auto ray = service::lightRotatorOf(angles).rotated(math::vec3_down);
				const auto sun = uikit::directionOf(angles);

				EXPECT_NEAR(ray.x, -sun.x, 1e-6) << azimuth << " " << elevation;
				EXPECT_NEAR(ray.y, -sun.y, 1e-6) << azimuth << " " << elevation;
				EXPECT_NEAR(ray.z, -sun.z, 1e-6) << azimuth << " " << elevation;
			}
		}

		const auto east = service::lightRotatorOf(math::dvec2 { 90., 30. });
		EXPECT_NEAR(east.pitch(), 0.F, 1e-6F);
		EXPECT_EQ(east.yaw(), 0.F);
		EXPECT_NEAR(east.roll(), -math::pi_f / 3.F, 1e-6F);

		const auto yawed = service::lightAnglesOf(math::Rotator { 0.26F, 0.5236F, 0.3F });
		EXPECT_NEAR(yawed.x, 326.6, 0.1);
		EXPECT_NEAR(yawed.y, 62.3, 0.1);
	}

	TEST_F(LightDirection, ZenithIsExact) {
		const auto rotator = service::lightRotatorOf(math::dvec2 { 142., 90. });
		EXPECT_EQ(rotator, (math::Rotator { 0.F, 0.F, 0.F }));
		EXPECT_EQ(rotator.rotated(math::vec3_down), math::vec3_down);
	}

	TEST_F(LightDirection, StraightBelowIgnoresTheAzimuth) {
		EXPECT_EQ(
			service::lightRotatorOf(math::dvec2 { 142., -90. }),
			service::lightRotatorOf(math::dvec2 { 0., -90. })
		);
	}

	/* Written by someone else, so no memory of the binding hides the rounding of f32 */
	TEST_F(LightDirection, ForeignPoleReadsAzimuthZero) {

		struct Pole {
			math::Rotator rotator;
			f64 elevation;
		};

		const auto poles = std::array {
			Pole { math::Rotator { math::pi_f, 0.F, 0.F }, -90. },
			Pole { math::Rotator { math::pi_f, 0.5F, 0.F }, -90. },
			Pole { math::Rotator { 0.F, 0.5F, 0.F }, 90. },
			Pole { math::Rotator { math::pi_f, 0.F, math::pi_f }, 90. }
		};

		show();
		for (const auto& pole : poles) {
			lights.first->setDirection(pole.rotator);
			host.frames(1u);
			expectShown(0., pole.elevation);
		}
	}

	TEST_F(LightDirection, BoundFieldKeepsWhatWasTyped) {
		show();
		type(*field->number(0u), "142");
		host.frames(10u);
		expectShown(142., 90.);

		type(*field->number(1u), "30");
		host.frames(10u);
		expectShown(142., 30.);
		EXPECT_EQ(lights.first->getDirection(), service::lightRotatorOf(math::dvec2 { 142., 30. }));
	}

	TEST_F(LightDirection, TypedNumberRepairsANanRotator) {
		constexpr auto nan = std::numeric_limits<f32>::quiet_NaN();
		lights.first->setDirection(math::Rotator { nan, nan, nan });
		show();

		type(*field->number(0u), "90");
		host.frames(1u);

		const auto rotator = lights.first->getDirection();
		EXPECT_TRUE(std::isfinite(rotator.pitch()));
		EXPECT_TRUE(std::isfinite(rotator.yaw()));
		EXPECT_TRUE(std::isfinite(rotator.roll()));
		/* The NaN reads as straight below */
		expectShown(90., -90.);
	}

	TEST_F(LightDirection, ResetAtThePoleWritesNothing) {
		show();
		type(*field->number(0u), "142");
		type(*field->number(1u), "90");
		host.frames(1u);
		const auto before = lights.first->getDirection();
		expectShown(142., 90.);

		EXPECT_EQ(target->resetAll(), 0u);
		EXPECT_EQ(lights.first->getDirection(), before);
		host.frames(1u);
		expectShown(0., 90.);
	}

	TEST_F(LightDirection, DefaultComesFromANewLight) {
		ASSERT_NE(field->defaultValue(), None);
		EXPECT_EQ(*field->defaultValue(), (math::dvec2 { 0., 90. }));

		lights.first->setDirection(service::lightRotatorOf(math::dvec2 { 142., 30. }));
		show();
		expectShown(142., 30.);

		EXPECT_EQ(target->resetAll(), 1u);
		EXPECT_EQ(lights.first->getDirection(), (math::Rotator { 0.F, 0.F, 0.F }));
	}

	TEST_F(LightDirection, EscRestoresTheExactRotator) {
		show();
		/* Neither is one lightRotatorOf would write */
		for (const auto& rotator : { math::Rotator { 0.26F, 0.F, 7.F }, math::Rotator { 0.26F, 0.5236F, 0.3F } }) {
			lights.first->setDirection(rotator);
			host.frames(1u);

			drag(field->globe(), true, [&] { EXPECT_NE(lights.first->getDirection(), rotator); });
			EXPECT_EQ(lights.first->getDirection(), rotator);
		}
	}

	TEST_F(LightDirection, SwitchingTheLightDuringAnEditLeavesTheNewOne) {
		const auto other = math::Rotator { 0.26F, 0.5236F, 0.3F };
		lights.second->setDirection(other);

		for (const auto cancel : { false, true }) {
			lights.first->setDirection(other);
			key.set(service::keyOf(lights.first));
			show();

			auto dragged = math::Rotator {};
			drag(field->globe(), cancel, [&] {
				dragged = lights.first->getDirection();
				key.set(service::keyOf(lights.second));
				host.frames(1u);
			});
			EXPECT_EQ(lights.second->getDirection(), other);
			/* The panel settles first, without that the first light keeps the dragged value */
			EXPECT_NE(dragged, other);
			EXPECT_EQ(lights.first->getDirection(), dragged);
		}
	}

	TEST_F(LightDirection, EscOfANumberScrubRestoresTheExactRotator) {
		const auto rotator = math::Rotator { 0.26F, 0.5236F, 0.3F };
		show();
		for (const auto axis : { 0u, 1u }) {
			lights.first->setDirection(rotator);
			host.frames(1u);

			drag(field->number(axis), true, [&] { EXPECT_NE(lights.first->getDirection(), rotator); });
			EXPECT_EQ(lights.first->getDirection(), rotator) << axis;
		}
	}

	TEST_F(LightDirection, SettlingBeforeASwitchRestoresTheOldLight) {
		const auto start = math::Rotator { 0.26F, 0.5236F, 0.3F };
		const auto other = math::Rotator { 0.26F, 0.F, 7.F };
		lights.first->setDirection(start);
		lights.second->setDirection(other);
		show();

		drag(field->globe(), false, [&] {
			EXPECT_NE(lights.first->getDirection(), start);
			settleEdits(field);
			key.set(service::keyOf(lights.second));
			host.frames(1u);
		});
		EXPECT_EQ(lights.first->getDirection(), start);
		EXPECT_EQ(lights.second->getDirection(), other);
	}

	/* The panel settles before a reset, these hold for a caller that does not */
	TEST_F(LightDirection, ResetDuringADragKeepsTheStartForEsc) {
		const auto rotator = math::Rotator { 0.26F, 0.5236F, 0.3F };
		lights.first->setDirection(rotator);
		show();

		drag(field->globe(), true, [&] { ::hg::discard = target->resetAll(); });
		EXPECT_EQ(lights.first->getDirection(), rotator);
	}

	TEST_F(LightDirection, ResetAfterASwitchDuringADragIgnoresTheStartOfTheOldLight) {
		/* A pole, so its angles are those of the default */
		lights.first->setDirection(math::Rotator { 0.F, 0.5F, 0.F });
		lights.second->setDirection(math::Rotator { 0.26F, 0.5236F, 0.3F });
		show();

		drag(field->globe(), false, [&] {
			key.set(service::keyOf(lights.second));
			::hg::discard = target->resetAll();
			EXPECT_EQ(lights.second->getDirection(), (math::Rotator { 0.F, 0.F, 0.F }));
		});
	}

	TEST_F(LightDirection, DefaultIsThatOfANewLightWithoutALight) {
		auto none = Signal<acs::ComponentKey> { acs::ComponentKey {} };
		const auto unbound = make_sptr<service::PropertyTarget>(none.source());
		const auto other = uikit::makeDirectionField();
		service::bindLightDirection(*other, unbound);

		ASSERT_NE(other->defaultValue(), None);
		EXPECT_EQ(*other->defaultValue(), (math::dvec2 { 0., 90. }));
	}
}
