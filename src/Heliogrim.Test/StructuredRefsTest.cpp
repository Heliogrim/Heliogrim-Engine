#include "pch.h"

/**/

#include "PostResolveTypes.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Reflect;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim.Actors;

using namespace hg;
using namespace hg::engine::acs;
using namespace hg::engine::serialization;
using namespace hg::engine::resource;

namespace {
	struct DerivedWithoutRefs : InheritMeta<DerivedWithoutRefs, HeliogrimApi::RefHolderComponent> {};

	struct LayoutOnlyRefs {
		ActorRef<Actor> first;
		ActorRef<Actor> second;
	};

	struct SwappedRefs {
		ActorRef<Actor> first;
		ActorRef<Actor> second;
	};
}

template <>
class hg::engine::serialization::access::Layout<LayoutOnlyRefs> {
public:
	constexpr static auto refs = std::tuple { &LayoutOnlyRefs::first, &LayoutOnlyRefs::second };
};

template <>
class hg::engine::serialization::access::Layout<SwappedRefs> {
public:
	constexpr static auto refs = std::tuple { &SwappedRefs::first, &SwappedRefs::second };
};

template <>
struct hg::engine::serialization::access::StructureRefs<SwappedRefs> {
	constexpr static auto refs = std::tuple {
		::hg::engine::acs::StructureRef { "second", &SwappedRefs::second },
		::hg::engine::acs::StructureRef { "first", &SwappedRefs::first }
	};
};

namespace hg::test {
	namespace {
		using HeliogrimApi::PartTarget;
		using HeliogrimApi::RefHolderActor;
		using HeliogrimApi::RefHolderComponent;
		using HeliogrimApi::RefLinkActor;
		using HeliogrimApi::writeRefHolder;
		using HeliogrimApi::test_engine::SpawnEngine;

		struct NoRefs {};

		static_assert(std::tuple_size_v<decltype(structure_refs_of<access::Structure<RefHolderActor>>())> == 3uz);
		static_assert(std::tuple_size_v<decltype(structure_refs_of<NoRefs>())> == 0uz);
		static_assert(archetype_needs_resolve_v<RefLinkActor>);
		static_assert(lists_base_refs<RefHolderComponent>());
		static_assert(not lists_base_refs<DerivedWithoutRefs>());
		static_assert(structure_refs_match_layout<HeliogrimApi::RefLinkStub>());
		static_assert(not structure_refs_match_layout<LayoutOnlyRefs>());
		static_assert(not structure_refs_match_layout<SwappedRefs>());

