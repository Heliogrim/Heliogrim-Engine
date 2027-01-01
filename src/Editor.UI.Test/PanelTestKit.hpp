#pragma once

#include <Editor.UI/Widget/ClickChip.hpp>
#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Engine.Reflow.Test/WidgetTestKit.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "FieldHost.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Assets.Database;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif
#endif

namespace hg::test {
	namespace eui = ::hg::editor::ui;
	using Names = ::hg::editor::ui::EditorUiComponentNames;

	/* An actor in a volatile domain; the first component is its root. */
	template <class... Components_>
	[[nodiscard]] VolatileActor<> spawnActor() {
		auto& registry = *engine::ActorModule::get()->getRegistry();
		auto created = CreateActor();
		((::hg::discard = created->addComponent<Components_>()), ...);
		auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
		return VolatileActor<> { std::move(moved) };
	}

	/* An actor in a volatile domain with two components of one type. */
	template <class Component_>
	struct ActorPair {
		VolatileActor<> actor;
		ptr<Component_> first;
		ptr<Component_> second;
	};

	template <class Component_>
	[[nodiscard]] ActorPair<Component_> spawnPair() {
		auto& registry = *engine::ActorModule::get()->getRegistry();
		auto created = CreateActor();
		::hg::discard = created->addComponent<HierarchyComponent>();
		auto* const first = &created->addComponent<Component_>().value();
		auto* const second = &created->addComponent<Component_>().value();

		auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
		return { VolatileActor<> { std::move(moved) }, first, second };
	}

	/* A registry of its own; the test engine has no asset module. */
	struct GeometryAssets {
		GeometryAssets() {
			registry.setup();
		}

		engine::assets::AssetRegistry registry {};
		size_t made = 0u;

		[[nodiscard]] StaticGeometryAssetHandle make(const size_t materialCount_) {
			const auto guid = generate_asset_guid();
			// The registry refuses a second asset at the same url
			const auto name = std::format("geometry-{}", ++made);
			auto materials = AutoArray<AssetGuid> {};
			for (auto idx = size_t { 0u }; idx < materialCount_; ++idx) {
				materials.emplace_back();
			}

			auto concrete = Arci<engine::assets::StaticGeometry>::create(
				AssetGuid { guid },
				StringView { name.c_str() },
				engine::assets::AssetReferenceUrl { engine::storage::ArchiveUrl {} },
				engine::assets::AssetUrl {
					engine::assets::AssetPath { "test" },
					engine::assets::AssetName { name.c_str() }
				},
				Vector<fs::Url> {},
				std::move(materials)
			);
			EXPECT_TRUE(
				registry.insert(
					engine::assets::system::AssetDescriptor { concrete->arci_from_this<engine::assets::Asset>() }
				)
			);

			auto database = AssetDatabase { nmpt<engine::assets::IAssetRegistry> { &registry } };
			return database.find<StaticGeometryAssetHandle>(guid).value;
		}
	};

	[[nodiscard]] inline sptr<engine::reflow::Widget> childOf(ref<const sptr<engine::reflow::Widget>> widget_, const size_t index_) {
		if (widget_ == nullptr) {
			return nullptr;
		}

		return *std::next(widget_->children()->begin(), static_cast<std::ptrdiff_t>(index_));
	}

	/* The text widget at or below root_ that shows exactly this text, null without one. */
	[[nodiscard]] inline sptr<engine::reflow::Widget> findText(
		ref<const sptr<engine::reflow::Widget>> root_,
		const std::string_view text_
	) {
		if (root_ == nullptr) {
			return nullptr;
		}

		if (const auto text = Cast<engine::reflow::uikit::Text>(root_);
			text != nullptr && std::string_view { text->getText() } == text_) {
			return root_;
		}

		for (const auto& child : *root_->children()) {
			if (auto found = findText(child, text_); found != nullptr) {
				return found;
			}
		}
		return nullptr;
	}

	[[nodiscard]] inline math::ivec2 middleOf(ref<const sptr<engine::reflow::Widget>> widget_) {
		const auto& state = widget_->getLayoutState();
		const auto middle = state.layoutOffset + state.layoutSize * 0.5F;
		return math::ivec2 { static_cast<int>(middle.x), static_cast<int>(middle.y) };
	}

