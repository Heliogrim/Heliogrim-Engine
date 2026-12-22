#include "pch.h"

/**/

#include <algorithm>
#include <array>
#include <format>

#include "PostResolveTypes.hpp"
#include "SpawnEngine.hpp"
#include "TestArchetypes.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Reflect;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim.Actors;

using namespace hg;
using namespace hg::engine::acs;
using hg::engine::diag::CollectingSink;
using hg::engine::resource::BufferArchive;
using hg::engine::serialization::RootScopedSlot;
using hg::engine::serialization::ScopedSlotStateFlag;
using hg::engine::serialization::StructuredArchive;
using hg::engine::serialization::LoadContext;

namespace serialAccess = hg::engine::serialization::access;

namespace hg::test {
	struct PendingRefsHolder {};
}

template <>
struct hg::engine::serialization::access::StructureRefs<hg::test::PendingRefsHolder> {
	constexpr static auto refs = std::tuple { 0 };
};

namespace hg::test {
	static_assert(needs_resolve_v<PendingRefsHolder>);
	static_assert(not needs_resolve_v<HierarchyComponent>);
	static_assert(not archetype_needs_resolve_v<CameraActor>);

	/* Only the layout matters to the trait, so this is never built. */
	struct ResolveProbe {
		using layout = ActorLayout<Slot<"holder", PendingRefsHolder>>;
	};

	static_assert(archetype_needs_resolve_v<ResolveProbe>);

	namespace {
		using HeliogrimApi::test_engine::SpawnEngine;
		using HeliogrimApi::TestTank;

		std::array<ActorRef<Actor>, 2> boundRefs {};
		std::array<ComponentKey, 3> boundKeys {};

		BindResult testBind(ref<Actor>, u32, const u32 ordinal_, ref<const ResolvedTarget> target_);

		BindResult keyBind(ref<Actor>, u32, const u32 ordinal_, ref<const ResolvedTarget> target_);

		BindResult rejectBind(ref<Actor>, u32, u32, ref<const ResolvedTarget>);

		class PendingRefs_ {
		public:
			PendingRefs_() {
				boundRefs = {};
				boundKeys = {};
			}

		public:
			uptr<SpawnEngine> engine = make_uptr<SpawnEngine>();
			ref<Registry> registry = *::hg::engine::ActorModule::get()->getRegistry();
		};

		ptr<Actor> home(ref<Registry> registry_, const ptr<Actor> actor_);

		Vector<String> warningNotes(ref<LoadContext> ctx_);
	}

	TEST(PendingRefs, TruncateAndRebindHolder) {
		const ActorGuid guid { generate_actor_guid() };
		PendingRefs list {};
		list.setOwner(3u);
		list.push(unboundHolder, 0u, RefTarget { guid, {} }, &testBind, "target", refl::TypeId<Actor>());
		const auto mark = list.size();
		list.push(unboundHolder, 1u, RefTarget { guid, {} }, &testBind, "other", refl::TypeId<Actor>());

		list.rebindHolder(mark, ComponentSerial { 2u });
		EXPECT_EQ(list.entries()[0].holder, unboundHolder);
		EXPECT_EQ(list.entries()[1].holder, 2u);
		EXPECT_EQ(list.entries()[1].owner, 3u);

		list.truncate(mark);
		EXPECT_EQ(list.size(), 1uLL);
	}

