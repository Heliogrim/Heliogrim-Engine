#include "pch.h"

/**/

#include "RelocationFixture.hpp"
#include "TestSupport.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Level;
import Engine.Physics.Components;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Components;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import std;

using namespace HeliogrimApi;
using namespace hg::engine::acs;
using namespace hg;

// gtest TEST bodies declare a member function TestBody(), which hides the fixture archetype of that name.
using Body = HeliogrimApi::TestBody;

namespace hg::test {
	namespace {
		// Writes a transform before it has a key.
		class MovesOnConstruction :
			public InheritMeta<MovesOnConstruction, Actor> {
		public:
			constexpr static type_id typeId { "MovesOnConstruction"_typeId };

		public:
			explicit MovesOnConstruction(ref<const ActorInitializer> initializer_) :
				InheritMeta(initializer_) {
				auto& component = *addComponent<HierarchyComponent>();
				component.setLocalTransform(Transform({}, {}, math::vec3 { 2.F }));
			}
		};

		struct WishStub : InheritMeta<WishStub, HierarchyComponent> {
		public:
			constexpr static ComponentTypeId typeId { "WishStub"_typeId };

		public:
			using InheritMeta::InheritMeta;
			WishStub() = delete;

		public:
			void look() noexcept {
				mark<engine::acs::ChangeKind::eValue>();
			}
		};

		class SceneChangeNumbers :
			public Relocation {
		protected:
			struct Visit {
				bool operator==(ref<const Visit>) const = default;

				ptr<const HierarchyComponent> component;
				bool transform;
				bool value;
			};

		protected:
			// Fills the fixture region until it holds two chunks.
			void growToTwoChunks() {
				const auto* const region = registry().region(_domain, &Body::actorClass());
				for (size_t guard = 0uLL; region->chunkCount() < 2u && guard < 100000uLL; ++guard) {
					const auto more = registry().createActors(&Body::actorClass(), 1uLL, _domain);
					_actors.insert(_actors.end(), more.begin(), more.end());
				}
				ASSERT_EQ(region->chunkCount(), 2u);
			}

			[[nodiscard]] ptr<Actor> pooledActor(const DomainId domain_) const {
				return registry().createActor<Actor>(domain_, ActorInitializer { registry() });
			}

			[[nodiscard]] static ref<HierarchyComponent> addChild(const ptr<Actor> actor_, ref<HierarchyComponent> parent_) {
				return *actor_->addComponent<HierarchyComponent>({ .parent = Some<ref<HierarchyComponent>>(parent_) });
			}

			template <typename Type_>
			[[nodiscard]] ChangeReaderId wish(const bool transform_ = true, const bool value_ = true) const {
				return registry().addChangeReader(
					std::array { ChangeWish::of<Type_>({ .transform = transform_, .value = value_ }) }
				);
			}

			[[nodiscard]] Vector<Visit> visit(ref<ChangeCursor> cursor_) const {
				Vector<Visit> visits {};
				registry().forEachChanged(
					cursor_,
					[&visits](ref<HierarchyComponent> component_, const ChangeKinds kinds_) {
						visits.push_back({ &component_, kinds_.transform, kinds_.value });
					}
				);
				return visits;
			}

			[[nodiscard]] Vector<Visit> visit(const ChangeNumber seen_) const {
				const auto all = wish<HierarchyComponent>();
				ChangeCursor cursor { all };
				cursor.debugReadUpTo(seen_);
				auto visits = visit(cursor);
				registry().removeChangeReader(all);
				return visits;
			}

			// Visits of the reader after `seen_`.
			[[nodiscard]] size_t visitedBy(const ChangeReaderId reader_, const ChangeNumber seen_) const {
				ChangeCursor cursor { reader_ };
				cursor.debugReadUpTo(seen_);
				return visit(cursor).size();
			}

			[[nodiscard]] static ref<WishStub> stubBelow(const ptr<Actor> actor_, ref<HierarchyComponent> parent_) {
				return *actor_->addComponent<WishStub>({ .parent = Some<ref<HierarchyComponent>>(parent_) });
			}

			[[nodiscard]] static ref<HierarchyComponent> cameraOf(const ptr<Actor> actor_) {
				return static_cast<ptr<Body>>(actor_)->get<"camera">();
			}

			[[nodiscard]] ChangeNumber now() const noexcept {
				return registry().changes().now();
			}

			[[nodiscard]] static bool changedAt(ref<const HierarchyComponent> component_, const ChangeNumber number_) {
				return component_.transformChanged() == static_cast<StoredNumber>(number_.value);
			}

		protected:
			[[nodiscard]] static Transform scaled(const float factor_) {
				return Transform({}, {}, math::vec3 { factor_ });
			}

			[[nodiscard]] static uptr<engine::core::Universe> makeUniverse() {
				DenseSet<Arci<engine::core::Level>> levels {};
				levels.insert(engine::core::make_root_like_level());
				return make_uptr<engine::core::Universe>(make_uptr<hg::test::StubScene>(), std::move(levels));
			}
		};
	}

	TEST_F(SceneChangeNumbers, FirstReadNeedsNoClosedNumber) {
		const auto all = wish<HierarchyComponent>();
		ChangeCursor cursor { all };

		EXPECT_FALSE(visit(cursor).empty());
		EXPECT_TRUE(visit(cursor).empty());
		registry().removeChangeReader(all);
	}

	TEST_F(SceneChangeNumbers, SkipBeforeTheFirstReadLeavesItWhole) {
		const auto all = wish<HierarchyComponent>();
		ChangeCursor fresh { all };
		ChangeCursor skipped { all };
		skipped.skipTo(registry().closeChanges());

		const auto whole = visit(fresh);
		EXPECT_FALSE(whole.empty());
		EXPECT_EQ(visit(skipped), whole);
		registry().removeChangeReader(all);
	}

	TEST_F(SceneChangeNumbers, MoveToDomainKeepsNumber) {
		const auto target = registry().acquireDomain();
		auto* const archetype = _actors[0];
		auto* const pooled = pooledActor(_domain);
		static_cast<void>(pooled->addComponent<HierarchyComponent>());

		for (auto* const actor : { archetype, pooled }) {
			auto& before = actor == archetype ? cameraOf(actor) : *actor->getRootComponent();
			before.setLocalTransform(scaled(2.F));
			const auto written = registry().closeChanges();

			auto* const moved = registry().moveActor(actor, target);
			auto& after = actor == archetype ? cameraOf(moved) : *moved->getRootComponent();

			EXPECT_TRUE(changedAt(after, written));
			EXPECT_EQ(visit(ChangeNumber { written.value - 1uLL }), (Vector<Visit> { { &after, true, false } }));

			after.setLocalTransform(scaled(3.F));
			EXPECT_EQ(visit(written), (Vector<Visit> { { &after, true, false } }));
			static_cast<void>(registry().closeChanges());
		}

		registry().debugDestroyLive(target);
	}