	/* The input of the field row with this label at or below root_, null without one. */
	[[nodiscard]] inline sptr<engine::reflow::Widget> inputOf(
		ref<const sptr<engine::reflow::Widget>> root_,
		const std::string_view label_
	) {
		if (root_ == nullptr) {
			return nullptr;
		}

		const auto row = Cast<engine::reflow::uikit::FieldRow>(root_);
		if (row != nullptr && row->label() != nullptr &&
			std::string_view { row->label()->labelText()->getText() } == label_) {
			return childOf(row->controlColumn(), 0uz);
		}

		for (const auto& child : *root_->children()) {
			if (auto found = inputOf(child, label_); found != nullptr) {
				return found;
			}
		}

		return nullptr;
	}

	inline void type(ref<engine::reflow::uikit::InputFloat> input_, const StringView text_) {
		input_.setEditText(text_);
		input_.updateValueAndValidity(true, true);
	}

	/* A press and a release at the position, in a window the caller has registered. */
	inline void pressAt(
		ref<const sptr<engine::reflow::Window>> window_,
		const math::ivec2 at_,
		const u32 button_ = 1u
	) {
		for (const auto down : { true, false }) {
			::hg::discard = engine::reflow::WindowManager::get()->route(
				window_,
				engine::input::event::MouseButtonEvent { at_, button_, down, 0u }
			);
		}
	}

	inline void pressAt(ref<FieldHost> host_, const math::ivec2 at_, const u32 button_ = 1u) {
		pressAt(host_.window, at_, button_);
	}

	/* The same, with the window of the host registered for the click only. */
	inline void clickAt(ref<FieldHost> host_, const math::ivec2 at_, const u32 button_ = 1u) {
		const auto& manager = engine::reflow::WindowManager::get();
		manager->registerWindow(host_.window);
		pressAt(host_, at_, button_);
		manager->unregisterWindow(host_.window.get());
	}

	/* The widget and all above it are visible. */
	[[nodiscard]] inline bool isShown(ref<const sptr<engine::reflow::Widget>> widget_) {
		for (auto widget = widget_; widget != nullptr; widget = widget->parent()) {
			if (not widget->state().isVisible()) {
				return false;
			}
		}
		return true;
	}

	/* Focuses the search field below root_, which is empty, and types into it. */
	inline void typeSearch(
		ref<FieldHost> host_,
		ref<const sptr<engine::reflow::Widget>> root_,
		const StringView text_
	) {
		const auto fields = allOf<engine::reflow::uikit::SearchField>(root_);
		ASSERT_EQ(fields.size(), 1uz);
		const auto& manager = engine::reflow::WindowManager::get();
		manager->focus(host_.window, fields.front());
		::hg::discard = manager->route(host_.window, engine::input::event::TextInputEvent { String { text_ }, false });
	}

	/* Moves the local transform of the component. */
	inline void place(ptr<HierarchyComponent> component_, const f32 x_) {
		auto next = component_->getLocalTransform();
		next.location().setX(x_);
		component_->setLocalTransform(next);
	}

	[[nodiscard]] inline std::string titleOf(ref<const sptr<engine::reflow::Widget>> section_) {
		const auto header = Cast<eui::FoldHeader>(childOf(section_, 0));
		return std::string { header->titleText()->getText() };
	}

	/* The first text with the class at or below root_, null without one. */
	[[nodiscard]] inline sptr<engine::reflow::uikit::Text> textOf(
		ref<const sptr<engine::reflow::Widget>> root_,
		const StringView class_
	) {
		auto text = Cast<engine::reflow::uikit::Text>(root_);
		if (text != nullptr && root_->getStaticClassList().contains(class_)) {
			return text;
		}

		for (const auto& child : *root_->children()) {
			if (auto found = textOf(child, class_); found != nullptr) {
				return found;
			}
		}
		return nullptr;
	}

