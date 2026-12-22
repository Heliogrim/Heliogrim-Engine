#include "pch.h"

/**/

#include <format>

#include "PostResolveTypes.hpp"
#include "SpawnEngine.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Reflect;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim;
import Heliogrim.Actors;

using namespace HeliogrimApi;
using namespace hg;
using namespace hg::engine::acs;
using namespace hg::engine::core;
using namespace hg::engine::resource;
using namespace hg::engine::serialization;

static_assert(not ::hg::engine::acs::archetype_needs_resolve_v<CameraActor>);
static_assert(not ::hg::engine::acs::archetype_needs_resolve_v<DirectionalLightActor>);
static_assert(not ::hg::engine::acs::archetype_needs_resolve_v<PointLightActor>);
static_assert(not ::hg::engine::acs::needs_resolve_v<HierarchyComponent>);
static_assert(not ::hg::engine::acs::needs_resolve_v<CameraComponent>);
static_assert(not ::hg::engine::acs::needs_resolve_v<DirectionalLightComponent>);
static_assert(not ::hg::engine::acs::needs_resolve_v<PointLightComponent>);
// Positive control: the traits above can be true.
static_assert(::hg::engine::acs::archetype_needs_resolve_v<RefLinkActor>);

namespace hg::test {
	using HeliogrimApi::codes;

	class PostResolve :
		public ::testing::Test {
	protected:
		PostResolve() {
			registerPostResolveSchemes(*_engine);
		}

	protected:
		uptr<test_engine::SpawnEngine> _engine = make_uptr<test_engine::SpawnEngine>();
		ref<Registry> _registry = *::hg::engine::ActorModule::get()->getRegistry();
		BufferArchive _archive {};
		engine::diag::CollectingSink _sink {};
		const ActorGuid _guidA = generate_actor_guid();
		const ActorGuid _guidB = generate_actor_guid();

	protected:
		[[nodiscard]] Arci<engine::core::Level> load(mref<Arci<engine::core::Level>> into_ = nullptr) {
			return loadExpectingSuccess(_archive, _sink, ::hg::move(into_));
		}

		static void writeHolder(
			auto& actors_,
			const ActorGuid self_,
			const ActorGuid target_,
			const Opt<PartTarget> part_ = None,
			const ActorGuid camera_ = {},
			const Opt<ComponentGuid> ownComponent_ = None
		) {
			auto actor = actors_.addRecordSlot().intoStruct();
			writeRefHolder(actor, self_, target_, part_, camera_, ownComponent_);
		}

		/* A record of an engine archetype actor, written from a throwaway instance; returns its guid. */
		template <typename Actor_>
		static ActorGuid writeEngineActor(auto& actors_) {
			const auto source = CreateActor<Actor_>();
			access::Structure<Actor>::serialize(*source, actors_.addRecordSlot().intoStruct());
			return source->guid();
		}

		[[nodiscard]] static ref<const RefHolderActor> holder(
			ref<const engine::core::Level> level_,
			const ActorGuid guid_
		) {
			return static_cast<ref<const RefHolderActor>>(*actorByGuid(level_, guid_));
		}

		[[nodiscard]] String firstNotes() const {
			String all {};
			if (_sink.items().empty()) {
				return all;
			}

			for (const auto& note : _sink.items().front().notes()) {
				all += note;
			}
			return all;
		}

		void expectOneUnresolved() const {
			ASSERT_EQ(_sink.items().size(), 1uz);
			EXPECT_EQ(codes(_sink, "unresolved-reference"), 1uz);
		}
	};

	TEST_F(PostResolve, StrictArchetypeHasNoResolveOp) {
		EXPECT_EQ(CameraActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_EQ(DirectionalLightActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_EQ(PointLightActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_NE(StaticGeometryActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_NE(RefLinkActor::actorClass().ops().resolveLayout, nullptr);
	}

	TEST_F(PostResolve, ForwardActorRefResolves) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, _guidB);
				writeHolder(actors_, _guidB, invalid_actor_guid);
			}
		);

		const auto level = load();

		expectTarget(*level, _guidA, _guidB);
		EXPECT_FALSE(level->carriesUnknownData());
	}