		class StructuredRefs :
			public ::testing::Test {
		protected:
			StructuredRefs() {
				HeliogrimApi::registerPostResolveSchemes(*_engine);
				_ctx.setPendingRefs(&_pending);
			}

		protected:
			uptr<SpawnEngine> _engine = make_uptr<SpawnEngine>();
			ref<Registry> _registry = *::hg::engine::ActorModule::get()->getRegistry();
			PendingRefs _pending {};
			LoadContext _ctx { 1uLL << 20 };
			Vector<VolatileActor<>> _homed {};

		protected:
			/* Writes one record with `write_`, then hands it to `read_` with the given context. */
			decltype(auto) roundTrip(const auto& write_, const auto& read_, ref<LoadContext> ctx_) {
				BufferArchive archive {};
				{
					auto structured = StructuredArchive { archive };
					write_(structured.insertRootSlot().intoStruct());
				}
				archive.seek(0);
				const auto root = RootScopedSlot { archive, ScopedSlotStateFlag::eClean, &ctx_ };
				return read_(root);
			}

			ptr<RefHolderActor> load(
				const ActorGuid self_,
				const ActorGuid target_,
				ref<const Opt<PartTarget>> part_ = None,
				const Opt<ComponentGuid> own_ = None,
				const ptr<LoadContext> ctx_ = nullptr
			) {
				return roundTrip(
					[&](StructScopedSlot record_) { writeRefHolder(record_, self_, target_, part_, {}, own_); },
					[&](const auto& root_) {
						return ActorScheme<RefHolderActor>::deserialize<access::Structure<RefHolderActor>>(root_, &_registry);
					},
					ctx_ != nullptr ? *ctx_ : _ctx
				);
			}

			template <typename Actor_>
			ptr<Actor_> home(const ptr<Actor_> actor_) {
				const auto homed = _registry.moveActor(actor_, _registry.acquireDomain());
				_homed.push_back(VolatileActor<> { ptr<Actor> { homed } });
				return static_cast<ptr<Actor_>>(homed);
			}

			[[nodiscard]] ComponentKey keyOf(ref<const Actor> actor_, const ComponentSerial serial_) const {
				const auto handle = _registry.handleOf(actor_);
				return ComponentKey { handle.uid(), handle.location(), serial_ };
			}

			ptr<Actor> loadLink(const ActorGuid self_, const ActorGuid target_, const ActorGuid spare_ = {}) {
				return roundTrip(
					[&](StructScopedSlot record_) {
						record_.insertSlot<u64>(Symbols::Type) << RefLinkActor::typeId.data;
						insert_named_guid_slot<ActorGuid>(record_, Symbols::Guid, self_);
						record_.insertSlot<String>("label") << String { "link" };
						auto components = record_.insertRecordSlot(Symbols::Components).intoStruct();
						{
							auto link = components.insertRecordSlot("link").intoStruct();
							insert_named_guid_slot<ActorGuid>(link, "target", target_);
						}
						auto spare = components.insertRecordSlot("link/spare").intoStruct();
						insert_named_guid_slot<ActorGuid>(spare, "target", spare_);
					},
					[&](const auto& root_) {
						const auto scheme = _engine->_serialization->getActorScheme(RefLinkActor::typeId);
						return scheme.value().deserialize(root_, &_registry);
					},
					_ctx
				);
			}

			[[nodiscard]] ptr<HeliogrimApi::RefLinkStub> linkStub(ref<const Actor> actor_, const u32 serial_) const {
				return static_cast<ptr<HeliogrimApi::RefLinkStub>>(
					_registry.resolveComponent(
						keyOf(actor_, ComponentSerial { serial_ }),
						HeliogrimApi::RefLinkStub::typeId
					)
				);
			}

			[[nodiscard]] ResolvedTarget resolved(ref<const Actor> actor_) const {
				return ResolvedTarget { _registry.handleOf(actor_), {}, actor_.getMetaClass()->typeId() };
			}

			[[nodiscard]] static BindResult bind(ref<const PendingRef> entry_, ref<Actor> owner_, ref<const ResolvedTarget> target_) {
				return entry_.bind(owner_, entry_.holder, entry_.ordinal, target_);
			}
		};
	}

	TEST_F(StructuredRefs, ActorRefPushesOneEntry) {
		const auto other = generate_actor_guid();
		const auto actor = load(generate_actor_guid(), other);
		ASSERT_NE(actor, nullptr);

		ASSERT_EQ(_pending.size(), 1uz);
		const auto& entry = _pending.entries()[0];
		EXPECT_EQ(entry.holder, actorHolder);
		EXPECT_EQ(entry.ordinal, 0u);
		EXPECT_EQ(entry.target.actor, other);
		EXPECT_EQ(entry.field, "target");
		EXPECT_EQ(actor->target.handle(), Handle {});
	}

	TEST_F(StructuredRefs, ComponentRefCarriesLocator) {
		const auto other = generate_actor_guid();
		const auto partGuid = generate_component_guid();
		ASSERT_NE(load(generate_actor_guid(), other, PartTarget { other, partGuid }), nullptr);

		ASSERT_EQ(_pending.size(), 2uz);
		EXPECT_EQ(_pending.entries()[1].ordinal, 1u);
		EXPECT_EQ(std::get<ComponentGuid>(_pending.entries()[1].target.component), partGuid);
	}

