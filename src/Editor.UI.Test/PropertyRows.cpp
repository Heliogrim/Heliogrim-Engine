#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/Functional/FnRef.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"
#include "WidgetLookup.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Input;
import Engine.Physics.Components;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim.Actors;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;
using hg::editor::ui::service::bindField;
using hg::editor::ui::service::bindVector;
using hg::editor::ui::service::keyOf;

namespace service = ::hg::editor::ui::service;
namespace eui = ::hg::editor::ui;

namespace hg::test {
	namespace {
		[[nodiscard]] math::dvec3 readExtent(ref<const BoxShapeCollisionComponent> box_);

		[[nodiscard]] f32& axisOf(ref<BoxShapeCollisionComponent> box_ [[clang::lifetimebound]], u32 axis_);

	}

	class PropertyRowsFixture :
		public ::testing::Test {
	protected:
		inline static uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;

		static void SetUpTestSuite() {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		}

		static void TearDownTestSuite() {
			_engine.reset();
		}

		ActorPair<BoxShapeCollisionComponent> boxes = spawnPair<BoxShapeCollisionComponent>();
		Signal<acs::ComponentKey> key { keyOf(boxes.first) };
		const sptr<service::PropertyTarget> target = make_sptr<service::PropertyTarget>(key.source());
		sptr<uikit::InputVec> input = uikit::makeInputVec(3u, "m", nullptr);
		std::vector<u32> written;
		FieldHost host;

		void bindExtent() {
			bindVector<BoxShapeCollisionComponent>(
				*input,
				target,
				readExtent,
				[this](ref<BoxShapeCollisionComponent> box_, const u32 axis_, const f64 value_) {
					written.emplace_back(axis_);
					axisOf(box_, axis_) = static_cast<f32>(value_);
				}
			);
		}

		[[nodiscard]] sptr<Widget> makeRow() {
			const auto context = service::PropertyContext { target };
			return service::makeVectorRow(context, "Extent", input);
		}

		/* The axes take a bound value only in the reflow pass after the binding. */
		void show(ref<const sptr<Widget>> widget_) {
			host.show(widget_);
			host.reflow();
		}

		void poll() {
			host.tick(std::chrono::milliseconds { 250 });
			host.reflow();
		}

		void setExtent(const f32 x_, const f32 y_, const f32 z_) {
			boxes.first->extent = math::Vector3f32 { x_, y_, z_ };
		}

		void expectExtent(ref<const BoxShapeCollisionComponent> box_, const f32 x_, const f32 y_, const f32 z_) {
			EXPECT_EQ(box_.extent.x, x_);
			EXPECT_EQ(box_.extent.y, y_);
			EXPECT_EQ(box_.extent.z, z_);
		}
	};

	class VectorRows :
		public PropertyRowsFixture {};

	class PropertyDefaults :
		public PropertyRowsFixture {};

	class AxisMenu :
		public PropertyRowsFixture {
	protected:
		[[nodiscard]] static eui::ContextMenuProvider& providerOf(ref<const sptr<Widget>> row_) {
			return *Cast<eui::ContextMenuProvider>(row_);
		}

		/* Runs the menu of the row and returns whether it offers each reset. */
		[[nodiscard]] static std::array<bool, 3> offers(ref<const sptr<Widget>> row_) {
			const auto provider = Cast<eui::ContextMenuProvider>(row_);
			if (provider == nullptr) {
				return {};
			}

			auto builder = eui::MenuBuilder {};
			::hg::discard = provider->invokeOnContextMenu(ContextMenuEvent { builder });
			const auto menu = sptr<Widget> { builder.construct() };
			return {
				findText(menu, "Reset X") != nullptr,
				findText(menu, "Reset Y") != nullptr,
				findText(menu, "Reset Z") != nullptr
			};
		}

		/* Opens the menu, runs `between_` and clicks the item. */
		void pick(ref<const sptr<Widget>> row_, const std::string_view item_, const FnRef<void()> between_ = [] {}) {
			auto builder = eui::MenuBuilder {};
			ASSERT_EQ(providerOf(row_).invokeOnContextMenu(ContextMenuEvent { builder }), EventResponse::eHandled);
			const auto menu = sptr<Widget> { builder.construct() };

			/* A click on a menu item closes its popup through the manager. */
			TestWindowManager::install();
			auto menuHost = FieldHost {};
			menuHost.show(menu);
			const auto found = rowOf(findText(menu, item_));
			ASSERT_NE(found, nullptr);

			between_();
			clickAt(menuHost, middleOf(found));
			WindowManager::destroy();
		}
	};

