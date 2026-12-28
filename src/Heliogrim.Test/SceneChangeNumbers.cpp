#include "pch.h"

/**/

#include "RelocationFixture.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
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

		class SceneChangeNumbers :
			public Relocation {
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

			[[nodiscard]] static ref<HierarchyComponent> cameraOf(const ptr<Actor> actor_) {
				return static_cast<ptr<Body>>(actor_)->get<"camera">();
			}

			[[nodiscard]] ChangeNumber now() const noexcept {
				return registry().changes().now();
			}

			[[nodiscard]] static bool changedAt(ref<const HierarchyComponent> component_, const ChangeNumber number_) {
				return component_.transformChanged() == static_cast<u32>(number_.value);
			}

		protected:
			[[nodiscard]] static Transform scaled(const float factor_) {
				return Transform({}, {}, math::vec3 { factor_ });
			}
		};
	}

	TEST_F(SceneChangeNumbers, SetRecordsComponent) {
		auto* const actor = _actors[0];
		auto& camera = cameraOf(actor);
		static_cast<void>(registry().changes().advance());

		camera.setLocalTransform(scaled(2.F));

		EXPECT_EQ(camera.transformChanged(), static_cast<u32>(now().value));
	}

	TEST_F(SceneChangeNumbers, EqualValueRecordsNothing) {
		auto* const actor = _actors[0];
		auto& camera = cameraOf(actor);
		camera.setLocalTransform(scaled(2.F));
		const auto set = now();
		static_cast<void>(registry().changes().advance());

		camera.setLocalTransform(scaled(2.F));

		EXPECT_EQ(camera.transformChanged(), static_cast<u32>(set.value));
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
		static_cast<void>(registry().changes().advance());

		HierarchyComponent::setLocalTransforms(components, values);

		for (const auto* const component : { &first, &last, &pooledRoot }) {
			EXPECT_EQ(component->transformChanged(), static_cast<u32>(now().value));
		}
		EXPECT_EQ(equal.transformChanged(), unchangedAt(ChangeNumber { 1uLL }));

		const auto written = now();
		static_cast<void>(registry().changes().advance());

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
		static_cast<void>(registry().changes().advance());

		HierarchyComponent::setLocalTransforms(components, values);

		for (auto* const actor : { early, late, earlyAgain }) {
			EXPECT_EQ(cameraOf(actor).transformChanged(), static_cast<u32>(now().value));
		}
		EXPECT_EQ(loose.getLocalTransform(), values.front());
	}

	TEST_F(SceneChangeNumbers, AddedComponentStartsUnchanged) {
		EXPECT_EQ(cameraOf(_actors[0]).transformChanged(), unchangedAt(ChangeNumber { 1uLL }));
		EXPECT_EQ(cameraOf(_actors[0]).renderChanged(), unchangedAt(ChangeNumber { 1uLL }));
		static_cast<void>(registry().changes().advance());
		auto* const pooled = pooledActor(_domain);

		auto& root = *pooled->addComponent<HierarchyComponent>();
		const auto& child = addChild(pooled, root);

		const auto seen = ChangeNumber { now().value - 1uLL };
		for (const auto* const component : { static_cast<ptr<const HierarchyComponent>>(&root), &child }) {
			EXPECT_EQ(component->transformChanged(), unchangedAt(now()));
			EXPECT_EQ(component->renderChanged(), unchangedAt(now()));
			EXPECT_FALSE(isNewer(component->transformChanged(), seen, now()));
		}
	}

	TEST_F(SceneChangeNumbers, RenderSetterLeavesTransformNumber) {
		auto* const actor = pooledActor(_domain);
		auto& box = *actor->addComponent<BoxShapeGeometryComponent>();
		const auto moved = box.transformChanged();
		const GraphicsMaterialAssetHandle material {};
		static_cast<void>(registry().changes().advance());

		box.setInstanceMaterial(material);

		EXPECT_EQ(box.renderChanged(), static_cast<u32>(now().value));
		EXPECT_EQ(box.transformChanged(), moved);
		const auto set = now();
		static_cast<void>(registry().changes().advance());

		box.setInstanceMaterial(material);

		EXPECT_EQ(box.renderChanged(), static_cast<u32>(set.value));
	}

	TEST_F(SceneChangeNumbers, EveryRenderSetterRecordsOnlyRenderState) {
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

		const auto records = [this](const ptr<const char> setter_, auto& component_, auto&& set_) {
			SCOPED_TRACE(setter_);
			const auto moved = component_.transformChanged();
			static_cast<void>(registry().changes().advance());

			set_(component_);

			EXPECT_EQ(component_.renderChanged(), static_cast<u32>(now().value));
			EXPECT_EQ(component_.transformChanged(), moved);

			// The same value again, or unsetting what is not set.
			const auto recorded = component_.renderChanged();
			static_cast<void>(registry().changes().advance());
			set_(component_);
			EXPECT_EQ(component_.renderChanged(), recorded);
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
		static_cast<void>(registry().changes().advance());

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
		static_cast<void>(registry().changes().advance());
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
			static_cast<void>(registry().changes().advance());
			registry().teleports().prune(now());
		}

		const auto& teleports = registry().teleports();
		const auto before = ChangeNumber { teleported.value - 1uLL };
		const auto early = ChangeNumber { before.value + TeleportList::window };
		EXPECT_TRUE(teleports.teleportedSince(camera, before, early));

		static_cast<void>(registry().changes().advance());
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
		static_cast<void>(registry().changes().advance());

		camera.teleportTo(Transform { camera.getLocalTransform() });

		EXPECT_EQ(camera.transformChanged(), static_cast<u32>(now().value));
		const auto seen = ChangeNumber { now().value - 1uLL };
		EXPECT_TRUE(registry().teleports().teleportedSince(camera, seen, now()));
	}
}