	TEST(PendingRefs, ResolvesHomedTarget) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto b = CreateActor();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()), home(env.registry, b.get()) };

		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { homed[1]->guid(), {} }, &testBind, "target", refl::TypeId<Actor>());
		LoadContext ctx { 1uLL << 20 };

		const auto open = resolvePending(homed, list.entries());
		EXPECT_TRUE(open.empty());
		reportUnresolved(homed, open, ctx);
		EXPECT_EQ(boundRefs[0].get().value().guid(), homed[1]->guid());
		EXPECT_EQ(ctx.warningCount(), 0uLL);
		EXPECT_FALSE(homed[0]->carriesUnknownData());
	}

	TEST(PendingRefs, MissWarnsAndMarksOwner) {
		PendingRefs_ env {};
		auto a = CreateActor();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()) };
		const ActorGuid missing { generate_actor_guid() };

		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { missing, {} }, &testBind, "target", refl::TypeId<Actor>());
		LoadContext ctx { 1uLL << 20 };

		const auto open = resolvePending(homed, list.entries());
		ASSERT_EQ(open.size(), 1uLL);
		EXPECT_EQ(open[0].reason, UnresolvedReason::eNoActor);
		EXPECT_FALSE(homed[0]->carriesUnknownData());

		reportUnresolved(homed, open, ctx);
		EXPECT_EQ(ctx.warningCount(), 1uLL);
		EXPECT_TRUE(homed[0]->carriesUnknownData());
		EXPECT_EQ(boundRefs[0].handle(), Handle {});

		CollectingSink sink {};
		ASSERT_TRUE(ctx.finish(sink, "ctx").has_value());
		const auto& d = sink.items().front();
		EXPECT_EQ(d.code()->key, "unresolved-reference");
		EXPECT_EQ(d.notes().front(), "no live actor has guid " + encodeGuid4228(missing));
		EXPECT_EQ(
			std::get<engine::diag::AssetPath>(d.primary()).recordPath,
			"actor " + encodeGuid4228(homed[0]->guid()) + " / actor / target"
		);
	}

	TEST(PendingRefs, MistypeWarnsWithTypeNote) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto b = CreateActor();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()), home(env.registry, b.get()) };

		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { homed[1]->guid(), {} }, &rejectBind, "", refl::TypeId<CameraActor>());
		LoadContext ctx { 1uLL << 20 };

		const auto open = resolvePending(homed, list.entries());
		ASSERT_EQ(open.size(), 1uLL);
		EXPECT_EQ(open[0].reason, UnresolvedReason::eMistyped);
		reportUnresolved(homed, open, ctx);

		EXPECT_TRUE(homed[0]->carriesUnknownData());
		EXPECT_EQ(ctx.warningCount(), 1uLL);
		EXPECT_EQ(
			warningNotes(ctx).front(),
			std::format(
				"target actor {} has type {:#x}, expected {:#x}",
				encodeGuid4228(homed[1]->guid()),
				homed[1]->getMetaClass()->typeId().data,
				refl::TypeId<CameraActor>().data
			)
		);
	}

	TEST(PendingRefs, InvalidComponentGuidFindsNothing) {
		PendingRefs_ env {};
		HeliogrimApi::registerPostResolveSchemes(*env.engine);
		LoadContext ctx { 1uLL << 20 };

		BufferArchive archive {};
		{
			auto structured = StructuredArchive { archive };
			auto actor = structured.insertRootSlot().intoStruct();
			HeliogrimApi::writeRefHolder(
				actor,
				generate_actor_guid(),
				invalid_actor_guid,
				None,
				{},
				invalid_component_guid
			);
		}
		archive.seek(0);
		const auto root = RootScopedSlot { archive, ScopedSlotStateFlag::eClean, &ctx };
		auto* const loaded = engine::serialization::ActorScheme<HeliogrimApi::RefHolderActor>::deserialize<
			serialAccess::Structure<HeliogrimApi::RefHolderActor>>(root, &env.registry);
		ASSERT_NE(loaded, nullptr);
		ASSERT_EQ(loaded->getComponents().size(), 1uz);
		ASSERT_EQ((*loaded->getComponents().begin())->guid(), invalid_component_guid);
		const Vector<ptr<Actor>> homed { home(env.registry, loaded) };

		PendingRefs list {};
		list.push(
			actorHolder, 0u, RefTarget { homed[0]->guid(), invalid_component_guid },
			&keyBind, "g", refl::TypeId<HierarchyComponent>()
		);

		const auto open = resolvePending(homed, list.entries());
		ASSERT_EQ(open.size(), 1uLL);
		EXPECT_EQ(open[0].reason, UnresolvedReason::eNoComponent);

		env.registry.destroyActor(static_cast<ptr<Actor>>(homed[0]));
	}

	TEST(PendingRefs, MistypedComponentNoteNamesTheComponent) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto camera = CreateActor<CameraActor>();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()), home(env.registry, camera.get()) };
		(void)camera.release();

		const auto target = homed[1]->guid();
		PendingRefs list {};
		list.push(
			actorHolder, 0u, RefTarget { target, String { "mount/camera" } },
			&rejectBind, "", refl::TypeId<CameraActor>()
		);
		LoadContext ctx { 1uLL << 20 };

		const auto open = resolvePending(homed, list.entries());
		ASSERT_EQ(open.size(), 1uLL);
		reportUnresolved(homed, open, ctx);
		EXPECT_EQ(
			warningNotes(ctx).front(),
			std::format(
				"target component mount/camera of actor {} has type {:#x}, expected {:#x}",
				encodeGuid4228(target),
				open[0].actual.data,
				refl::TypeId<CameraActor>().data
			)
		);

		env.registry.destroyArchetypeActor(homed[1]);
	}

	TEST(PendingRefs, NullHomedOwnerIsSkipped) {
		PendingRefs_ env {};
		const Vector<ptr<Actor>> homed { nullptr };

		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { generate_actor_guid(), {} }, &testBind, "target", refl::TypeId<Actor>());
		LoadContext ctx { 1uLL << 20 };

		const auto open = resolvePending(homed, list.entries());
		EXPECT_TRUE(open.empty());
		reportUnresolved(homed, open, ctx);
		EXPECT_EQ(ctx.warningCount(), 0uLL);
	}

	TEST(PendingRefs, BindReplacesCachedNone) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto b = CreateActor();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()), home(env.registry, b.get()) };

		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { homed[1]->guid(), {} }, &testBind, "target", refl::TypeId<Actor>());

		EXPECT_EQ(boundRefs[0].get(), None);
		EXPECT_TRUE(resolvePending(homed, list.entries()).empty());
		EXPECT_EQ(boundRefs[0].get().value().guid(), homed[1]->guid());
	}

	TEST(PendingRefs, RefIntoLostActorIsReturned) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto lost = CreateActor();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()), nullptr };

		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { lost->guid(), {} }, &testBind, "target", refl::TypeId<Actor>());

		ASSERT_EQ(resolvePending(homed, list.entries()).size(), 1uLL);
	}

	TEST(PendingRefs, SetFieldIsNotOverwritten) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto b = CreateActor();
		auto c = CreateActor();
		const Vector<ptr<Actor>> homed {
			home(env.registry, a.get()),
			home(env.registry, b.get()),
			home(env.registry, c.get())
		};
		RefAccess::handle(boundRefs[0]) = env.registry.handleOf(*homed[2]);

		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { homed[1]->guid(), {} }, &testBind, "target", refl::TypeId<Actor>());

		EXPECT_TRUE(resolvePending(homed, list.entries()).empty());
		EXPECT_EQ(boundRefs[0].get().value().guid(), homed[2]->guid());
	}

	TEST(PendingRefs, ContextReachesList) {
		PendingRefs list {};
		LoadContext ctx { 1uLL << 20 };
		ctx.setPendingRefs(&list);
		EXPECT_EQ(ctx.pendingRefs().get(), &list);
	}

	TEST(PendingRefs, FindEntryByKey) {
		PendingRefs_ env {};
		auto tank = CreateActor<TestTank>();
		const auto actorClass = tank->getArchetype();

		const auto hub = actorClass->findEntry("body/wheels/2/hub");
		const auto turret = actorClass->findEntry("body/turret");
		ASSERT_TRUE(hub.has_value());
		ASSERT_TRUE(turret.has_value());
		EXPECT_NE(hub.value(), turret.value());
		EXPECT_EQ(actorClass->findEntry("body/wheels/4/hub"), None);
		EXPECT_EQ(actorClass->findEntry(""), None);
	}

	TEST(PendingRefs, ResolvesComponentLocators) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto camera = CreateActor<CameraActor>();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()), home(env.registry, camera.get()) };
		(void)camera.release();

		const auto actorClass = homed[1]->getArchetype();
		const auto entry = actorClass->findEntry("mount/camera");
		ASSERT_TRUE(entry.has_value());
		auto&& components = homed[1]->getComponents();
		const auto found = ::hg::FindIf(
			components,
			[&](const auto* const component_) {
				return component_->serial() == ComponentSerial { entry.value() };
			}
		);
		ASSERT_NE(found, components.end());
		const auto componentGuid = (*found)->guid();

		const auto target = homed[1]->guid();
		const auto type = refl::TypeId<HierarchyComponent>();
		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { target, componentGuid }, &keyBind, "guid", type);
		list.push(actorHolder, 1u, RefTarget { target, String { "mount/camera" } }, &keyBind, "key", type);
		list.push(
			actorHolder, 2u, RefTarget { target, LayoutEntry { entry.value(), actorClass->layoutHash() } },
			&keyBind, "", type
		);

		EXPECT_TRUE(resolvePending(homed, list.entries()).empty());
		const auto handle = env.registry.handleOf(*homed[1]);
		const ComponentKey expected { handle.uid(), handle.location(), ComponentSerial { entry.value() } };
		for (const auto& key : boundKeys) {
			EXPECT_EQ(key, expected);
		}

		env.registry.destroyArchetypeActor(homed[1]);
	}

	TEST(PendingRefs, MissingComponentWarns) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto camera = CreateActor<CameraActor>();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()), home(env.registry, camera.get()) };
		(void)camera.release();

		const auto target = homed[1]->guid();
		const auto type = refl::TypeId<HierarchyComponent>();
		const auto hash = homed[1]->getArchetype()->layoutHash();
		const ComponentGuid missingGuid { generate_component_guid() };
		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { target, missingGuid }, &keyBind, "g", type);
		list.push(actorHolder, 1u, RefTarget { target, String { "mount/nope" } }, &keyBind, "k", type);
		list.push(actorHolder, 2u, RefTarget { target, LayoutEntry { 0u, hash + 1uLL } }, &keyBind, "", type);
		LoadContext ctx { 1uLL << 20 };

		const auto open = resolvePending(homed, list.entries());
		ASSERT_EQ(open.size(), 3uLL);
		for (const auto& unresolved : open) {
			EXPECT_EQ(unresolved.reason, UnresolvedReason::eNoComponent);
		}

		reportUnresolved(homed, open, ctx);
		const auto notes = warningNotes(ctx);
		const auto subject = "target actor " + encodeGuid4228(target) + " has no component ";
		EXPECT_EQ(notes[2], subject + "mount/nope");
		EXPECT_TRUE(std::ranges::contains(notes, subject + encodeGuid4228(missingGuid)));
		EXPECT_TRUE(std::ranges::contains(notes, subject + "entry 0"));

		env.registry.destroyArchetypeActor(homed[1]);
	}

	TEST(PendingRefs, BadEntryOrNoArchetypeFindsNothing) {
		PendingRefs_ env {};
		auto a = CreateActor();
		auto camera = CreateActor<CameraActor>();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()), home(env.registry, camera.get()) };
		(void)camera.release();
		ASSERT_EQ(homed[0]->getArchetype(), nullptr);

		const auto* const actorClass = homed[1]->getArchetype();
		const auto hash = actorClass->layoutHash();
		const auto outOfRange = static_cast<u32>(actorClass->entries().size());
		const auto type = refl::TypeId<HierarchyComponent>();
		const auto plain = homed[0]->guid();
		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { homed[1]->guid(), LayoutEntry { outOfRange, hash } }, &keyBind, "", type);
		list.push(actorHolder, 1u, RefTarget { plain, String { "mount" } }, &keyBind, "", type);
		list.push(actorHolder, 2u, RefTarget { plain, LayoutEntry { 0u, hash } }, &keyBind, "", type);

		const auto open = resolvePending(homed, list.entries());
		ASSERT_EQ(open.size(), 3uLL);
		for (const auto& unresolved : open) {
			EXPECT_EQ(unresolved.reason, UnresolvedReason::eNoComponent);
		}

		env.registry.destroyArchetypeActor(homed[1]);
	}

	TEST(PendingRefs, PathNamesHolderAndOrdinal) {
		PendingRefs_ env {};
		auto a = CreateActor<CameraActor>();
		const Vector<ptr<Actor>> homed { home(env.registry, a.get()) };
		(void)a.release();
		const auto* const component = *homed[0]->getComponents().begin();

		PendingRefs list {};
		const RefTarget missing { generate_actor_guid(), {} };
		const auto type = refl::TypeId<Actor>();
		list.push(static_cast<u32>(component->serial()), 3u, RefTarget { missing }, &testBind, "", type);
		list.push(4000u, 0u, RefTarget { missing }, &testBind, "target", type);
		LoadContext ctx { 1uLL << 20 };
		reportUnresolved(homed, resolvePending(homed, list.entries()), ctx);

		CollectingSink sink {};
		ASSERT_TRUE(ctx.finish(sink, "ctx").has_value());
		ASSERT_EQ(sink.items().size(), 2uLL);
		const auto actor = "actor " + encodeGuid4228(homed[0]->guid()) + " / ";
		EXPECT_EQ(
			std::get<engine::diag::AssetPath>(sink.items()[0].primary()).recordPath,
			actor + encodeGuid4228(component->guid()) + " / ref #3"
		);
		EXPECT_EQ(
			std::get<engine::diag::AssetPath>(sink.items()[1].primary()).recordPath,
			actor + "component #4000 / target"
		);

		env.registry.destroyArchetypeActor(homed[0]);
	}

	/**/

	namespace {
		BindResult testBind(ref<Actor>, u32, const u32 ordinal_, ref<const ResolvedTarget> target_) {
			auto& field = boundRefs[ordinal_];
			if (field.handle() != Handle {}) {
				return BindResult::eSkipped;
			}

			RefAccess::handle(field) = target_.actor;
			RefAccess::epoch(field) = ~0uLL;
			return BindResult::eBound;
		}

		BindResult keyBind(ref<Actor>, u32, const u32 ordinal_, ref<const ResolvedTarget> target_) {
			boundKeys[ordinal_] = target_.component;
			return BindResult::eBound;
		}

		BindResult rejectBind(ref<Actor>, u32, u32, ref<const ResolvedTarget>) {
			return BindResult::eMistyped;
		}

		ptr<Actor> home(ref<Registry> registry_, const ptr<Actor> actor_) {
			return registry_.moveActor(actor_, registry_.acquireDomain());
		}

		Vector<String> warningNotes(ref<LoadContext> ctx_) {
			CollectingSink sink {};
			EXPECT_TRUE(ctx_.finish(sink, "ctx").has_value());
			Vector<String> out {};
			for (const auto& diagnostic : sink.items()) {
				EXPECT_EQ(diagnostic.code()->key, "unresolved-reference");
				for (const auto& note : diagnostic.notes()) {
					out.emplace_back(note);
				}
			}
			return out;
		}
	}
}
