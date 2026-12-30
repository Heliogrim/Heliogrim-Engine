#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif
#endif

namespace hg::test {
	/* The allocations of this thread, always zero without the gate. */
	[[nodiscard]] inline u64 allocations() noexcept {
		#if defined(HG_ALLOC_GATE)
		return engine::memory::gate::thisThread().totalAllocs;
		#else
		return 0u;
		#endif
	}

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

	inline void type(ref<engine::reflow::uikit::InputFloat> input_, const StringView text_) {
		input_.setEditText(text_);
		input_.updateValueAndValidity(true, true);
	}

	[[nodiscard]] inline sptr<engine::reflow::Widget> childOf(ref<const sptr<engine::reflow::Widget>> widget_, const size_t index_) {
		return *std::next(widget_->children()->begin(), static_cast<std::ptrdiff_t>(index_));
	}
}