	/* The chips at or below root_ in order: the actor, the components, then "+N"; without "+ Add". */
	[[nodiscard]] inline std::vector<sptr<eui::ClickChip>> chipsOf(ref<const sptr<engine::reflow::Widget>> root_) {
		auto result = allOf<eui::ClickChip>(root_);
		std::erase_if(result, [](const auto& chip_) { return chip_->label() == "Add"; });
		return result;
	}

	/* The top and bottom of what root_ paints: its outermost surfaces, itself without one. */
	[[nodiscard]] inline math::vec2 paintedSpan(ref<const sptr<engine::reflow::Widget>> root_) {
		const auto spanOf = [](const auto& widget_) {
			const auto& state = widget_->getLayoutState();
			return math::vec2 { state.layoutOffset.y, state.layoutOffset.y + state.layoutSize.y };
		};

		auto result = Opt<math::vec2> {};
		const auto visit = [&](const auto& self_, const sptr<engine::reflow::Widget>& widget_) -> void {
			if (widget_ == nullptr || not widget_->state().isVisible() || widget_->getLayoutState().layoutSize.y <= 0.F) {
				return;
			}

			if (Cast<engine::reflow::uikit::Surface>(widget_) != nullptr) {
				const auto span = spanOf(widget_);
				result = result == None ? span : math::vec2 { std::min(result->x, span.x), std::max(result->y, span.y) };
				return;
			}

			if (const auto children = widget_->children()) {
				for (const auto& child : *children) {
					self_(self_, child);
				}
			}
		};
		visit(visit, root_);

		return result == None ? spanOf(root_) : *result;
	}

	/* The field rows without a height, or whose control is not in the middle of the label cell. */
	[[nodiscard]] inline std::vector<std::string> offCentreRows(
		ref<const std::vector<sptr<engine::reflow::uikit::FieldRow>>> rows_,
		ref<std::size_t> measured_
	) {
		auto result = std::vector<std::string> {};
		for (const auto& row : rows_) {
			if (row->getLayoutState().layoutSize.y <= 0.F) {
				result.push_back(std::format("{}: no height", row->getTag()));
				continue;
			}

			++measured_;

			const auto& cell = childOf(childOf(childOf(row, 1uz), 0uz), 0uz)->getLayoutState();
			const auto control = childOf(row->controlColumn(), 0uz);
			/* The mockup centres the whole cascade split, its track and the labels below, not what it paints. */
			const auto& box = control->getLayoutState();
			const auto span = Cast<engine::reflow::uikit::CascadeSplit>(control) != nullptr ?
				math::vec2 { box.layoutOffset.y, box.layoutOffset.y + box.layoutSize.y } :
				paintedSpan(control);
			const auto off = (span.x + span.y) * 0.5F - (cell.layoutOffset.y + cell.layoutSize.y * 0.5F);
			if (std::abs(off) <= 0.5F) {
				continue;
			}

			auto label = std::string {};
			if (row->label() != nullptr) {
				label = std::string { row->label()->labelText()->getText() };

			} else if (const auto text = textOf(row, engine::reflow::uikit::UikitComponentNames::fieldLabelText)) {
				label = std::string { text->getText() };
			}
			result.push_back(
				std::format("{}: off {} px, height {} in {}, {}", label, off, span.y - span.x, cell.layoutSize.y, control->getTag())
			);
		}
		return result;
	}

	class PropertyPanel : public ::testing::Test {
	protected:
		inline static uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;

		static void SetUpTestSuite() {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		}

		static void TearDownTestSuite() {
			_engine.reset();
		}

	protected:
		eui::EditorUiModel model;
		uptr<eui::PropertyController> controller;
		std::optional<FieldHost> host;
		sptr<eui::service::PropertyService> properties;

	protected:
		void SetUp() override {
			TestWindowManager::install();

			properties = make_sptr<eui::service::PropertyService>();
			eui::service::initPropertyService(*properties);
			controller = eui::makeProperty({ .editorUiModel = model, .service = properties });

			host.emplace();
			host->show(controller->getView().main);
		}

		void TearDown() override {
			host.reset();
			controller.reset();
			engine::reflow::WindowManager::destroy();
		}

