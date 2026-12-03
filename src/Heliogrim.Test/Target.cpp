#include "pch.h"

/**/

#include "ReactorTestActor.hpp"
#include "SpawnEngine.hpp"

import Engine.ACS;
import Engine.Common;

using namespace ReactorTest;
using namespace hg::engine::acs;
using namespace hg;

namespace {
	/** Sender key from a numeric uid; any fixed location. */
	[[nodiscard]] Target senderKey(const u64 uid_) noexcept {
		return Target { Handle::make(Uid { uid_ }, Location::make(DomainId { 1u }, SlotIndex { 1u })) };
	}
}

static_assert(std::is_trivially_copyable_v<Target> && sizeof(Target) == 16uLL);
static_assert(::hg::engine::acs::detail::OwnsMetaClass<ReactorTest::Vitals> && ::hg::engine::acs::detail::OwnsMetaClass<ReactorTest::Shield>);
static_assert(refl::TypeId<Vitals>() != refl::TypeId<Shield>());

namespace {
	class TargetSuite :
		public ::testing::Test {
	protected:
		void SetUp() override {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
			_domain = registry().acquireDomain();
			(void)_table.registerApplied<&Vitals::addHealth>();
			(void)_table.registerApplied<&Shield::absorb>();
			(void)_table.registerConsumed<Vitals::Damage>();
			(void)_table.registerAccumulator<&Vitals::incomingHeal, Sum>();
		}

		void TearDown() override {
			registry().debugDestroyLive(_domain);
			_engine.reset();
		}

	protected:
		uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;
		DomainId _domain {};
		MessageTable _table;
		ShardBuffers<std::byte> _buffers { 1u };
		AccumulatorWriter _accumulator { _table };
		SendCounters _counters {};

	protected:
		[[nodiscard]] ref<Registry> registry() const noexcept {
			return *engine::ActorModule::get()->getRegistry();
		}

		[[nodiscard]] ptr<Actor> shielded() {
			return registry().createActors(&ShieldedActor::actorClass(), 1uz, _domain).front();
		}

		[[nodiscard]] ptr<Actor> plain() {
			return registry().createActors(&PlainActor::actorClass(), 1uz, _domain).front();
		}

		[[nodiscard]] ptr<Actor> pooled() {
			auto* const actor = registry().createActor<Actor>(_domain, ActorInitializer { registry() });
			(void)actor->addComponent<Vitals>();
			return actor;
		}

		[[nodiscard]] static ref<Vitals> vitalsOf(const ptr<Actor> actor_) {
			if (actor_->getArchetype() == nullptr) {
				return static_cast<ref<Vitals>>(*actor_->getComponents().begin().operator*());
			}

			return static_cast<ptr<ShieldedActor>>(actor_)->get<"vitals">();
		}

		[[nodiscard]] static ref<Vitals> plainVitalsOf(const ptr<Actor> actor_) {
			return static_cast<ptr<PlainActor>>(actor_)->get<"vitals">();
		}

		template <typename Fn_>
		void send(Fn_&& fn_) {
			auto shard = SendShard { RecordWriter { _buffers.claim(0u) }, _accumulator };
			auto scope = SendScope { _table, shard, senderKey(1uLL), _counters };
			fn_(scope);
		}

		[[nodiscard]] BarrierResult barrier() {
			return runApplyBarrier(
				_table,
				_buffers,
				std::span<AccumulatorWriter> { &_accumulator, 1uz },
				registry().moved(),
				[this](const Target subject_, ref<const MessageInfo> info_, const u16 component_) {
					return resolveTarget(registry(), subject_, info_, component_);
				},
				[](Target, ComponentTag) {}
			);
		}
	};
}

TEST_F(TargetSuite, CreateArchetypeActorsInTest) {
	const auto actors = registry().createActors(&ShieldedActor::actorClass(), 3uz, _domain);
	ASSERT_EQ(actors.size(), 3uz);
	for (auto* const actor : actors) {
		const auto handle = registry().handleOf(*actor);
		EXPECT_NE(handle, Handle {});
		EXPECT_EQ(registry().resolve(handle), actor);
	}
}

TEST_F(TargetSuite, TargetOfVolatileIsEmpty) {
	auto actor = CreateActor();
	EXPECT_EQ(targetOf(registry(), *actor), Target {});
	auto* const keyed = shielded();
	EXPECT_EQ(targetOf(registry(), *keyed), Target { registry().handleOf(*keyed) });
}