	class Reasons :
		public PropertyRowsFixture {
	protected:
		/* Rests the pointer on the shown row for longer than the delay of the service. */
		void hover(ref<uikit::TooltipService> tooltips_, ref<const sptr<Widget>> row_) {
			auto router = EventRouter {};
			router.addObserver(&tooltips_);
			router.registerWindow(host.window);
			const auto& layout = row_->getLayoutState();
			router.route(
				host.window,
				engine::input::event::MouseMoveEvent {
					layout.layoutOffset + layout.layoutSize * 0.5F, math::fvec2 { 0.F }, 0u, 0u
				}
			);
			tooltips_.tick(host.now);
			tooltips_.tick(host.now + std::chrono::milliseconds { 500 });
			router.removeObserver(&tooltips_);
		}
	};

	TEST_F(VectorRows, OneCommitWritesOnlyTheEditedAxis) {
		setExtent(1.F, 2.F, 3.F);
		bindExtent();
		show(input);

		setExtent(1.F, 5.F, 3.F);
		type(*input->axis(0u), "9");

		expectExtent(*boxes.first, 9.F, 5.F, 3.F);
		EXPECT_EQ(written, std::vector<u32> { 0u });
	}

	TEST_F(VectorRows, ScrubBackToTheStartRestoresIt) {
		setExtent(1.F, 2.F, 3.F);
		bindExtent();
		show(input);
		const auto x = input->axis(0u);

		x->scrubBy(30.F, 0u);
		ASSERT_NE(boxes.first->extent.x, 1.F);
		host.tick(std::chrono::milliseconds { 250 });
		/* A scrub takes the offset from its start. */
		x->scrubBy(0.F, 0u);
		x->endScrub(InputChangePhase::eCommit);

		expectExtent(*boxes.first, 1.F, 2.F, 3.F);
	}

	TEST_F(VectorRows, CancelledScrubRestoresIt) {
		setExtent(1.F, 2.F, 3.F);
		bindExtent();
		show(input);
		const auto x = input->axis(0u);

		x->scrubBy(30.F, 0u);
		ASSERT_NE(boxes.first->extent.x, 1.F);
		host.tick(std::chrono::milliseconds { 250 });
		x->endScrub(InputChangePhase::eCancel);

		expectExtent(*boxes.first, 1.F, 2.F, 3.F);
	}

	/* The slot is not updated during a scrub, the base must not be either. */
	TEST_F(VectorRows, ScrubKeepsAMovingAxis) {
		setExtent(1.F, 2.F, 3.F);
		bindExtent();
		show(input);
		const auto x = input->axis(0u);

		x->scrubBy(30.F, 0u);
		boxes.first->extent.y = 5.F;
		host.tick(std::chrono::milliseconds { 250 });
		host.tick();
		x->scrubBy(40.F, 0u);
		x->endScrub(InputChangePhase::eCommit);

		EXPECT_EQ(boxes.first->extent.y, 5.F);
	}

	TEST_F(VectorRows, EditForAnOldSubjectIsDropped) {
		setExtent(1.F, 2.F, 3.F);
		boxes.second->extent = math::Vector3f32 { 4.F, 5.F, 6.F };
		bindExtent();
		show(input);
		const auto x = input->axis(0u);

		x->setEditText("9");
		key.set(keyOf(boxes.second));
		host.tick();
		host.tick();
		x->updateValueAndValidity(true, true);
		poll();

		expectExtent(*boxes.first, 1.F, 2.F, 3.F);
		expectExtent(*boxes.second, 4.F, 5.F, 6.F);
		EXPECT_TRUE(written.empty());
		EXPECT_EQ(input->value().x, 4.0);
		EXPECT_EQ(input->value().y, 5.0);
	}

	TEST_F(VectorRows, RemovedComponentDoesNotRedirectAnEdit) {
		setExtent(1.F, 2.F, 3.F);
		boxes.second->extent = math::Vector3f32 { 4.F, 5.F, 6.F };
		bindExtent();
		show(input);
		const auto x = input->axis(0u);

		x->setEditText("9");
		boxes.actor->destroyComponent(*boxes.first);
		key.set(keyOf(boxes.second));
		host.tick(std::chrono::milliseconds { 250 });
		host.tick();
		x->updateValueAndValidity(true, true);

		expectExtent(*boxes.second, 4.F, 5.F, 6.F);
		EXPECT_TRUE(written.empty());
	}

	TEST_F(VectorRows, UntouchedNanAxisIsNotWritten) {
		setExtent(1.F, std::numeric_limits<f32>::quiet_NaN(), 3.F);
		bindExtent();
		show(input);

		type(*input->axis(0u), "9");

		EXPECT_EQ(written, std::vector<u32> { 0u });
	}

