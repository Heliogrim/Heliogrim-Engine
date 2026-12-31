#pragma once

#include "FieldHost.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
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
	inline void pressAt(ref<FieldHost> host_, const math::ivec2 at_, const u32 button_ = 1u) {
		for (const auto down : { true, false }) {
			::hg::discard = engine::reflow::WindowManager::get()->route(
				host_.window,
				engine::input::event::MouseButtonEvent { at_, button_, down, 0u }
			);
		}
	}

	/* The same, with the window of the host registered for the click only. */
	inline void clickAt(ref<FieldHost> host_, const math::ivec2 at_, const u32 button_ = 1u) {
		const auto& manager = engine::reflow::WindowManager::get();
		manager->registerWindow(host_.window);
		pressAt(host_, at_, button_);
		manager->unregisterWindow(host_.window.get());
	}

	/* The allocations of this thread, always zero without the gate. */
	[[nodiscard]] inline u64 allocations() noexcept {
		#if defined(HG_ALLOC_GATE)
		return engine::memory::gate::thisThread().totalAllocs;
		#else
		return 0u;
		#endif
	}
}