	TEST_F(StructuredRefs, ComponentEntriesGetSerialAfterAttach) {
		const auto actor = load(generate_actor_guid(), generate_actor_guid(), None, generate_component_guid());
		ASSERT_NE(actor, nullptr);
		ASSERT_EQ(actor->getComponents().size(), 1uz);

		ASSERT_EQ(_pending.size(), 2uz);
		EXPECT_EQ(
			_pending.entries().back().holder,
			static_cast<u32>(actor->getRootComponent()->serial())
		);
	}

	TEST_F(StructuredRefs, UnattachedComponentDropsItsEntries) {
		const auto other = generate_actor_guid();
		const auto actor = roundTrip(
			[&](StructScopedSlot record_) {
				record_.insertSlot<u64>(Symbols::Type) << RefHolderActor::typeId.data;
				insert_named_guid_slot<ActorGuid>(record_, Symbols::Guid, generate_actor_guid());
				auto components = record_.insertRecordSlot(Symbols::Components).intoSeq();
				for (u32 index = 0u; index < 2u; ++index) {
					auto component = components.addRecordSlot().intoStruct();
					component.insertSlot<u64>(Symbols::Type) << RefHolderComponent::typeId.data;
					insert_named_guid_slot<ComponentGuid>(component, Symbols::Guid, generate_component_guid());
					component.insertSlot<s8>(Symbols::Parent) << s8 { -1 };
					insert_named_guid_slot<ActorGuid>(component, "peer", other);
				}
			},
			[&](const auto& root_) {
				return ActorScheme<RefHolderActor>::deserialize<access::Structure<RefHolderActor>>(root_, &_registry);
			},
			_ctx
		);
		ASSERT_NE(actor, nullptr);
		EXPECT_EQ(_pending.size(), 1uz);
	}

	TEST_F(StructuredRefs, MissingOrEmptyRefPushesNothing) {
		const auto actor = load(generate_actor_guid(), invalid_actor_guid, PartTarget {});
		ASSERT_NE(actor, nullptr);
		EXPECT_EQ(_pending.size(), 0uz);
		EXPECT_EQ(_ctx.warningCount(), 0uz);
		EXPECT_FALSE(actor->carriesUnknownData());
	}

	TEST_F(StructuredRefs, NoListMarksRefHolder) {
		LoadContext plain { 1uLL << 20 };
		const auto actor = load(generate_actor_guid(), generate_actor_guid(), None, None, &plain);
		ASSERT_NE(actor, nullptr);
		EXPECT_TRUE(actor->carriesUnknownData());
	}

	TEST_F(StructuredRefs, ArchetypeEntryPushesSlotWideOrdinal) {
		const auto other = generate_actor_guid();
		const auto actor = loadLink(generate_actor_guid(), other);
		ASSERT_NE(actor, nullptr);

		ASSERT_EQ(_pending.size(), 1uz);
		EXPECT_EQ(_pending.entries()[0].holder, actorHolder);
		EXPECT_EQ(_pending.entries()[0].ordinal, 0u);
		EXPECT_EQ(_pending.entries()[0].target.actor, other);
		EXPECT_FALSE(actor->carriesUnknownData());
	}