	TEST_F(PropertyDefaults, DefaultComesFromANewComponent) {
		bindExtent();
		show(input);
		EXPECT_FALSE(input->isChanged());

		setExtent(2.F, 1.F, 1.F);
		poll();
		EXPECT_TRUE(input->isChanged());

		input->reset();

		/* One edit, of the axis which left its default. */
		EXPECT_EQ(written, std::vector<u32> { 0u });
		expectExtent(*boxes.first, 1.F, 1.F, 1.F);
	}

	TEST_F(PropertyDefaults, ScalarFieldsHaveOne) {
		const auto scalar = uikit::makeInputFloat();
		bindField<BoxShapeCollisionComponent>(
			*scalar,
			target,
			[](ref<const BoxShapeCollisionComponent> box_) { return static_cast<f64>(box_.extent.x); }
		);
		setExtent(2.F, 1.F, 1.F);
		host.show(scalar);

		EXPECT_TRUE(scalar->isChanged());
	}

	TEST_F(PropertyDefaults, ActorFieldsHaveNone) {
		key.set(keyOf(boxes.actor.get()));
		const auto scalar = uikit::makeInputFloat();
		bindField<Actor>(*scalar, target, [](ref<const Actor>) { return 5.0; });
		host.show(scalar);

		ASSERT_EQ(scalar->value(), 5.0);
		EXPECT_FALSE(scalar->isChanged());
	}

	TEST_F(AxisMenu, ListsOnlyChangedAxes) {
		setExtent(2.F, 1.F, 3.F);
		bindExtent();
		const auto row = makeRow();
		show(row);

		EXPECT_EQ(offers(row), (std::array { true, false, true }));
	}

	TEST_F(AxisMenu, UnchangedVectorOpensNoMenu) {
		setExtent(1.F, 1.F, 1.F);
		bindExtent();
		const auto row = makeRow();
		show(row);

		EXPECT_EQ(service::ContextService {}.buildContextMenu(*host.window, *row), nullptr);
	}

	TEST_F(AxisMenu, OpensAPopupOnlyWithAnEntry) {
		setExtent(1.F, 1.F, 1.F);
		bindExtent();
		const auto row = makeRow();
		show(row);
		TestWindowManager::install();
		const auto service = service::ContextService {};

		providerOf(row).openContextMenu(service, host.window, math::vec2 { 0.F });
		EXPECT_FALSE(WindowManager::get()->hasOpenPopup(host.window.get()));

		setExtent(2.F, 1.F, 1.F);
		poll();
		providerOf(row).openContextMenu(service, host.window, math::vec2 { 0.F });
		EXPECT_TRUE(WindowManager::get()->hasOpenPopup(host.window.get()));

		WindowManager::destroy();
	}

	TEST_F(AxisMenu, ResetsOneAxis) {
		setExtent(2.F, 4.F, 3.F);
		bindExtent();
		const auto row = makeRow();
		show(row);
		ASSERT_NE(Cast<eui::ContextMenuProvider>(row), nullptr);

		pick(row, "Reset Y");

		expectExtent(*boxes.first, 2.F, 1.F, 3.F);
		EXPECT_EQ(written, std::vector<u32> { 1u });
	}

	TEST_F(AxisMenu, ReadOnlyRowOffersNothing) {
		setExtent(2.F, 4.F, 3.F);
		bindExtent();
		input->setReadOnly(true);
		const auto row = makeRow();
		show(row);
		ASSERT_NE(Cast<eui::ContextMenuProvider>(row), nullptr);

		EXPECT_EQ(offers(row), (std::array { false, false, false }));
	}

	TEST_F(AxisMenu, DoesNothingAfterTheRowTurnedReadOnly) {
		setExtent(2.F, 4.F, 3.F);
		bindExtent();
		const auto row = makeRow();
		show(row);
		ASSERT_NE(Cast<eui::ContextMenuProvider>(row), nullptr);

		pick(row, "Reset Y", [&] { input->setReadOnly(true); });

		expectExtent(*boxes.first, 2.F, 4.F, 3.F);
		EXPECT_TRUE(written.empty());
	}

	TEST_F(AxisMenu, DoesNothingAfterTheTargetChanged) {
		setExtent(2.F, 4.F, 3.F);
		boxes.second->extent = math::Vector3f32 { 4.F, 5.F, 6.F };
		bindExtent();
		const auto row = makeRow();
		show(row);
		ASSERT_NE(Cast<eui::ContextMenuProvider>(row), nullptr);

		pick(row, "Reset Y", [&] {
			key.set(keyOf(boxes.second));
			host.tick();
			host.tick();
		});

		expectExtent(*boxes.first, 2.F, 4.F, 3.F);
		expectExtent(*boxes.second, 4.F, 5.F, 6.F);
		EXPECT_TRUE(written.empty());
	}