	TEST_F(SceneChangeNumbers, OldAddressRecordsNothing) {
		const auto target = registry().acquireDomain();
		auto* const actor = _actors[0];
		auto& old = cameraOf(actor);
		auto* const moved = registry().moveActor(actor, target);
		ASSERT_NE(moved, actor);
		// It takes the places of the moved actor.
		const auto next = registry().createActors(&Body::actorClass(), 1uLL, _domain);
		const auto seen = registry().closeChanges();

		old.setLocalTransform(scaled(2.F));

		EXPECT_TRUE(visit(seen).empty());
		EXPECT_EQ(cameraOf(next[0]).transformChanged(), unchangedAt(ChangeNumber { seen.value }));
		registry().debugDestroyLive(target);
	}

	TEST_F(SceneChangeNumbers, MoveOutOfAnEndingDomainKeepsNumber) {
		const auto source = registry().acquireDomain();
		auto* const actor = registry().createActors(&Body::actorClass(), 1uLL, source)[0];
		auto* const pooled = pooledActor(source);
		static_cast<void>(pooled->addComponent<HierarchyComponent>());
		const auto seen = registry().closeChanges();
		cameraOf(actor).setLocalTransform(scaled(2.F));
		pooled->getRootComponent()->setLocalTransform(scaled(2.F));

		// Their pages were unchanged before; the last move frees the source.
		auto* const moved = registry().moveActor(actor, _domain);
		ASSERT_EQ(registry().moveActor(pooled, _domain), pooled);
		registry().releaseDomain(source);

		const auto visited = visit(seen);
		EXPECT_EQ(visited.size(), 2uLL);
		EXPECT_EQ(std::ranges::count(visited, Visit { &cameraOf(moved), true, false }), 1);
		EXPECT_EQ(std::ranges::count(visited, Visit { &*pooled->getRootComponent(), true, false }), 1);
	}

	TEST_F(SceneChangeNumbers, ManyComponentsVisitsParentsFirst) {
		constexpr u32 levels = 40u;
		auto* const actor = pooledActor(_domain);
		Vector<ptr<HierarchyComponent>> chain { &*actor->addComponent<HierarchyComponent>() };
		while (chain.size() < levels) {
			chain.push_back(&addChild(actor, *chain.back()));
		}
		auto& aside = addChild(actor, *chain.front());
		const auto seen = registry().closeChanges();

		chain[3]->setLocalTransform(scaled(2.F));

		Vector<Visit> expected {};
		for (auto* const component : chain | std::views::drop(3)) {
			expected.push_back({ component, true, false });
		}
		EXPECT_EQ(visit(seen), expected);
		EXPECT_FALSE(changedAt(aside, now()));

		// The root has no parent, so only the count of components asks for a visit of the whole actor.
		const auto next = registry().closeChanges();
		chain.front()->setLocalTransform(scaled(3.F));

		auto visited = visit(next);
		EXPECT_EQ(std::ranges::count(visited, Visit { &aside, true, false }), 1);
		// Parents come first.
		std::erase(visited, Visit { &aside, true, false });
		EXPECT_TRUE(std::ranges::equal(visited, chain, {}, &Visit::component));
	}

	TEST_F(SceneChangeNumbers, SharedActorAcrossPagesIsVisitedOnce) {
		const auto domain = registry().acquireDomain();
		const auto fill = [](const ptr<Actor> actor_, ref<HierarchyComponent> root_, const size_t count_) {
			Vector<ptr<HierarchyComponent>> children {};
			while (children.size() < count_) {
				children.push_back(&addChild(actor_, root_));
			}
			return children;
		};
		auto* const first = pooledActor(domain);
		auto& firstRoot = *first->addComponent<HierarchyComponent>();
		const auto early = fill(first, firstRoot, NumberPage::groupSize);
		auto* const second = pooledActor(domain);
		auto& secondRoot = *second->addComponent<HierarchyComponent>();
		const auto between = fill(second, secondRoot, NumberPage::groupSize);
		// More than one page holds: the last child lies behind the second actor, on the next page.
		const auto late = fill(first, firstRoot, NumberPage::capacity);
		const auto seen = registry().closeChanges();

		for (auto* const component : { early.front(), between.front(), late.back() }) {
			component->setLocalTransform(scaled(2.F));
		}

		const auto visited = visit(seen);
		EXPECT_EQ(visited.size(), 3uLL);
		for (auto* const component : { early.front(), between.front(), late.back() }) {
			EXPECT_EQ(std::ranges::count(visited, Visit { component, true, false }), 1);
		}
		registry().debugDestroyLive(domain);
	}

	TEST_F(SceneChangeNumbers, AppendedComponentIsVisitedAfterItsParents) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto& former = addChild(actor, root);
		auto& branch = addChild(actor, root);
		auto& child = addChild(actor, branch);
		// The last component takes its place in the set, before its own parent.
		actor->destroyComponent(former);
		ASSERT_TRUE(std::ranges::equal(actor->getComponents(), std::array { &root, &child, &branch }));

		auto& appended = addChild(actor, child);
		const auto seen = registry().closeChanges();
		root.setLocalTransform(scaled(2.F));

