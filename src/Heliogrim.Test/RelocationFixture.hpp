#pragma once

#include <Engine.ACS/Archetype/ArchetypeDefinition.inl.hpp>

#include "SpawnEngine.hpp"
#include "TestArchetypes.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::test {
	class Relocation :
		public ::testing::Test {
	protected:
		::hg::uptr<::HeliogrimApi::test_engine::SpawnEngine> _engine;
		::hg::engine::acs::DomainId _domain {};
		::hg::Vector<::hg::ptr<::hg::Actor>> _actors;

	protected:
		void SetUp() override {
			_engine = ::hg::make_uptr<::HeliogrimApi::test_engine::SpawnEngine>();
			_domain = registry().acquireDomain();
			_actors = registry().createActors(&::HeliogrimApi::TestBody::actorClass(), 3uLL, _domain);
		}

		void TearDown() override {
			// Tests destroy and move actors, so `_actors` may be stale; destroy what the domain still holds.
			registry().debugDestroyLive(_domain);
			_actors.clear();
			_engine.reset();
		}

		// Empties chunk 0, the only chunk, so every actor lands in a fresh chunk.
		[[nodiscard]] ::hg::engine::acs::RelocationTable moveAll() {
			registry().relocation().enqueue(registry().debugMoveRequest(_domain, &::HeliogrimApi::TestBody::actorClass(), 0u).value());
			auto tables = registry().relocation().apply();
			EXPECT_EQ(tables.size(), 1uLL);
			::hg::engine::acs::Epoch::bump();
			return ::hg::move(tables.front());
		}

		[[nodiscard]] ::hg::ref<::hg::engine::acs::Registry> registry() const noexcept {
			return *::hg::engine::ActorModule::get()->getRegistry();
		}
	};
}