TEST_F(TargetSuite, RecordSentBeforeMoveAppliesAfter) {
	auto* const actor = shielded();
	const auto before = vitalsOf(actor).health;
	send([&](auto&) {
		targetOf(registry(), *actor).send(&Vitals::addHealth, 5);
		targetOf(registry(), *actor).send(Vitals::Damage { 1 });
	});
	const auto other = registry().acquireDomain();
	auto* const moved = registry().moveActor(actor, other);
	const auto result = barrier();
	EXPECT_EQ(vitalsOf(moved).health, before + 5);
	EXPECT_EQ(result.counters.applied, 1uLL);
	EXPECT_EQ(result.counters.staleSubject, 0uLL);
	// barrier() clears applied/domains; the consumed run keeps the re-keyed subject
	ASSERT_EQ(result.bucketed.consumed.size(), 1uz);
	ASSERT_EQ(result.bucketed.consumed.front().runs.size(), 1uz);
	EXPECT_EQ(result.bucketed.consumed.front().runs.front().subject.handle.domain(), other);
	registry().debugDestroyLive(other);
}

TEST_F(TargetSuite, SendAppliedReachesComponent) {
	auto* const actor = shielded();
	const auto before = vitalsOf(actor).health;
	send([&](auto&) { targetOf(registry(), *actor).send(&Vitals::addHealth, 5); });
	const auto result = barrier();
	EXPECT_EQ(vitalsOf(actor).health, before + 5);
	EXPECT_EQ(result.counters.applied, 1uLL) << result.counters.staleSubject << "/" << result.counters.unanswered;
}

TEST_F(TargetSuite, SendReachesPooledActor) {
	auto* const actor = pooled();
	ASSERT_NE(registry().handleOf(*actor), Handle {});
	const auto before = vitalsOf(actor).health;
	send([&](auto&) { targetOf(registry(), *actor).send(&Vitals::addHealth, 5); });
	const auto result = barrier();
	EXPECT_EQ(vitalsOf(actor).health, before + 5);
	EXPECT_EQ(result.counters.applied, 1uLL);
}

TEST_F(TargetSuite, AccumulateReachesField) {
	auto* const actor = shielded();
	send(
		[&](auto&) {
			targetOf(registry(), *actor).accumulate(&Vitals::incomingHeal, 3);
			targetOf(registry(), *actor).accumulate(&Vitals::incomingHeal, 3);
		}
	);
	(void)barrier();
	EXPECT_EQ(vitalsOf(actor).incomingHeal, 6);
}

TEST_F(TargetSuite, SendConsumedStaysInBucket) {
	auto* const actor = shielded();
	const auto subject = targetOf(registry(), *actor);
	send([&](auto&) { subject.send(Vitals::Damage { 12 }); });
	const auto result = barrier();
	ASSERT_EQ(result.bucketed.consumed.size(), 1uz);
	ASSERT_EQ(result.bucketed.consumed.front().runs.size(), 1uz);
	EXPECT_EQ(result.bucketed.consumed.front().runs.front().subject, subject);
}

TEST_F(TargetSuite, DestroyedTargetDropsAndCounts) {
	auto* const actor = shielded();
	const auto subject = targetOf(registry(), *actor);
	send([&](auto&) { subject.send(&Vitals::addHealth, 5); });
	ASSERT_NE(registry().resolve(subject.handle), nullptr);
	registry().destroyArchetypeActor(actor);
	const auto result = barrier();
	EXPECT_EQ(result.counters.staleSubject, 1uLL);
	EXPECT_EQ(result.counters.applied, 0uLL);
}

TEST_F(TargetSuite, StaleKeyNeverHitsNewOwner) {
	auto* a = pooled();
	const auto subject = targetOf(registry(), *a);
	send([&](auto&) { subject.send(&Vitals::addHealth, 5); });
	registry().destroyActor(::hg::ptr<::hg::Actor> { a });
	auto* const b = pooled();
	ASSERT_EQ(registry().handleOf(*b).location(), subject.handle.location());
	ASSERT_NE(registry().handleOf(*b).uid(), subject.handle.uid());
	const auto before = vitalsOf(b).health;
	const auto result = barrier();
	EXPECT_EQ(result.counters.staleSubject, 1uLL);
	EXPECT_EQ(vitalsOf(b).health, before);
}

TEST_F(TargetSuite, MissingComponentIsUnanswered) {
	auto* const actor = plain();
	const auto subject = targetOf(registry(), *actor);
	EXPECT_FALSE(subject.answers(&Shield::absorb, registry()));
	EXPECT_TRUE(subject.answers(&Vitals::addHealth, registry()));
	send([&](auto&) { subject.send(&Shield::absorb, 1); });
	const auto result = barrier();
	EXPECT_EQ(result.counters.unanswered, 1uLL);
	EXPECT_EQ(plainVitalsOf(actor).health, 10);
}