		const Vector<Visit> expected {
			{ &root, true, false },
			{ &branch, true, false },
			{ &child, true, false },
			{ &appended, true, false }
		};
		EXPECT_EQ(visit(seen), expected);
	}

	TEST_F(SceneChangeNumbers, ParentInAnotherActorIsNotFollowed) {
		const auto makeComponent = [](const ptr<Actor> owner_, ptr<HierarchyComponent> parent_) {
			return HierarchyComponent {
				generate_component_guid(), CachedActorPointer { invalid_actor_guid, owner_ }, ::hg::move(parent_)
			};
		};
		ChangeClock clock {};
		ChangeReaders readers {};
		const auto reader = readers.add(std::array { ChangeWish::of<HierarchyComponent>({ .transform = true }) }).id;
		NumberStore store { clock, DomainId {}, readers };
		auto parent = makeComponent(pooledActor(_domain), nullptr);
		auto child = makeComponent(pooledActor(_domain), &parent);

		CompactSet<ptr<HierarchyComponent>> others {};
		others.insert(&parent);
		store.append(parent, ComponentRange::dynamic(others));
		CompactSet<ptr<HierarchyComponent>> own {};
		own.insert(&child);
		store.append(child, ComponentRange::dynamic(own));

		const auto seen = clock.advance();
		parent.setLocalTransform(scaled(2.F));

		Vector<NumberHit> hits(NumberPage::capacity);
		hits.resize(store.collect(0u, seen, clock.now(), hits, reader));
		ASSERT_EQ(hits.size(), 1uLL);
		EXPECT_EQ(hits[0].component, &parent);
	}

	TEST_F(SceneChangeNumbers, MovedArchetypeKeepsEveryNumber) {
		const auto target = registry().acquireDomain();
		auto* const actor = _actors[0];
		ASSERT_GT(actor->getComponents().size(), 2uLL);
		Vector<StoredNumber> written {};
		for (auto* const component : actor->getComponents()) {
			component->setLocalTransform(scaled(2.F));
			written.push_back(static_cast<StoredNumber>(registry().closeChanges().value));
		}

		auto* const moved = registry().moveActor(actor, target);
		ASSERT_NE(moved, actor);

		EXPECT_TRUE(std::ranges::equal(moved->getComponents(), written, {}, &HierarchyComponent::transformChanged));

		const auto seen = registry().closeChanges();
		moved->getRootComponent()->setLocalTransform(scaled(3.F));
		EXPECT_TRUE(std::ranges::is_permutation(visit(seen), moved->getComponents(), {}, &Visit::component));

		registry().debugDestroyLive(target);
	}

	TEST_F(SceneChangeNumbers, BothKindsInOneActor) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto& parent = *actor->addComponent<PointLightComponent>({ .parent = Some<ref<HierarchyComponent>>(root) });
		auto& child = addChild(actor, parent);
		auto& light = *actor->addComponent<PointLightComponent>({ .parent = Some<ref<HierarchyComponent>>(root) });
		const auto seen = registry().closeChanges();

		parent.setLocalTransform(scaled(2.F));
		parent.setDistanceLimit(8.F);
		light.setDistanceLimit(8.F);

		const auto visited = visit(seen);
		EXPECT_EQ(visited.size(), 3uLL);
		EXPECT_EQ(std::ranges::count(visited, Visit { &parent, true, true }), 1);
		EXPECT_EQ(std::ranges::count(visited, Visit { &child, true, false }), 1);
		EXPECT_EQ(std::ranges::count(visited, Visit { &light, false, true }), 1);
	}

	TEST_F(SceneChangeNumbers, HousekeepRebindsNumbers) {
		auto* const actor = _actors[0];
		const auto handle = registry().handleOf(*actor);
		cameraOf(actor).setLocalTransform(scaled(2.F));
		const auto written = now();

		registry().relocation().enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 0u).value());
		registry().housekeep([](ref<const RelocationTable>) {});

		auto* const moved = registry().resolve(handle);
		ASSERT_NE(moved, actor);
		auto& camera = cameraOf(moved);
		EXPECT_TRUE(changedAt(camera, written));
		EXPECT_EQ(visit(ChangeNumber {}), (Vector<Visit> { { &camera, true, false } }));

		const auto seen = registry().closeChanges();
		camera.setLocalTransform(scaled(3.F));
		EXPECT_EQ(visit(seen), (Vector<Visit> { { &camera, true, false } }));
	}

	TEST_F(SceneChangeNumbers, TwoChunksInOneHousekeepRebindNumbers) {
		const auto* const region = registry().region(_domain, &Body::actorClass());
		for (size_t guard = 0uLL; region->chunkCount() < 2u && guard < 100000uLL; ++guard) {
			const auto more = registry().createActors(&Body::actorClass(), 1uLL, _domain);
			_actors.insert(_actors.end(), more.begin(), more.end());
		}
		ASSERT_EQ(region->chunkCount(), 2u);

		// One free slot in chunk 0: chunk 1 moves first and fills it, then chunk 0 moves that actor again.
		registry().destroyArchetypeActor(_actors.front());
		_actors.erase(_actors.begin());
		registry().housekeep([](ref<const RelocationTable>) {});
		ASSERT_EQ(region->chunkCount(), 2u);
		ASSERT_EQ(region->stats(0u).live, region->stats(0u).capacity - 1u);
		ASSERT_EQ(region->stats(1u).live, 1u);

		Vector<Handle> handles {};
		for (auto* const actor : _actors) {
			cameraOf(actor).setLocalTransform(scaled(2.F));
			handles.emplace_back(registry().handleOf(*actor));
		}

		auto& barrier = registry().relocation();
		barrier.enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 0u).value());
		barrier.enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 1u).value());
		const auto* address = reinterpret_cast<ptr<const std::byte>>(_actors.back());
		u32 moves = 0u;
		registry().housekeep(
			[&address, &moves](ref<const RelocationTable> table_) {
				if (const auto* const next = table_.lookup(address)) {
					address = next;
					++moves;
				}
			}
		);
		EXPECT_EQ(moves, 2u);

		Vector<ptr<const HierarchyComponent>> visited {};
		for (const auto& entry : visit(ChangeNumber {})) {
			visited.emplace_back(entry.component);
		}
		EXPECT_EQ(visited.size(), handles.size());
		for (const auto handle : handles) {
			auto* const actor = registry().resolve(handle);
			ASSERT_NE(actor, nullptr);
			EXPECT_TRUE(changedAt(cameraOf(actor), now()));
			EXPECT_EQ(std::ranges::count(visited, &cameraOf(actor)), 1);
		}
	}

	TEST_F(SceneChangeNumbers, RecycledPlaceIsNotReported) {
		const auto target = registry().acquireDomain();
		auto* const leaving = pooledActor(_domain);
		auto& left = *leaving->addComponent<HierarchyComponent>();
		left.setLocalTransform(scaled(2.F));

		ASSERT_EQ(registry().moveActor(leaving, target), leaving);
		const auto& next = *pooledActor(_domain)->addComponent<HierarchyComponent>();

		EXPECT_EQ(visit(ChangeNumber {}), (Vector<Visit> { { &left, true, false } }));

		left.setLocalTransform(scaled(3.F));
		EXPECT_EQ(next.transformChanged(), unchangedAt(now()));

		registry().debugDestroyLive(target);
	}

	TEST_F(SceneChangeNumbers, DestroyedComponentLeavesNoNumber) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto& gone = addChild(actor, root);
		const auto seen = registry().closeChanges();
		gone.setLocalTransform(scaled(2.F));

		actor->destroyComponent(gone);
		// It takes the place of the destroyed one.
		const auto& next = addChild(actor, root);

		EXPECT_EQ(next.transformChanged(), unchangedAt(now()));
		EXPECT_TRUE(visit(seen).empty());
	}

	TEST_F(SceneChangeNumbers, SetRecordsComponent) {
		auto* const actor = _actors[0];
		auto& camera = cameraOf(actor);
		static_cast<void>(registry().closeChanges());

		camera.setLocalTransform(scaled(2.F));

		EXPECT_EQ(camera.transformChanged(), static_cast<StoredNumber>(now().value));
	}

	TEST_F(SceneChangeNumbers, EqualValueRecordsNothing) {
		auto* const actor = _actors[0];
		auto& camera = cameraOf(actor);
		camera.setLocalTransform(scaled(2.F));
		const auto set = now();
		static_cast<void>(registry().closeChanges());

		camera.setLocalTransform(scaled(2.F));

		EXPECT_EQ(camera.transformChanged(), static_cast<StoredNumber>(set.value));
	}

	TEST_F(SceneChangeNumbers, BulkRecordsLikeSingle) {
		growToTwoChunks();
		auto* const pooled = pooledActor(_domain);
		auto& pooledRoot = *pooled->addComponent<HierarchyComponent>();

		auto& first = cameraOf(_actors.front());
		auto& equal = cameraOf(_actors[1]);
		auto& last = cameraOf(_actors.back());
		const Vector<ptr<HierarchyComponent>> components { &first, &equal, &last, &pooledRoot };
		const Vector<Transform> values { scaled(2.F), Transform { equal.getLocalTransform() }, scaled(3.F), scaled(4.F) };
		static_cast<void>(registry().closeChanges());

		HierarchyComponent::setLocalTransforms(components, values);

		for (const auto* const component : { &first, &last, &pooledRoot }) {
			EXPECT_EQ(component->transformChanged(), static_cast<StoredNumber>(now().value));
		}
		EXPECT_EQ(equal.transformChanged(), unchangedAt(ChangeNumber { 1uLL }));

		const auto written = now();
		static_cast<void>(registry().closeChanges());

		HierarchyComponent::setLocalTransforms(components, values);

		for (const auto* const component : { &first, &last, &pooledRoot }) {
			EXPECT_TRUE(changedAt(*component, written));
		}
	}

	TEST_F(SceneChangeNumbers, BulkRecordsAcrossAlternatingPages) {
		growToTwoChunks();
		const auto nobody = CachedActorPointer { invalid_actor_guid, nullptr };
		HierarchyComponent loose { generate_component_guid(), CachedActorPointer { nobody }, nullptr };
		auto* const early = _actors[0];
		auto* const late = _actors.back();
		auto* const earlyAgain = _actors[1];
		const Vector<ptr<HierarchyComponent>> components {
			&cameraOf(early), &cameraOf(late), &loose, &cameraOf(earlyAgain)
		};
		const Vector<Transform> values(components.size(), scaled(2.F));
		static_cast<void>(registry().closeChanges());

		HierarchyComponent::setLocalTransforms(components, values);

		for (auto* const actor : { early, late, earlyAgain }) {
			EXPECT_EQ(cameraOf(actor).transformChanged(), static_cast<StoredNumber>(now().value));
		}
		EXPECT_EQ(loose.getLocalTransform(), values.front());
	}

	TEST_F(SceneChangeNumbers, AddedComponentStartsUnchanged) {
		EXPECT_EQ(cameraOf(_actors[0]).transformChanged(), unchangedAt(ChangeNumber { 1uLL }));
		EXPECT_EQ(cameraOf(_actors[0]).valueChanged(), unchangedAt(ChangeNumber { 1uLL }));
		static_cast<void>(registry().closeChanges());
		auto* const pooled = pooledActor(_domain);

		auto& root = *pooled->addComponent<HierarchyComponent>();
		const auto& child = addChild(pooled, root);

		const auto seen = ChangeNumber { now().value - 1uLL };
		for (const auto* const component : { static_cast<ptr<const HierarchyComponent>>(&root), &child }) {
			EXPECT_EQ(component->transformChanged(), unchangedAt(now()));
			EXPECT_EQ(component->valueChanged(), unchangedAt(now()));
			EXPECT_FALSE(isNewer(component->transformChanged(), seen, now()));
		}
	}

	TEST_F(SceneChangeNumbers, ValueSetterLeavesTransformNumber) {
		auto* const actor = pooledActor(_domain);
		auto& box = *actor->addComponent<BoxShapeGeometryComponent>();
		const auto moved = box.transformChanged();
		const GraphicsMaterialAssetHandle material {};
		static_cast<void>(registry().closeChanges());

		box.setInstanceMaterial(material);

		EXPECT_EQ(box.valueChanged(), static_cast<StoredNumber>(now().value));
		EXPECT_EQ(box.transformChanged(), moved);
		const auto set = now();
		static_cast<void>(registry().closeChanges());

		box.setInstanceMaterial(material);

		EXPECT_EQ(box.valueChanged(), static_cast<StoredNumber>(set.value));
	}

	TEST_F(SceneChangeNumbers, EveryValueSetterRecordsOnlyValueState) {
		struct Access : AssetHandle {
			static auto guidMember() noexcept { return &Access::_guid; }
			static auto typeMember() noexcept { return &Access::_type; }
			static auto refMember() noexcept { return &Access::_ref; }
		};

		auto geometry = engine::assets::StaticGeometry {
			AssetGuid { 1uL, 2u, 3u, 4uLL }, StringView { "geometry" }, engine::assets::AssetReferenceUrl {},
			engine::assets::AssetUrl {}, Vector<fs::Url> {},
			AutoArray<AssetGuid> { invalid_asset_guid, invalid_asset_guid }
		};
		StaticGeometryAssetHandle mesh {};
		mesh.*Access::guidMember() = geometry.getAssetGuid();
		mesh.*Access::typeMember() = engine::assets::StaticGeometry::typeId;
		mesh.*Access::refMember() = Some(static_cast<ref<engine::assets::Asset>>(geometry));
		const GraphicsMaterialAssetHandle material {};
		GraphicsMaterialAssetHandle skyMaterial {};
		skyMaterial.*Access::guidMember() = AssetGuid { 5uL, 6u, 7u, 8uLL };

		auto* const actor = pooledActor(_domain);
		auto& camera = *actor->addComponent<CameraComponent>();
		auto& box = *actor->addComponent<BoxShapeGeometryComponent>();
		auto& sphere = *actor->addComponent<SphereShapeGeometryComponent>();
		auto& model = *actor->addComponent<StaticGeometryComponent>();
		auto& sky = *actor->addComponent<SkyboxComponent>();
		auto& sun = *actor->addComponent<DirectionalLightComponent>();
		auto& point = *actor->addComponent<PointLightComponent>();
		auto& spot = *actor->addComponent<SpotLightComponent>();
		auto& ui = *actor->addComponent<UIComponent>();
		const auto window = make_sptr<engine::reflow::Window>();

		const auto records = [this](const ptr<const char> setter_, auto& component_, auto&& set_) {
			SCOPED_TRACE(setter_);
			const auto moved = component_.transformChanged();
			static_cast<void>(registry().closeChanges());

			set_(component_);

			EXPECT_EQ(component_.valueChanged(), static_cast<StoredNumber>(now().value));
			EXPECT_EQ(component_.transformChanged(), moved);

			// The same value again, or unsetting what is not set.
			const auto recorded = component_.valueChanged();
			static_cast<void>(registry().closeChanges());
			set_(component_);
			EXPECT_EQ(component_.valueChanged(), recorded);
		};

		using ::hg::engine::graphics::CameraProjectionMode;
		using ::hg::engine::graphics::CameraViewMode;
		const auto color = math::fvec3 { 0.25F, 0.5F, 0.75F };

		records("Camera::setFov", camera, [](auto& it_) { it_.setFov(90.F); });
		records("Camera::setAspectRatio", camera, [](auto& it_) { it_.setAspectRatio(2.F); });
		records("Camera::lockAspectRatio", camera, [](auto& it_) { it_.lockAspectRatio(true); });
		records("Camera::setFrustumVisible", camera, [](auto& it_) { it_.setFrustumVisible(true); });
		records("Camera::setOffset", camera, [](auto& it_) { it_.setOffset(math::vec3 { 1.F, 2.F, 3.F }); });
		records("Camera::setProjectMode", camera,
			[](auto& it_) { it_.setProjectMode(CameraProjectionMode::eOrthographic); }
		);
		records("Camera::setViewMode", camera, [](auto& it_) { it_.setViewMode(CameraViewMode::eLookAt); });
		records("Box::setExtent", box, [](auto& it_) { it_.setExtent(math::Vector3f32 { 2.F, 3.F, 4.F }); });
		records("Sphere::setRadius", sphere, [](auto& it_) { it_.setRadius(math::Vector1f32 { 4.F }); });
		records("UI::setWindow", ui, [&](auto& it_) { it_.setWindow(window); });
		records("Box::setInstanceMaterial", box, [&](auto& it_) { it_.setInstanceMaterial(material); });
		records("Box::unsetInstanceMaterial", box, [](auto& it_) { it_.unsetInstanceMaterial(); });
		records("Sphere::setInstanceMaterial", sphere, [&](auto& it_) { it_.setInstanceMaterial(material); });
		records("Sphere::unsetInstanceMaterial", sphere, [](auto& it_) { it_.unsetInstanceMaterial(); });
		records("StaticGeometry::setStaticGeometry", model, [&](auto& it_) { it_.setStaticGeometry(mesh); });
		records("StaticGeometry::setInstanceMaterial", model,
			[&](auto& it_) { it_.setInstanceMaterial(1u, material); }
		);
		records("StaticGeometry::unsetInstanceMaterial", model, [](auto& it_) { it_.unsetInstanceMaterial(1u); });
		records("Skybox::setSkyboxGeometry", sky, [&](auto& it_) { it_.setSkyboxGeometry(mesh); });
		records("Skybox::setSkyboxMaterial", sky, [&](auto& it_) { it_.setSkyboxMaterial(skyMaterial); });
		records("DirectionalLight::setLuminance", sun, [&](auto& it_) { it_.setLuminance(color); });
		records("DirectionalLight::setDirection", sun,
			[](auto& it_) { it_.setDirection(math::Rotator { 0.F, 0.5F, 0.F }); }
		);
		records("PointLight::setLuminance", point, [&](auto& it_) { it_.setLuminance(color); });
		records("PointLight::setDistanceLimit", point, [](auto& it_) { it_.setDistanceLimit(8.F); });
		records("SpotLight::setLuminance", spot, [&](auto& it_) { it_.setLuminance(color); });
		records("SpotLight::setDistanceLimit", spot, [](auto& it_) { it_.setDistanceLimit(8.F); });
		records("SpotLight::setInnerCone", spot, [](auto& it_) { it_.setInnerCone(30.F); });
		records("SpotLight::setOuterCone", spot, [](auto& it_) { it_.setOuterCone(75.F); });
	}

	TEST_F(SceneChangeNumbers, LoadIntoAPlacedComponentIsReportedAsValue) {
		auto* const actor = pooledActor(_domain);
		auto& camera = *actor->addComponent<CameraComponent>();
		auto& box = *actor->addComponent<BoxShapeCollisionComponent>();
		const auto cameraSource = make<CameraComponent>();
		const auto boxSource = make<BoxShapeCollisionComponent>();
		boxSource->setLocalTransform(scaled(2.F));
		const auto collisions = wish<BoxShapeCollisionComponent>(false, true);
		const auto seen = registry().closeChanges();

		structuredRoundTrip<CameraComponent>(*cameraSource, camera);
		structuredRoundTrip<BoxShapeCollisionComponent>(*boxSource, box);

		const auto visits = visit(seen);
		ASSERT_EQ(visits.size(), 2uLL);
		EXPECT_EQ(std::ranges::count(visits, Visit { &camera, false, true }), 1);
		EXPECT_EQ(std::ranges::count(visits, Visit { &box, true, true }), 1);
		EXPECT_EQ(visitedBy(collisions, seen), 1uLL);
	}

	TEST_F(SceneChangeNumbers, ActorUnderConstructionRecordsNothing) {
		auto* const actor = registry().createActor<MovesOnConstruction>(_domain, ActorInitializer { registry() });
		ASSERT_NE(actor, nullptr);

		EXPECT_EQ(actor->getRootComponent()->transformChanged(), unchangedAt(now()));
	}

	TEST_F(SceneChangeNumbers, TeleportCoversChildren) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto& middle = addChild(actor, root);
		auto& leaf = addChild(actor, middle);
		auto& sibling = addChild(actor, root);
		static_cast<void>(registry().closeChanges());

		middle.teleportTo(scaled(2.F));

		const auto& teleports = registry().teleports();
		const auto seen = ChangeNumber { now().value - 1uLL };
		EXPECT_TRUE(teleports.teleportedSince(middle, seen, now()));
		EXPECT_TRUE(teleports.teleportedSince(leaf, seen, now()));
		EXPECT_FALSE(teleports.teleportedSince(root, seen, now()));
		EXPECT_FALSE(teleports.teleportedSince(sibling, seen, now()));
		EXPECT_FALSE(teleports.teleportedSince(middle, now(), now()));
	}

	TEST_F(SceneChangeNumbers, TeleportAnswerFollowsAnEmptyingList) {

		auto& camera = cameraOf(_actors[0]);
		auto teleports = TeleportList {};
		const auto before = ChangeNumber { now().value - 1uLL };

		EXPECT_FALSE(teleports.teleportedSince(camera, before, now()));

		teleports.record(now(), registry().handleOf(*_actors[0]).uid(), camera.serial());

		EXPECT_TRUE(teleports.teleportedSince(camera, before, now()));

		teleports.prune(ChangeNumber { now().value + TeleportList::window + 1uLL });

		EXPECT_FALSE(teleports.teleportedSince(camera, before, now()));
	}

	TEST_F(SceneChangeNumbers, TeleportWithoutPlaceOrOwner) {
		auto& camera = cameraOf(_actors[0]);
		HierarchyComponent loose { generate_component_guid(), CachedActorPointer { invalid_actor_guid, nullptr }, &camera };
		static_cast<void>(registry().closeChanges());
		const auto seen = ChangeNumber { now().value - 1uLL };

		loose.teleportTo(scaled(2.F));

		EXPECT_EQ(loose.getLocalTransform(), scaled(2.F));
		EXPECT_EQ(loose.transformChanged(), 0u);
		EXPECT_FALSE(registry().teleports().teleportedSince(loose, seen, now()));

		camera.teleportTo(scaled(2.F));

		EXPECT_TRUE(registry().teleports().teleportedSince(loose, seen, now()));
	}

	TEST_F(SceneChangeNumbers, TeleportEndsAfterWindow) {
		auto& camera = cameraOf(_actors[0]);
		camera.teleportTo(scaled(2.F));
		const auto teleported = now();

		for (u32 step = 0u; step < TeleportList::window; ++step) {
			static_cast<void>(registry().closeChanges());
			registry().teleports().prune(now());
		}

		const auto& teleports = registry().teleports();
		const auto before = ChangeNumber { teleported.value - 1uLL };
		const auto early = ChangeNumber { before.value + TeleportList::window };
		EXPECT_TRUE(teleports.teleportedSince(camera, before, early));

		static_cast<void>(registry().closeChanges());
		registry().teleports().prune(now());

		EXPECT_FALSE(teleports.teleportedSince(camera, before, early));
		EXPECT_TRUE(teleports.teleportedSince(camera, teleported, now()));
	}

	TEST_F(SceneChangeNumbers, TeleportSurvivesCompaction) {
		auto* const actor = _actors[0];
		const auto handle = registry().handleOf(*actor);
		cameraOf(actor).teleportTo(scaled(2.F));

		static_cast<void>(moveAll());

		auto* const moved = registry().resolve(handle);
		ASSERT_NE(moved, actor);
		const auto seen = ChangeNumber { now().value - 1uLL };
		EXPECT_TRUE(registry().teleports().teleportedSince(cameraOf(moved), seen, now()));
	}

	TEST_F(SceneChangeNumbers, TeleportToSameValueIsRecorded) {
		auto* const actor = _actors[0];
		auto& camera = cameraOf(actor);
		static_cast<void>(registry().closeChanges());

		camera.teleportTo(Transform { camera.getLocalTransform() });

		EXPECT_EQ(camera.transformChanged(), static_cast<StoredNumber>(now().value));
		const auto seen = ChangeNumber { now().value - 1uLL };
		EXPECT_TRUE(registry().teleports().teleportedSince(camera, seen, now()));
	}

	TEST_F(SceneChangeNumbers, VisitsOnlyChanged) {
		const auto more = registry().createActors(&Body::actorClass(), 1000uLL - _actors.size(), _domain);
		_actors.insert(_actors.end(), more.begin(), more.end());
		ASSERT_GE(registry().region(_domain, &Body::actorClass())->chunkCount(), 3u);
		Vector<ptr<HierarchyComponent>> pooled {};
		for (u32 index = 0u; index < 200u; ++index) {
			pooled.emplace_back(&*pooledActor(_domain)->addComponent<HierarchyComponent>());
		}
		const auto seen = registry().closeChanges();

		auto& first = cameraOf(_actors.front());
		auto& last = cameraOf(_actors.back());
		auto& single = *pooled[150];
		first.setLocalTransform(scaled(2.F));
		last.setLocalTransform(scaled(2.F));
		single.setLocalTransform(scaled(2.F));

		const auto visits = visit(seen);
		EXPECT_EQ(visits.size(), 3uLL);
		for (const auto* const component : { &first, &last, &single }) {
			EXPECT_EQ(std::ranges::count(visits, Visit { component, true, false }), 1);
		}
	}

	TEST_F(SceneChangeNumbers, VisitsArchetypeParentsFirst) {
		auto& body = static_cast<ptr<Body>>(_actors[0])->get<"body">();
		const auto seen = registry().closeChanges();

		body.setLocalTransform(scaled(2.F));

		Vector<ptr<const HierarchyComponent>> visited {};
		for (const auto& entry : visit(seen)) {
			EXPECT_TRUE(entry.transform);
			const auto* const parent = entry.component->getParentComponent();
			EXPECT_TRUE(parent == nullptr || std::ranges::contains(visited, parent));
			visited.emplace_back(entry.component);
		}
		EXPECT_EQ(visited.size(), _actors[0]->getComponents().size());
	}

	TEST_F(SceneChangeNumbers, SiblingIsNotVisited) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto& child = addChild(actor, root);
		static_cast<void>(addChild(actor, root));
		const auto seen = registry().closeChanges();

		child.setLocalTransform(scaled(2.F));

		const Vector<Visit> expected { { &child, true, false } };
		EXPECT_EQ(visit(seen), expected);
	}

	TEST_F(SceneChangeNumbers, ValueIsNotInherited) {
		auto* const actor = pooledActor(_domain);
		auto& box = *actor->addComponent<BoxShapeGeometryComponent>();
		static_cast<void>(addChild(actor, box));
		const auto seen = registry().closeChanges();

		box.setInstanceMaterial(GraphicsMaterialAssetHandle {});

		const Vector<Visit> expected { { &box, false, true } };
		EXPECT_EQ(visit(seen), expected);
	}

	TEST_F(SceneChangeNumbers, SecondVisitIsEmpty) {
		cameraOf(_actors[0]).setLocalTransform(scaled(2.F));
		const auto closed = registry().closeChanges();

		EXPECT_EQ(visit(ChangeNumber { closed.value - 1uLL }).size(), 1uLL);
		EXPECT_TRUE(visit(closed).empty());
	}

	TEST_F(SceneChangeNumbers, SlowReaderGetsLastValueOnce) {
		auto& camera = cameraOf(_actors[0]);
		const auto seen = registry().closeChanges();
		for (u32 step = 0u; step < 5u; ++step) {
			camera.setLocalTransform(scaled(2.F + static_cast<float>(step)));
			static_cast<void>(registry().closeChanges());
		}

		u32 visits = 0u;
		const auto all = wish<HierarchyComponent>();
		ChangeCursor cursor { all };
		cursor.debugReadUpTo(seen);
		registry().forEachChanged(
			cursor,
			[&visits](ref<HierarchyComponent> component_, ChangeKinds) {
				EXPECT_EQ(component_.getLocalTransform(), scaled(6.F));
				++visits;
			}
		);
		EXPECT_EQ(visits, 1u);
	}

	TEST_F(SceneChangeNumbers, ReaderGetsItsClassAndTheDerivedOnes) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		(void)stubBelow(actor, root);
		const auto base = wish<HierarchyComponent>();
		const auto derived = wish<WishStub>();
		const auto seen = registry().closeChanges();

		// The root is not wanted by the second reader, but its child moves with it.
		root.setLocalTransform(scaled(2.F));
		EXPECT_EQ(visitedBy(base, seen), 2uLL);
		EXPECT_EQ(visitedBy(derived, seen), 1uLL);
	}

	TEST_F(SceneChangeNumbers, ReaderGetsOnlyTheValuesItWants) {
		auto* const actor = pooledActor(_domain);
		auto& stub = *actor->addComponent<WishStub>();
		const auto moves = wish<WishStub>(true, false);
		const auto looks = wish<WishStub>(false, true);

		auto seen = registry().closeChanges();
		stub.look();
		EXPECT_EQ(visitedBy(moves, seen), 0uLL);
		EXPECT_EQ(visitedBy(looks, seen), 1uLL);

		seen = registry().closeChanges();
		stub.setLocalTransform(scaled(2.F));
		EXPECT_EQ(visitedBy(moves, seen), 1uLL);
		EXPECT_EQ(visitedBy(looks, seen), 0uLL);
	}

	TEST_F(SceneChangeNumbers, SharedActorFollowsTheWish) {
		constexpr auto stubs = 20uLL;
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		for (auto index = 0uLL; index < stubs; ++index) {
			(void)addChild(actor, root);
			(void)stubBelow(actor, root);
		}
		const auto derived = wish<WishStub>();

		const auto seen = registry().closeChanges();
		root.setLocalTransform(scaled(2.F));
		EXPECT_EQ(visitedBy(derived, seen), stubs);
	}

	TEST_F(SceneChangeNumbers, WishFollowsComponentsThatComeGoAndMove) {
		auto* const actor = pooledActor(_domain);
		const auto derived = wish<WishStub>();
		auto& stub = *actor->addComponent<WishStub>();

		auto seen = registry().closeChanges();
		stub.look();
		EXPECT_EQ(visitedBy(derived, seen), 1uLL);

		// The next component takes the place the stub leaves.
		actor->destroyComponent(stub);
		auto& plain = *actor->addComponent<HierarchyComponent>();
		seen = registry().closeChanges();
		plain.setLocalTransform(scaled(2.F));
		EXPECT_EQ(visitedBy(derived, seen), 0uLL);

		(void)stubBelow(actor, plain);
		const auto target = registry().acquireDomain();
		auto* const moved = registry().moveActor(actor, target);
		seen = registry().closeChanges();
		moved->getRootComponent()->setLocalTransform(scaled(3.F));
		EXPECT_EQ(visitedBy(derived, seen), 1uLL);

		registry().debugDestroyLive(target);
	}

	TEST_F(SceneChangeNumbers, LateReaderGetsAllItWantsOnce) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<WishStub>();
		(void)stubBelow(actor, root);
		(void)addChild(actor, root);
		static_cast<void>(registry().closeChanges());

		const auto derived = wish<WishStub>();
		ChangeCursor first { derived };
		ChangeCursor second { derived };
		EXPECT_EQ(visit(first).size(), 2uLL);
		EXPECT_TRUE(visit(first).empty());
		EXPECT_EQ(visit(second).size(), 2uLL);

		const auto seen = registry().closeChanges();
		root.look();
		static_cast<void>(registry().closeChanges());
		second.skipTo(registry().changes().now());
		second.skipTo(seen);
		EXPECT_TRUE(visit(second).empty());
		EXPECT_EQ(visit(first).size(), 1uLL);
	}

	TEST_F(SceneChangeNumbers, ReusedReaderKeepsNothing) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		(void)stubBelow(actor, root);
		const auto former = wish<HierarchyComponent>();
		registry().removeChangeReader(former);

		const auto derived = wish<WishStub>();
		ASSERT_EQ(derived, former);
		ChangeCursor cursor { derived };
		EXPECT_EQ(visit(cursor).size(), 1uLL);
	}

	TEST_F(SceneChangeNumbers, DestroyedActorIsSkipped) {
		auto* archetype = _actors[1];
		auto* pooled = pooledActor(_domain);
		auto& pooledRoot = *pooled->addComponent<HierarchyComponent>();
		const auto seen = registry().closeChanges();
		cameraOf(archetype).setLocalTransform(scaled(2.F));
		pooledRoot.setLocalTransform(scaled(2.F));
		ASSERT_EQ(visit(seen).size(), 2uLL);

		_actors.erase(_actors.begin() + 1);
		registry().destroyActor(::hg::move(pooled));
		registry().destroyArchetypeActor(archetype);

		EXPECT_TRUE(visit(seen).empty());

		registry().housekeep([](ref<const RelocationTable>) {});
		const auto next = registry().createActors(&Body::actorClass(), 1uLL, _domain);
		_actors.insert(_actors.end(), next.begin(), next.end());
		auto* const nextPooled = pooledActor(_domain);
		static_cast<void>(nextPooled->addComponent<HierarchyComponent>());

		EXPECT_TRUE(visit(seen).empty());
	}

	TEST_F(SceneChangeNumbers, VisitsEachSharedActorOnce) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		const auto seen = registry().closeChanges();
		root.setLocalTransform(scaled(2.F));
		ASSERT_EQ(visit(seen), (Vector<Visit> { { &root, true, false } }));

		auto& child = addChild(actor, root);
		auto& other = addChild(actor, root);
		const Vector<Visit> expected { { &root, true, false }, { &child, true, false }, { &other, true, false } };
		EXPECT_EQ(visit(seen), expected);

		child.setLocalTransform(scaled(2.F));
		other.setLocalTransform(scaled(2.F));
		EXPECT_EQ(visit(seen), expected);
	}

	TEST_F(SceneChangeNumbers, ComponentFollowsItsNewParent) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto& left = addChild(actor, root);
		auto& right = addChild(actor, root);
		auto& moved = addChild(actor, left);

		// A parent is fixed at construction, so another parent means another component.
		actor->destroyComponent(moved);
		auto& again = addChild(actor, right);
		const auto seen = registry().closeChanges();

		left.setLocalTransform(scaled(2.F));
		EXPECT_EQ(visit(seen), (Vector<Visit> { { &left, true, false } }));

		right.setLocalTransform(scaled(2.F));
		const auto visits = visit(seen);
		EXPECT_EQ(visits.size(), 3uLL);
		EXPECT_EQ(std::ranges::count(visits, Visit { &right, true, false }), 1);
		EXPECT_EQ(std::ranges::count(visits, Visit { &again, true, false }), 1);
	}

	TEST_F(SceneChangeNumbers, RemovedBranchLeavesTheOthersConnected) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto& gone = addChild(actor, root);
		static_cast<void>(addChild(actor, gone));
		auto& kept = addChild(actor, root);
		auto& leaf = addChild(actor, kept);
		const auto before = registry().closeChanges();
		leaf.setLocalTransform(scaled(2.F));

		actor->destroyComponent(gone);
		EXPECT_EQ(visit(before), (Vector<Visit> { { &leaf, true, false } }));

		// Takes the places that became free.
		auto& other = *pooledActor(_domain)->addComponent<HierarchyComponent>();
		const auto seen = registry().closeChanges();
		root.setLocalTransform(scaled(2.F));

		const Vector<Visit> expected { { &root, true, false }, { &kept, true, false }, { &leaf, true, false } };
		EXPECT_EQ(visit(seen), expected);
		EXPECT_FALSE(changedAt(other, seen));
	}

	TEST_F(SceneChangeNumbers, MovedActorKeepsItsChildrenConnected) {
		const auto target = registry().acquireDomain();
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto& child = addChild(actor, root);
		const auto seen = registry().closeChanges();
		root.setLocalTransform(scaled(2.F));

		static_cast<void>(registry().moveActor(actor, target));

		EXPECT_EQ(visit(seen), (Vector<Visit> { { &root, true, false }, { &child, true, false } }));
		registry().debugDestroyLive(target);
	}

	TEST_F(SceneChangeNumbers, VisitSkipsVolatileDomain) {

		const auto seen = registry().closeChanges();
		auto* const pooled = pooledActor(volatileDomain);
		auto& component = *pooled->addComponent<HierarchyComponent>();
		const auto archetypes = registry().createActors(&Body::actorClass(), 1uLL, volatileDomain);

		component.setLocalTransform(scaled(2.F));
		cameraOf(archetypes.front()).setLocalTransform(scaled(2.F));

		EXPECT_EQ(visit(seen), Vector<Visit> {});
	}

	TEST_F(SceneChangeNumbers, VisitCrossesStoredWrap) {
		constexpr auto wrap = 1uLL << 16u;
		registry().debugStartChangesAt(ChangeNumber { wrap - 3uLL });
		auto* const old = pooledActor(_domain);
		auto& oldComponent = *old->addComponent<HierarchyComponent>();
		auto* const before = pooledActor(_domain);
		auto& beforeComponent = *before->addComponent<HierarchyComponent>();
		auto* const after = pooledActor(_domain);
		auto& afterComponent = *after->addComponent<HierarchyComponent>();

		oldComponent.setLocalTransform(scaled(2.F));
		const auto seen = registry().closeChanges();
		beforeComponent.setLocalTransform(scaled(2.F));
		while (now().value < wrap + 1uLL) {
			static_cast<void>(registry().closeChanges());
		}
		afterComponent.setLocalTransform(scaled(2.F));

		const auto visits = visit(seen);

		EXPECT_EQ(visits.size(), 2uLL);
		EXPECT_TRUE(std::ranges::contains(visits, Visit { &beforeComponent, true, false }));
		EXPECT_TRUE(std::ranges::contains(visits, Visit { &afterComponent, true, false }));
	}

	TEST_F(SceneChangeNumbers, OldNumberInALargeActorDoesNotLookNewAfterAWrap) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto* last = &root;
		// The last ones share no page with the root.
		while (actor->getComponents().size() < 2uLL * engine::acs::NumberPage::capacity) {
			last = &addChild(actor, root);
		}
		root.setLocalTransform(scaled(2.F));
		// The low words of both numbers are the same.
		registry().debugStartChangesAt(ChangeNumber { now().value + (1uLL << 32u) });
		const ChangeNumber seen { now().value - 1uLL };

		last->setLocalTransform(scaled(2.F));

		const auto found = visit(seen);
		ASSERT_EQ(found.size(), 1uLL);
		EXPECT_EQ(found.front().component, last);
	}

	TEST_F(SceneChangeNumbers, OldNumberDoesNotHideAChangeAfterAWrap) {
		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();
		auto* last = &root;
		// The last ones share no page with the root.
		while (actor->getComponents().size() < 2uLL * engine::acs::NumberPage::capacity) {
			last = &addChild(actor, root);
		}
		root.setLocalTransform(scaled(2.F));
		// The low words of both numbers are the same.
		registry().debugStartChangesAt(ChangeNumber { now().value + (1uLL << 32u) });
		const ChangeNumber seen { now().value - 1uLL };

		last->setLocalTransform(scaled(2.F));

		EXPECT_EQ(std::ranges::count(visit(seen), last, &Visit::component), 1);
	}

	TEST_F(SceneChangeNumbers, WriteBeforeJoinIsRecorded) {

		auto* const actor = pooledActor(_domain);
		auto& root = *actor->addComponent<HierarchyComponent>();

		root.setLocalTransform(scaled(2.F));
		root.teleportTo(scaled(3.F));

		EXPECT_TRUE(changedAt(root, now()));
	}