	TEST_F(StructuredRefs, SaveWritesEveryDeclaredRef) {
		const auto partGuid = generate_component_guid();
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid, None, partGuid));
		const auto a = home(load(generate_actor_guid(), invalid_actor_guid));
		RefAccess::handle(a->target) = _registry.handleOf(*b);
		RefAccess::key(a->part) = keyOf(*b, b->getRootComponent()->serial());

		const auto scheme = _engine->_serialization->getActorScheme(RefHolderActor::typeId);
		roundTrip(
			[&](StructScopedSlot record_) { scheme.value().serialize(*a, ::hg::move(record_)); },
			[&](const auto& root_) {
				const auto record = root_.asStruct();
				EXPECT_EQ(get_named_guid_slot<ActorGuid>(record, "target"), b->guid());
				const auto part = record.getStructSlot("part");
				EXPECT_EQ(get_named_guid_slot<ActorGuid>(part, "actor"), b->guid());
				EXPECT_EQ(get_named_guid_slot<ComponentGuid>(part, "component"), partGuid);
				EXPECT_FALSE(record.hasRecordSlot("camera"));
			},
			_ctx
		);
	}

	TEST_F(StructuredRefs, ArchetypeEntryWritesItsRefs) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto a = home(loadLink(generate_actor_guid(), invalid_actor_guid));
		const auto link = static_cast<ptr<HeliogrimApi::RefLinkStub>>(
			_registry.resolveComponent(keyOf(*a, ComponentSerial { 0u }), HeliogrimApi::RefLinkStub::typeId)
		);
		ASSERT_NE(link, nullptr);
		RefAccess::handle(link->target) = _registry.handleOf(*b);

		const auto scheme = _engine->_serialization->getActorScheme(RefLinkActor::typeId);
		roundTrip(
			[&](StructScopedSlot record_) { scheme.value().serialize(*a, ::hg::move(record_)); },
			[&](const auto& root_) {
				const auto components = root_.asStruct().getRecordSlot(Symbols::Components).asStruct();
				const auto saved = components.getRecordSlot("link").asStruct();
				EXPECT_EQ(get_named_guid_slot<ActorGuid>(saved, "target"), b->guid());
			},
			_ctx
		);
	}

	TEST_F(StructuredRefs, FindDanglingRefNamesTheField) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto a = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto scheme = _engine->_serialization->getActorScheme(RefHolderActor::typeId).value();
		const auto find = scheme.findDanglingRef;
		ASSERT_NE(find, nullptr);
		EXPECT_FALSE(find(*a).has_value());

		RefAccess::handle(a->target) = _registry.handleOf(*b);
		EXPECT_FALSE(find(*a).has_value());

		_homed.erase(_homed.begin());
		const auto found = find(*a);
		ASSERT_TRUE(found.has_value());
		EXPECT_EQ(found.value(), "target");

		EXPECT_EQ(_engine->_serialization->getActorScheme(Actor::typeId).value().findDanglingRef, nullptr);
		EXPECT_NE(_engine->_serialization->getActorScheme(RefLinkActor::typeId).value().findDanglingRef, nullptr);
	}

	TEST_F(StructuredRefs, BindActorHolderWritesOnlyItsOrdinal) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid, None, generate_component_guid()));
		const auto a = home(load(generate_actor_guid(), b->guid(), PartTarget { b->guid(), generate_component_guid() }));
		ASSERT_EQ(_pending.size(), 2uz);

		auto part = resolved(*b);
		part.component = keyOf(*b, b->getRootComponent()->serial());
		RefAccess::epoch(a->part) = 0uLL;
		EXPECT_EQ(bind(_pending.entries()[1], *a, part), BindResult::eBound);
		EXPECT_EQ(a->part.key(), part.component);
		EXPECT_EQ(RefAccess::epoch(a->part), ~0uLL);
		EXPECT_EQ(a->target.handle(), Handle {});
		EXPECT_EQ(bind(_pending.entries()[1], *a, resolved(*a)), BindResult::eSkipped);
		EXPECT_EQ(a->part.key(), part.component);

		RefAccess::epoch(a->target) = 0uLL;
		EXPECT_EQ(bind(_pending.entries()[0], *a, resolved(*b)), BindResult::eBound);
		EXPECT_EQ(a->target.handle(), _registry.handleOf(*b));
		EXPECT_EQ(RefAccess::epoch(a->target), ~0uLL);

		EXPECT_EQ(bind(_pending.entries()[0], *a, resolved(*a)), BindResult::eSkipped);
		EXPECT_EQ(a->target.handle(), _registry.handleOf(*b));
	}

	TEST_F(StructuredRefs, BindRejectsWrongTargetType) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto a = home(
			roundTrip(
				[&](StructScopedSlot record_) {
					writeRefHolder(record_, generate_actor_guid(), invalid_actor_guid, None, b->guid());
				},
				[&](const auto& root_) {
					return ActorScheme<RefHolderActor>::deserialize<access::Structure<RefHolderActor>>(root_, &_registry);
				},
				_ctx
			)
		);
		ASSERT_EQ(_pending.size(), 1uz);
		EXPECT_EQ(_pending.entries()[0].ordinal, 2u);

		EXPECT_EQ(bind(_pending.entries()[0], *a, resolved(*b)), BindResult::eMistyped);
		EXPECT_EQ(a->camera.handle(), Handle {});
	}

	TEST_F(StructuredRefs, BindRejectsWrongComponentType) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid, None, generate_component_guid()));
		const auto root = keyOf(*b, b->getRootComponent()->serial());
		ComponentRef<HeliogrimApi::RefLinkStub> narrow {};

		EXPECT_EQ(
			bind_ref(narrow, ResolvedTarget { _registry.handleOf(*b), root, b->getMetaClass()->typeId() }),
			BindResult::eMistyped
		);
		EXPECT_EQ(RefAccess::key(narrow), ComponentKey {});
	}

	TEST_F(StructuredRefs, BindComponentHolder) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto a = home(load(generate_actor_guid(), b->guid(), None, generate_component_guid()));
		ASSERT_EQ(_pending.size(), 2uz);
		auto entry = _pending.entries()[0].field == "peer" ? _pending.entries()[0] : _pending.entries()[1];
		ASSERT_EQ(entry.field, "peer");
		const auto holder = static_cast<ptr<RefHolderComponent>>(std::addressof(a->getRootComponent().value()));

		auto missing = entry;
		missing.holder += 100u;
		EXPECT_EQ(bind(missing, *a, resolved(*b)), BindResult::eSkipped);
		EXPECT_EQ(holder->peer.handle(), Handle {});

		RefAccess::epoch(holder->peer) = 0uLL;
		EXPECT_EQ(bind(entry, *a, resolved(*b)), BindResult::eBound);
		EXPECT_EQ(holder->peer.handle(), _registry.handleOf(*b));
		EXPECT_EQ(RefAccess::epoch(holder->peer), ~0uLL);
		EXPECT_EQ(bind(entry, *a, resolved(*a)), BindResult::eSkipped);
		EXPECT_EQ(holder->peer.handle(), _registry.handleOf(*b));
	}

	TEST_F(StructuredRefs, BindSlotHolderUsesSlotWideOrdinal) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto a = home(loadLink(generate_actor_guid(), b->guid(), b->guid()));
		ASSERT_EQ(_pending.size(), 2uz);
		auto entry = _pending.entries()[1];
		EXPECT_EQ(entry.ordinal, 1u);
		const auto link = linkStub(*a, 0u);
		const auto spare = linkStub(*a, 1u);
		ASSERT_NE(link, nullptr);
		ASSERT_NE(spare, nullptr);

		RefAccess::epoch(spare->target) = 0uLL;
		EXPECT_EQ(bind(entry, *a, resolved(*b)), BindResult::eBound);
		EXPECT_EQ(spare->target.handle(), _registry.handleOf(*b));
		EXPECT_EQ(RefAccess::epoch(spare->target), ~0uLL);
		EXPECT_EQ(link->target.handle(), Handle {});
		EXPECT_EQ(bind(entry, *a, resolved(*a)), BindResult::eSkipped);
		EXPECT_EQ(spare->target.handle(), _registry.handleOf(*b));

		entry.ordinal = 2u;
		EXPECT_EQ(bind(entry, *a, resolved(*b)), BindResult::eSkipped);
	}

	TEST_F(StructuredRefs, SlotComponentRefRoundTripsByEntryKey) {
		const auto b = home(loadLink(generate_actor_guid(), invalid_actor_guid));
		const auto a = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto spare = keyOf(*b, ComponentSerial { 1u });
		RefAccess::key(a->part) = spare;

		const auto scheme = _engine->_serialization->getActorScheme(RefHolderActor::typeId);
		const auto loaded = roundTrip(
			[&](StructScopedSlot record_) { scheme.value().serialize(*a, ::hg::move(record_)); },
			[&](const auto& root_) {
				const auto part = root_.asStruct().getStructSlot("part");
				EXPECT_TRUE(part.hasRecordSlot("entry"));
				EXPECT_FALSE(part.hasRecordSlot("component"));
				// The source gives up its guid before the copy claims it.
				_homed.pop_back();
				return ActorScheme<RefHolderActor>::deserialize<access::Structure<RefHolderActor>>(root_, &_registry);
			},
			_ctx
		);
		ASSERT_NE(loaded, nullptr);
		const auto copy = home(loaded);
		ASSERT_EQ(_pending.size(), 1uz);
		EXPECT_EQ(std::get<String>(_pending.entries()[0].target.component), "link/spare");

		const std::array<ptr<Actor>, 1> homed { copy };
		EXPECT_TRUE(resolvePending(homed, _pending.entries()).empty());
		EXPECT_EQ(copy->part.key(), spare);
	}

	TEST_F(StructuredRefs, CleanSlotRefIsNotDangling) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto a = home(loadLink(generate_actor_guid(), invalid_actor_guid));
		RefAccess::handle(linkStub(*a, 1u)->target) = _registry.handleOf(*b);

		const auto find = _engine->_serialization->getActorScheme(RefLinkActor::typeId).value().findDanglingRef;
		EXPECT_FALSE(find(*a).has_value());
	}

	TEST_F(StructuredRefs, DanglingSlotRefNamesTheEntryAndField) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto a = home(loadLink(generate_actor_guid(), invalid_actor_guid));
		RefAccess::handle(linkStub(*a, 1u)->target) = _registry.handleOf(*b);
		_homed.erase(_homed.begin());

		const auto find = _engine->_serialization->getActorScheme(RefLinkActor::typeId).value().findDanglingRef;
		const auto found = find(*a);
		ASSERT_TRUE(found.has_value());
		EXPECT_EQ(found.value(), "link/spare / target");
	}

	TEST_F(StructuredRefs, ComponentRefWithoutLocatorResolvesToNoComponent) {
		const auto b = home(load(generate_actor_guid(), invalid_actor_guid));
		const auto invalidGuid = home(
			load(generate_actor_guid(), invalid_actor_guid, PartTarget { b->guid(), invalid_component_guid })
		);
		const auto noKey = home(
			roundTrip(
				[&](StructScopedSlot record_) {
					record_.insertSlot<u64>(Symbols::Type) << RefHolderActor::typeId.data;
					insert_named_guid_slot<ActorGuid>(record_, Symbols::Guid, generate_actor_guid());
					{
						auto part = record_.insertStructSlot("part");
						insert_named_guid_slot<ActorGuid>(part, "actor", b->guid());
					}
					record_.insertRecordSlot(Symbols::Components).intoSeq();
				},
				[&](const auto& root_) {
					return ActorScheme<RefHolderActor>::deserialize<access::Structure<RefHolderActor>>(root_, &_registry);
				},
				_ctx
			)
		);
		ASSERT_EQ(_pending.size(), 2uz);

		const std::array<ptr<Actor>, 1> first { invalidGuid };
		const std::array<ptr<Actor>, 1> second { noKey };
		const auto fromGuid = resolvePending(first, _pending.entries().subspan(0, 1));
		const auto fromNoKey = resolvePending(second, _pending.entries().subspan(1, 1));
		ASSERT_EQ(fromGuid.size(), 1uz);
		ASSERT_EQ(fromNoKey.size(), 1uz);
		EXPECT_EQ(fromGuid[0].reason, UnresolvedReason::eNoComponent);
		EXPECT_EQ(fromNoKey[0].reason, UnresolvedReason::eNoComponent);
	}
}
