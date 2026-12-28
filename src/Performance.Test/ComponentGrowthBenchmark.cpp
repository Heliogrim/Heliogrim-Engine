#include "pch.h"

/**/

#include <cstdio>

#include "Timer.hpp"
#include "../Heliogrim.Test/SpawnEngine.hpp"

import Engine.ACS;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

/**
 * Cost of building and tearing down one actor against its component count.
 *
 * DISABLED by default; run an optimized build with
 *	`--gtest_also_run_disabled_tests --gtest_filter=SceneChangeNumbersBenchmark.DISABLED_Growth`
 *
 * Caches stay warm. CHANGEBENCH_DEEP=1 adds the chain of 10,000 components.
 *
 * Rows: CHANGEBENCH,name,kind,components,repeats,median us,min us,max us,ns per component; times are per actor.
 */
namespace {
	enum class Shape : u8 { eFlat, eChain };

	struct Growth {
		ref<Registry> registry;
		DomainId domain;
		u32 components;
		u32 repeats;
		u32 actors;

		[[nodiscard]] ptr<Actor> build(const Shape shape_) const;

		void destroy(ptr<Actor> actor_) const;

		void measure(
			const std::string_view name_, const Shape shape_, const bool timeBuild_, const std::function<void(ref<Actor>)>& work_
		) const;
	};

	TEST(SceneChangeNumbersBenchmark, DISABLED_Growth) {
		const auto engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		const auto domain = registry.acquireDomain();
		const auto deep = std::getenv("CHANGEBENCH_DEEP") != nullptr;

		for (const auto count : { 1u, 3u, 10u, 32u, 33u, 100u, 1'000u, 10'000u }) {
			const auto growth = Growth {
				registry, domain, count, count > 1'000u ? 2u : count > 100u ? 5u : 21u, std::max(1u, 2'048u / count)
			};
			const auto destroyRoot = [](ref<Actor> actor_) { actor_.destroyComponent(*actor_.getRootComponent()); };

			growth.measure("create", Shape::eFlat, true, [](ref<Actor>) {});
			growth.measure("destroyLeaf", Shape::eFlat, false, [](ref<Actor> actor_) {
				actor_.destroyComponent(**std::ranges::next(actor_.getComponents().begin(), actor_.getComponents().size() - 1u));
			});
			growth.measure("destroyRootFlat", Shape::eFlat, false, destroyRoot);
			if (count <= 1'000u || deep) {
				growth.measure("destroyRootChain", Shape::eChain, false, destroyRoot);
			}
			growth.measure("destroyActor", Shape::eFlat, false, {});
		}
		registry.releaseDomain(domain);
	}

	ptr<Actor> Growth::build(const Shape shape_) const {
		auto* const actor = registry.createActor(domain, ActorInitializer { registry });
		auto* parent = std::addressof(*actor->addComponent<HierarchyComponent>());
		for (auto at = 1u; at < components; ++at) {
			auto* const child = std::addressof(*actor->addComponent<HierarchyComponent>({ .parent = Some<ref<HierarchyComponent>>(*parent) }));
			parent = shape_ == Shape::eChain ? child : parent;
		}
		return actor;
	}

	void Growth::destroy(ptr<Actor> actor_) const {
		for (auto* const component : actor_->getComponents()) {
			registry.releaseActorComponent(VolatileComponent<> { component });
		}
		registry.destroyActor(std::move(actor_));
	}

	void Growth::measure(
		const std::string_view name_, const Shape shape_, const bool timeBuild_, const std::function<void(ref<Actor>)>& work_
	) const {
		auto times = Vector<f64> {};
		for (auto repeat = 0u; repeat <= repeats; ++repeat) {
			auto built = Performance::Timer {};
			auto worked = Performance::Timer {};
			auto all = Vector<ptr<Actor>> {};
			all.reserve(actors);

			built.begin();
			for (auto at = 0u; at < actors; ++at) {
				all.push_back(build(shape_));
			}
			built.end();

			worked.begin();
			for (auto* const actor : all) {
				work_ ? work_(*actor) : destroy(actor);
			}
			worked.end();

			if (work_) {
				std::ranges::for_each(all, [this](const ptr<Actor> actor_) { destroy(actor_); });
			}
			registry.housekeep([](ref<const RelocationTable>) {});

			// The first repeat only warms the pools.
			if (repeat > 0u) {
				times.push_back(static_cast<f64>((timeBuild_ ? built : worked).nanos) / 1000. / actors);
			}
		}

		std::ranges::sort(times);
		const auto median = times[times.size() / 2uLL];
		std::printf(
			"CHANGEBENCH,%s-%u,Growth,%u,%u,%.4f,%.4f,%.4f,%.2f\n",
			std::string { name_ }.c_str(),
			components,
			components,
			repeats,
			median,
			times.front(),
			times.back(),
			median * 1000. / components
		);
		std::fflush(stdout);
	}
}