#if not defined(NDEBUG)
	TEST_F(SceneChangeNumbers, MoveOfJoinedActorAsserts) {

		auto universe = makeUniverse();
		auto context = hg::test::StubRegisterContext {};
		auto* const actor = pooledActor(_domain);
		static_cast<void>(actor->addComponent<HierarchyComponent>());
		actor->registerComponents(*universe, context);

		const auto other = registry().acquireDomain();

		EXPECT_DEATH(static_cast<void>(registry().moveActor(actor, other)), "");
	}
#endif

	TEST_F(SceneChangeNumbers, VolatileNumbersAreRefreshed) {
		const auto actor = pooledActor(volatileDomain);
		const auto& root = *actor->addComponent<HierarchyComponent>();

		// Nothing visits this domain, so only the number itself can tell.
		for (auto step = 0u; step < 70'000u; ++step) {
			const auto seen = registry().closeChanges();
			ASSERT_FALSE(isNewer(root.transformChanged(), seen, now())) << step;
		}
	}

	TEST_F(SceneChangeNumbers, WhatACallbackWritesIsReportedByTheNextRead) {
		auto& first = cameraOf(_actors[0]);
		auto& later = cameraOf(_actors[1]);
		ChangeCursor cursor { wish<HierarchyComponent>() };
		(void)visit(cursor);

		(void)registry().closeChanges();
		first.setLocalTransform(scaled(2.F));
		(void)registry().closeChanges();
		registry().forEachChanged(
			cursor,
			[&](ref<HierarchyComponent> component_, ChangeKinds) {
				if (&component_ == &first) {
					later.setLocalTransform(scaled(2.F));
				}
			}
		);

		const auto next = visit(cursor);
		EXPECT_NE(std::ranges::find(next, &later, &Visit::component), next.end());
	}

	TEST_F(SceneChangeNumbers, WhatACallbackWritesLosesNoOtherChangeOfItsActor) {
		// Its place is on the page of the actor below and before it, so one search finds both before its callback.
		auto& earlier = *pooledActor(_domain)->addComponent<HierarchyComponent>();
		auto* const actor = pooledActor(_domain);
		// The callback writes a value, which does not spread to the child as a transform would.
		auto& written = *actor->addComponent<WishStub>();
		auto& changed = addChild(actor, written);
		for (u32 index = 0u; index < engine::acs::NumberPage::groupSize; ++index) {
			(void)addChild(actor, written);
		}
		// More components than a group holds: their places are shared, so only the actor tells which were changed.
		ASSERT_GT(actor->getComponents().size(), engine::acs::NumberPage::groupSize);
		ASSERT_EQ(*actor->getComponents().begin(), &written);

		ChangeCursor cursor { wish<HierarchyComponent>() };
		(void)visit(cursor);

		(void)registry().closeChanges();
		earlier.setLocalTransform(scaled(2.F));
		changed.setLocalTransform(scaled(2.F));
		(void)registry().closeChanges();

		Vector<ptr<const HierarchyComponent>> seen {};
		registry().forEachChanged(
			cursor,
			[&](ref<HierarchyComponent> component_, ChangeKinds) {
				if (&component_ == &earlier) {
					EXPECT_TRUE(seen.empty());
					written.look();
				}
				seen.push_back(&component_);
			}
		);
		for (const auto& visit_ : visit(cursor)) {
			seen.push_back(visit_.component);
		}
		EXPECT_NE(std::ranges::find(seen, &earlier), seen.end());
		EXPECT_NE(std::ranges::find(seen, &changed), seen.end());
	}

	TEST_F(SceneChangeNumbers, WhatACallbackWritesBehindAChangedComponentIsNotLost) {
		auto& earlier = *pooledActor(_domain)->addComponent<HierarchyComponent>();
		auto* const actor = pooledActor(_domain);
		auto& changed = *actor->addComponent<WishStub>();
		// Its hit comes after the one of `changed`, and it has a closed change of its own.
		auto& written = stubBelow(actor, changed);
		for (u32 index = 0u; index < engine::acs::NumberPage::groupSize; ++index) {
			(void)addChild(actor, changed);
		}
		ASSERT_GT(actor->getComponents().size(), engine::acs::NumberPage::groupSize);
		ASSERT_EQ(*actor->getComponents().begin(), &changed);

		ChangeCursor cursor { wish<HierarchyComponent>() };
		(void)visit(cursor);

		(void)registry().closeChanges();
		earlier.setLocalTransform(scaled(2.F));
		changed.look();
		written.look();
		(void)registry().closeChanges();

		Vector<ptr<const HierarchyComponent>> first {};
		registry().forEachChanged(
			cursor,
			[&](ref<HierarchyComponent> component_, ChangeKinds) {
				if (&component_ == &earlier) {
					EXPECT_TRUE(first.empty());
					written.look();
				}
				first.push_back(&component_);
			}
		);
		const auto next = visit(cursor);

		EXPECT_EQ(std::ranges::count(first, &earlier), 1);
		EXPECT_EQ(std::ranges::count(first, &changed), 1);
		EXPECT_EQ(std::ranges::count(first, &written), 1);
		EXPECT_NE(std::ranges::find(next, &written, &Visit::component), next.end());
	}
}