	TEST_F(AxisMenu, OpensFromTheNumberField) {
		setExtent(2.F, 1.F, 1.F);
		bindExtent();
		const auto row = makeRow();
		show(row);

		/* A right button up bubbles from the number field up to the provider of the row. */
		auto widget = sptr<Widget> { input->axis(0u) };
		while (widget != nullptr && widget != row) {
			const auto up = engine::input::event::MouseButtonEvent { math::ivec2 {}, 3u, false, 0u };
			EXPECT_NE(widget->invokeOnMouseButtonUp(up).response, EventResponse::eConsumed);
			widget = widget->parent();
		}
		ASSERT_EQ(widget, row);

		const auto menu = sptr<Widget> {
			service::ContextService {}.buildContextMenu(*host.window, *input->axis(0u))
		};
		EXPECT_NE(findText(menu, "Reset X"), nullptr);
	}

	TEST_F(Reasons, LockedRowShowsItsReason) {
		const auto owner = make_sptr<uikit::TooltipService>();
		auto& tooltips = *owner;
		const auto context = service::PropertyContext { target, owner };
		const auto row = makeRow();
		service::explain(context, row, "Locked by the asset");
		show(row);

		hover(tooltips, row);

		ASSERT_TRUE(tooltips.isOpen());
		EXPECT_NE(findText(host.window->layers().back()->host.lock(), "Locked by the asset"), nullptr);
	}

	TEST_F(Reasons, WithoutAServiceNothingHappens) {
		auto tooltips = uikit::TooltipService {};
		const auto row = makeRow();
		tooltips.attach(row, uikit::TooltipContent { .text = String { "Earlier" }, .kbd = {} });
		service::explain(service::PropertyContext { target }, row, "Locked");
		show(row);
		hover(tooltips, row);
		ASSERT_TRUE(tooltips.isOpen());
		EXPECT_NE(findText(host.window->layers().back()->host.lock(), "Earlier"), nullptr);
	}

	TEST_F(Reasons, RowBuiltAfterTheServiceIsGoneKeepsItsEarlierTooltip) {
		auto owner = make_sptr<uikit::TooltipService>();
		const auto context = service::PropertyContext { target, owner };
		const auto observed = wptr<uikit::TooltipService> { owner };
		owner.reset();
		ASSERT_TRUE(observed.expired());

		const auto row = makeRow();
		/* The destroyed service cannot be ticked, a fresh one routes the hover. */
		auto tooltips = uikit::TooltipService {};
		tooltips.attach(row, uikit::TooltipContent { .text = String { "Earlier" }, .kbd = {} });
		service::explain(context, row, "Locked");
		show(row);
		hover(tooltips, row);

		ASSERT_TRUE(tooltips.isOpen());
		EXPECT_NE(findText(host.window->layers().back()->host.lock(), "Earlier"), nullptr);
		EXPECT_EQ(findText(host.window->layers().back()->host.lock(), "Locked"), nullptr);
	}

	TEST_F(Reasons, ContextOutlivingItsControllerHasNoService) {
		auto model = eui::EditorUiModel {};
		auto properties = make_sptr<service::PropertyService>();
		auto context = std::optional<service::PropertyContext> {};
		properties->registerProperty(
			service::Property {
				.debugName = "Probe",
				.section = "Probe",
				.selector = service::Property::selector_fn { [](service::Property::selector_fn_arg) { return true; } },
				.view = [&context](ref<const service::PropertyContext> context_) -> SharedPtr<Widget> {
					context.emplace(context_);
					return make_sptr<uikit::VerticalLayout>();
				}
			}
		);
		auto tooltips = make_sptr<uikit::TooltipService>();
		auto controller = eui::makeProperty({ .editorUiModel = model, .service = properties, .tooltips = tooltips });

		host.show(controller->getView().main);
		model.scene.selected.set(keyOf(boxes.first));
		host.tick(std::chrono::milliseconds { 250 });
		host.tick();

		ASSERT_TRUE(context.has_value());
		ASSERT_EQ(context->tooltips.lock(), tooltips);
		controller.reset();
		ASSERT_EQ(context->tooltips.lock(), tooltips);
		const auto row = makeRow();
		service::explain(*context, row, "Locked");
		show(row);
		hover(*tooltips, row);
		EXPECT_TRUE(tooltips->isOpen());

		tooltips.reset();
		EXPECT_TRUE(context->tooltips.expired());
	}

	/**/

	namespace {
		math::dvec3 readExtent(ref<const BoxShapeCollisionComponent> box_) {
			return math::dvec3 { box_.extent.x, box_.extent.y, box_.extent.z };
		}

		f32& axisOf(ref<BoxShapeCollisionComponent> box_, const u32 axis_) {
			return axis_ == 0u ? box_.extent.x : axis_ == 1u ? box_.extent.y : box_.extent.z;
		}
	}
}