	TEST_F(PostResolve, ForwardComponentRefResolves) {
		const auto componentB = generate_component_guid();
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, invalid_actor_guid, PartTarget { _guidB, componentB });
				writeHolder(actors_, _guidB, invalid_actor_guid, None, {}, componentB);
			}
		);

		const auto level = load();

		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		ASSERT_NE(actorByGuid(*level, _guidB), nullptr);
		const auto part = holder(*level, _guidA).part.get();
		const auto root = actorByGuid(*level, _guidB)->getRootComponent();
		ASSERT_TRUE(part.has_value());
		ASSERT_TRUE(root.has_value());
		EXPECT_EQ(std::addressof(part.value()), std::addressof(root.value()));
	}

	TEST_F(PostResolve, OwnComponentRefResolves) {
		const auto componentA = generate_component_guid();
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, invalid_actor_guid, PartTarget { _guidA, componentA }, {}, componentA);
			}
		);

		const auto level = load();

		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		const auto part = holder(*level, _guidA).part.get();
		ASSERT_TRUE(part.has_value());
		EXPECT_EQ(part.value().getOwner(), actorByGuid(*level, _guidA).get());
	}

	TEST_F(PostResolve, SkippedRecordBeforeOwnerResolves) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				actors_.addRecordSlot().intoStruct().template insertSlot<u64>(Symbols::Type) << 0x7E57'0000'0000'00FFuLL;
				writeHolder(actors_, _guidA, _guidB);
				writeHolder(actors_, _guidB, invalid_actor_guid);
			}
		);

		const auto level = load();

		expectTarget(*level, _guidA, _guidB);
		EXPECT_EQ(codes(_sink, "unknown-type"), 1uz);
		expectSaveRefused(*level);
	}

	TEST_F(PostResolve, LayoutForwardRefResolves) {
		ref<const ActorClass> class_ = RefLinkActor::actorClass();
		const auto stride = class_.desc().stride;
		const auto align = std::align_val_t { class_.desc().align };
		const auto level = make_root_like_level();
		const auto b = level->addActor(VolatileActor<> { CreateActor<RefLinkActor>() });
		ASSERT_NE(b, nullptr);

		/* Layout loads restore guids, so they need an actor without a handle: raw storage, as a cooked load. */
		Registry registry {};
		const auto slot = static_cast<ptr<std::byte>>(::operator new(stride, align));
		class_.ops().construct(slot, 1u, stride, ArchetypeInit { registry });
		const auto a = std::launder(reinterpret_cast<ptr<Actor>>(slot + class_.desc().actorOffset));
		auto& link = *std::launder(
			reinterpret_cast<ptr<RefLinkStub>>(slot + LayoutInfo<RefLinkActor::layout, RefLinkActor>::entries[0].offset)
		);

		RefAccess::handle(link.target) = _registry.handleOf(*b);
		Vector<std::byte> bytes {};
		class_.ops().dumpLayout(slot, 1u, stride, bytes);
		EXPECT_TRUE(class_.ops().loadLayout(slot, 1u, stride, bytes).has_value());
		EXPECT_FALSE(link.target.get().has_value());

		LoadContext ctx { 1uLL << 20 };
		PendingRefs pending {};
		ctx.setPendingRefs(&pending);
		class_.ops().resolveLayout(slot, 1u, stride, bytes, ctx);

		const Vector<ptr<Actor>> owners { a };
		EXPECT_TRUE(resolvePending(owners, pending.entries()).empty());
		const auto target = link.target.get();
		EXPECT_TRUE(target.has_value());
		if (target.has_value()) {
			EXPECT_EQ(std::addressof(target.value()), b);
		}

		class_.ops().destroy(slot, 1u, stride);
		::operator delete(slot, align);
	}

	TEST_F(PostResolve, MissingTargetWarnsAndRefuses) {
		writeLevel(_archive, [&](auto& actors_) { writeHolder(actors_, _guidA, _guidB); });

		const auto level = load();

		ASSERT_NO_FATAL_FAILURE(expectOneUnresolved());
		EXPECT_EQ(
			std::get<engine::diag::AssetPath>(_sink.items().front().primary()).recordPath,
			"actor " + encodeGuid4228(_guidA) + " / actor / target"
		);
		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		EXPECT_EQ(holder(*level, _guidA).target.handle(), Handle {});
		expectSaveRefused(*level);
	}

	TEST_F(PostResolve, MistypedTargetWarnsAndRefuses) {
		_engine->_serialization->addActorScheme(PointLightActor::typeId, MakeArchetypeFnSet(&PointLightActor::actorClass()));
		ActorGuid light {};
		writeLevel(
			_archive,
			[&](auto& actors_) {
				light = writeEngineActor<PointLightActor>(actors_);
				writeHolder(actors_, _guidA, invalid_actor_guid, None, light);
			}
		);

		const auto level = load();

		ASSERT_NO_FATAL_FAILURE(expectOneUnresolved());
		ASSERT_NE(actorByGuid(*level, light), nullptr);
		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		EXPECT_EQ(holder(*level, _guidA).camera.handle(), Handle {});
		const auto notes = firstNotes();
		EXPECT_NE(notes.find(encodeGuid4228(light)), String::npos);
		EXPECT_NE(notes.find(std::format("{:#x}", ::hg::refl::TypeId<PointLightActor>().data)), String::npos);
		EXPECT_NE(notes.find(std::format("{:#x}", ::hg::refl::TypeId<CameraActor>().data)), String::npos);
		expectSaveRefused(*level);
	}

	TEST_F(PostResolve, MissingComponentWarnsAndRefuses) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, invalid_actor_guid, PartTarget { _guidB, generate_component_guid() });
				writeHolder(actors_, _guidB, invalid_actor_guid, None, {}, generate_component_guid());
			}
		);

		const auto level = load();

		ASSERT_NO_FATAL_FAILURE(expectOneUnresolved());
		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		EXPECT_TRUE(actorByGuid(*level, _guidA)->carriesUnknownData());
		expectSaveRefused(*level);
	}

	TEST_F(PostResolve, RejectedLevelDoesNotResolve) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, _guidB);
				writeHolder(actors_, _guidA, invalid_actor_guid);
			}
		);

		_archive.seek(0);
		EXPECT_FALSE(loadLevel(_archive, "t", _sink).has_value());

		EXPECT_EQ(codes(_sink, "duplicate-identity"), 1uz);
		EXPECT_EQ(codes(_sink, "unresolved-reference"), 0uz);
		EXPECT_FALSE(_registry.contains(_guidA));
	}

	TEST_F(PostResolve, EmptyGuidIsNoReference) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				auto actor = actors_.addRecordSlot().intoStruct();
				writeRefHolder(actor, _guidA, invalid_actor_guid, None);
				insert_named_guid_slot<ActorGuid>(actor, "target", invalid_actor_guid);
			}
		);

		const auto level = load();

		EXPECT_EQ(codes(_sink, "unresolved-reference"), 0uz);
		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		EXPECT_FALSE(actorByGuid(*level, _guidA)->carriesUnknownData());
	}

	TEST_F(PostResolve, StrictLevelLeavesListEmpty) {
		size_t lastPendingSize = ~0uz;
		const auto probe = [&](const type_id typeId_, const ptr<const ActorClass> class_) {
			auto fnSet = MakeArchetypeFnSet(class_);
			fnSet.deserialize = [&lastPendingSize, inner = ::hg::move(fnSet.deserialize)](
				ref<const RecordScopedSlot> slot_,
				nmpt<Registry> registry_
			) {
				auto actor = inner(slot_, registry_);
				lastPendingSize = slot_.asStruct().slot()->getState().root->context->pendingRefs()->size();
				return actor;
			};
			_engine->_serialization->addActorScheme(typeId_, ::hg::move(fnSet));
		};
		probe(CameraActor::typeId, &CameraActor::actorClass());
		probe(PointLightActor::typeId, &PointLightActor::actorClass());
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeEngineActor<CameraActor>(actors_);
				writeEngineActor<PointLightActor>(actors_);
			}
		);

		const auto level = load();

		EXPECT_EQ(level->getActors().size(), 2uz);
		EXPECT_EQ(lastPendingSize, 0uz);
	}

	TEST_F(PostResolve, TargetDroppedInSameLoadWarns) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, _guidB);
				// A component without a scheme skips the whole actor.
				auto actor = actors_.addRecordSlot().intoStruct();
				actor.template insertSlot<u64>(Symbols::Type) << hg::Actor::typeId.data;
				insert_named_guid_slot<ActorGuid>(actor, Symbols::Guid, _guidB);
				auto components = actor.insertRecordSlot(Symbols::Components).intoSeq();
				components.addRecordSlot().intoStruct().template insertSlot<u64>(Symbols::Type) << 0x7E57'0000'0000'00FFuLL;
			}
		);

		const auto level = load();

		EXPECT_EQ(codes(_sink, "unresolved-reference"), 1uz);
		EXPECT_EQ(actorByGuid(*level, _guidB), nullptr);
		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		EXPECT_TRUE(actorByGuid(*level, _guidA)->carriesUnknownData());
	}

	TEST_F(PostResolve, LiveTargetInOtherLevelResolves) {
		const auto other = make_root_like_level();
		auto* const b = other->addActor(VolatileActor<> { CreateActor() });
		ASSERT_NE(b, nullptr);
		writeLevel(_archive, [&](auto& actors_) { writeHolder(actors_, _guidA, b->guid()); });

		const auto level = load();

		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		const auto target = holder(*level, _guidA).target.get();
		ASSERT_TRUE(target.has_value());
		EXPECT_EQ(std::addressof(target.value()), b);
	}

	TEST_F(PostResolve, SelfReferenceResolves) {
		writeLevel(_archive, [&](auto& actors_) { writeHolder(actors_, _guidA, _guidA); });

		const auto level = load();

		expectTarget(*level, _guidA, _guidA);
	}

	TEST_F(PostResolve, SaveLoadRoundTripKeepsRefs) {
		const auto componentB = generate_component_guid();
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, _guidB, PartTarget { _guidB, componentB });
				writeHolder(actors_, _guidB, invalid_actor_guid, None, {}, componentB);
			}
		);
		BufferArchive saved {};
		{
			const auto level = load();
			ASSERT_TRUE(checkSaveAllowed(*level).has_value());
			auto structured = StructuredArchive { saved };
			access::Structure<engine::core::Level>::serialize(*level, structured.insertRootSlot().intoStruct());
		}
		// The first level's guids must be free before the second load.
		_registry.housekeeping().commit();

		const auto level = loadExpectingSuccess(saved, _sink);

		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		const auto target = holder(*level, _guidA).target.get();
		const auto part = holder(*level, _guidA).part.get();
		ASSERT_TRUE(target.has_value());
		ASSERT_TRUE(part.has_value());
		EXPECT_EQ(target.value().guid(), _guidB);
		EXPECT_EQ(part.value().getOwner()->guid(), _guidB);
	}

	TEST_F(PostResolve, DanglingRefRefusesSave) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, _guidB);
				writeHolder(actors_, _guidB, invalid_actor_guid);
			}
		);
		const auto level = load();
		ASSERT_TRUE(checkSaveAllowed(*level).has_value());

		ASSERT_TRUE(level->destroyActor(actorByGuid(*level, _guidB)));

		expectSaveRefused(*level);
	}

	TEST_F(PostResolve, ContextlessLoadMarksRefHolders) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, _guidB);
				writeHolder(actors_, _guidB, invalid_actor_guid);
			}
		);
		auto level = make_root_like_level();

		_archive.seek(0);
		RootScopedSlot root { _archive, ScopedSlotStateFlag::eClean };
		access::Structure<engine::core::Level>::hydrate(root.asStruct(), *level);

		ASSERT_NE(actorByGuid(*level, _guidA), nullptr);
		EXPECT_TRUE(actorByGuid(*level, _guidA)->carriesUnknownData());
		EXPECT_EQ(holder(*level, _guidA).target.handle(), Handle {});
		ASSERT_NE(actorByGuid(*level, _guidB), nullptr);
		EXPECT_FALSE(actorByGuid(*level, _guidB)->carriesUnknownData());
	}
}