		void select(ref<const VolatileActor<>> actor_) {
			model.scene.selected.set(eui::service::keyOf(nmpt<Actor> { actor_.get() }));
			// The first tick runs the watch, the second the section list, the third the fields it marked.
			host->tick();
			host->tick();
			host->tick();
			// Vector axes show what the bindings wrote
			host->reflow();
		}

		[[nodiscard]] std::vector<sptr<engine::reflow::Widget>> sections() const {
			const auto container = controller->getView().container.lock();
			auto result = std::vector<sptr<engine::reflow::Widget>> {};
			/* The box holds the body, which holds the list of the sections and the empty message. */
			for (const auto& child : *childOf(childOf(container, 0uz), 0uz)->children()) {
				result.push_back(child);
			}
			return result;
		}

		[[nodiscard]] std::vector<std::string> titles() const {
			auto result = std::vector<std::string> {};
			for (const auto& section : sections()) {
				result.emplace_back(titleOf(section));
			}
			return result;
		}

		/* Shows the panel again, below a provider with the editor theme. */
		void showThemed() {
			auto themes = Vector<engine::reflow::theming::Theme> {};
			themes.emplace_back(eui::makeEditorTheme({}));
			auto provider = make_sptr<engine::reflow::uikit::ThemeProvider>();
			/* The window releases main first, else showing the provider detaches it again. */
			host->show(provider);
			provider->setChild(controller->getView().main);
			provider->setProviderThemes(::hg::move(themes));
			provider->cascadeContextChange(false);
		}

		/* A themed window of 400 which stays registered, so popups can open. */
		void showRegistered(const f32 height_) {
			/* Popups take the themes of the window, not those of a ThemeProvider in it. */
			auto themes = Vector<engine::reflow::theming::Theme> {};
			themes.emplace_back(eui::makeEditorTheme({}));
			host->window->setProviderThemes(::hg::move(themes));
			host->window->cascadeContextChange(false);
			host->resize(math::vec2 { 400.F, height_ });
			showThemed();
			engine::reflow::WindowManager::get()->registerWindow(host->window);
		}

		/* The actor, locked, in a themed window of 400 which stays registered and where not all chips fit. */
		void showLockedHeader(ref<const VolatileActor<>> actor_, const f32 height_) {
			showRegistered(height_);
			select(actor_);

			/* Without a font a chip is only as wide as its padding. */
			const auto chips = chipsOf(controller->getView().main);
			for (auto i = 1uz; i + 1uz < chips.size(); ++i) {
				chips[i]->set<engine::reflow::attr::BoxLayout::minWidth>(
					engine::reflow::ReflowUnit { engine::reflow::ReflowUnitType::eAbsolute, 60.F }
				);
			}
			controller->getModel().setLocked(true, model.scene.selected, controller->getView().main);
			host->tick(std::chrono::milliseconds { 250 });
			host->tick();
			host->tick();
			host->reflow();
		}

		/* Of the head: IDE, lock, more. */
		[[nodiscard]] std::vector<sptr<engine::reflow::uikit::ActionButton>> headButtons() const {
			auto result = std::vector<sptr<engine::reflow::uikit::ActionButton>> {};
			const auto name = headText(Names::propertyHeadName);
			if (name == nullptr) {
				return result;
			}

			for (const auto& child : *name->parent()->children()) {
				if (auto button = Cast<engine::reflow::uikit::ActionButton>(child); button != nullptr) {
					result.push_back(std::move(button));
				}
			}
			return result;
		}

		/* Null while the head is hidden. */
		[[nodiscard]] sptr<engine::reflow::uikit::Text> headText(const StringView class_) const {
			return textOf(controller->getView().main, class_);
		}

		/* Name and type as the head shows them, empty while hidden. */
		[[nodiscard]] std::pair<std::string, std::string> head() const {
			const auto name = headText(Names::propertyHeadName);
			const auto type = headText(Names::propertyHeadType);
			if (name == nullptr || type == nullptr) {
				return {};
			}

			return { std::string { name->getText() }, std::string { type->getText() } };
		}

		[[nodiscard]] sptr<engine::reflow::uikit::ActionButton> ideButton() const {
			const auto buttons = headButtons();
			return buttons.empty() ? nullptr : buttons.front();
		}
	};
}
