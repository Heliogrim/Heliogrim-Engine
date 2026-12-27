#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace hg::engine::serialization;
using namespace hg::engine::resource;
using namespace hg;

static_assert(std::is_same_v<decltype(std::declval<ref<HierarchyComponent>>().getLocalTransform()), ref<const Transform>>);

namespace HeliogrimApi {
	namespace {
		[[nodiscard]] HierarchyComponent make(ptr<HierarchyComponent> parent_ = nullptr, ptr<Actor> owner_ = nullptr) {
			return HierarchyComponent {
				generate_component_guid(),
				CachedActorPointer { .guid = invalid_actor_guid, .cached = owner_ },
				::hg::move(parent_)
			};
		}

		void edit(ref<HierarchyComponent> target_, auto&& change_);

		void hydrateFrom(ref<BufferArchive> archive_, ref<HierarchyComponent> target_);
	}

	TEST(HierarchyComponentTest, RootIsItself) {
		auto root = make();

		EXPECT_EQ(root.getParentComponent(), nullptr);
		EXPECT_EQ(root.getRootComponent(), &root);
	}

	TEST(HierarchyComponentTest, RootResolvesThroughParentChain) {
		auto root = make();
		auto mid = make(&root);
		auto leaf = make(&mid);

		EXPECT_EQ(leaf.getParentComponent(), &mid);
		EXPECT_EQ(leaf.getRootComponent(), &root);
		EXPECT_EQ(mid.getRootComponent(), &root);
	}

	TEST(HierarchyComponentTest, RootActorIsOwnerOfRoot) {
		auto* const owner = reinterpret_cast<ptr<Actor>>(static_cast<std::uintptr_t>(0x1000));
		auto root = make(nullptr, owner);
		auto child = make(&root, nullptr);

		EXPECT_EQ(root.getOwner(), owner);
		EXPECT_EQ(child.getRootActor(), owner);
	}

	TEST(HierarchyComponentTest, RootUniverseLocationIsLocalLocation) {
		auto root = make();
		edit(root, [](ref<Transform> local_) { local_.setLocation(math::Location { 1.F, 2.F, 3.F }); });

		EXPECT_EQ(root.getUniverseLocation(), (math::Location { 1.F, 2.F, 3.F }));
	}

	TEST(HierarchyComponentTest, ChildUniverseLocationAddsParentTranslation) {
		auto root = make();
		edit(root, [](ref<Transform> local_) { local_.setLocation(math::Location { 10.F, 0.F, 0.F }); });

		auto child = make(&root);
		edit(child, [](ref<Transform> local_) { local_.setLocation(math::Location { 0.F, 5.F, 0.F }); });

		const auto loc = child.getUniverseLocation().into();

		EXPECT_NEAR(loc.x, 10.F, 1e-4F);
		EXPECT_NEAR(loc.y, 5.F, 1e-4F);
		EXPECT_NEAR(loc.z, 0.F, 1e-4F);
	}

	TEST(HierarchyComponentTest, RootRelativeSetterStoresLocation) {
		auto root = make();

		root.setRelativeLocationAndRotator(math::Location { 4.F, 5.F, 6.F }, math::Rotator {});

		EXPECT_EQ(root.getLocalTransform().location(), (math::Location { 4.F, 5.F, 6.F }));
	}

	/* The setter takes a pose in universe space; the stored local transform is relative to the parent. */

	TEST(HierarchyComponentTest, ChildSetterSubtractsUnrotatedParentTranslation) {
		auto root = make();
		edit(root, [](ref<Transform> local_) { local_.setLocation(math::Location { 10.F, 0.F, 0.F }); });

		auto child = make(&root);

		// Universe (12, 3, 4) seen from a parent at (10, 0, 0) without rotation is (2, 3, 4).
		child.setRelativeLocationAndRotator(math::Location { 12.F, 3.F, 4.F }, math::Rotator {});

		const auto local = child.getLocalTransform().location().into();
		EXPECT_NEAR(local.x, 2.F, 1e-4F);
		EXPECT_NEAR(local.y, 3.F, 1e-4F);
		EXPECT_NEAR(local.z, 4.F, 1e-4F);
	}

	TEST(HierarchyComponentTest, ChildSetterRoundTripsThroughRotatedParent) {
		auto root = make();
		edit(root, [](ref<Transform> local_) {
			local_.setLocationAndRotator(math::Location { 10.F, 0.F, 0.F }, math::Rotator { 0.F, 0.5F, 0.F });
		});

		auto child = make(&root);

		// Whatever the parent's rotation does to the local values, the universe pose must be the requested one.
		child.setRelativeLocationAndRotator(math::Location { 10.F, 0.F, 5.F }, math::Rotator {});

		const auto universe = child.getUniverseLocation().into();
		EXPECT_NEAR(universe.x, 10.F, 1e-3F);
		EXPECT_NEAR(universe.y, 0.F, 1e-3F);
		EXPECT_NEAR(universe.z, 5.F, 1e-3F);
	}

	TEST(HierarchyComponentTest, ChildSetterDerivesLocalRotatorFromParentUniverseRotator) {
		auto root = make();
		edit(root, [](ref<Transform> local_) { local_.setRotator(math::Rotator { 0.F, 0.5F, 0.F }); });

		auto child = make(&root);

		// Parent yaw 0.5 rad, requested universe yaw 0.8 rad => child yaw relative to parent is 0.3 rad.
		child.setRelativeLocationAndRotator(math::Location {}, math::Rotator { 0.F, 0.8F, 0.F });

		EXPECT_NEAR(child.getLocalTransform().rotator().yaw(), 0.3F, 1e-3F);
		EXPECT_NEAR(child.getUniverseRotator().yaw(), 0.8F, 1e-3F);
	}

	TEST(HierarchyComponentTest, UniverseRotatorAccumulatesAlongParentChain) {
		auto grand = make();
		edit(grand, [](ref<Transform> local_) { local_.setRotator(math::Rotator { 0.F, 0.2F, 0.F }); });

		auto parent = make(&grand);
		edit(parent, [](ref<Transform> local_) { local_.setRotator(math::Rotator { 0.F, 0.3F, 0.F }); });

		auto child = make(&parent);
		edit(child, [](ref<Transform> local_) { local_.setRotator(math::Rotator { 0.F, 0.1F, 0.F }); });

		// Yaw adds up along the chain: 0.2 + 0.3 + 0.1 = 0.6 rad.
		EXPECT_NEAR(child.getUniverseRotator().yaw(), 0.6F, 1e-3F);
	}

	/* Universe transform: the whole chain is folded in one walk; nested manual rotations act as the reference. */

	TEST(HierarchyComponentTest, UniverseLocationUnderRotatedAndScaledParent) {
		auto root = make();
		const auto rootRotator = math::Rotator { 0.3F, 0.7F, -0.2F };
		edit(root, [&](ref<Transform> local_) {
			local_.setLocationAndRotator(math::Location { 10.F, 0.F, 0.F }, math::Rotator { rootRotator });
			local_.setScale(math::Vector3f32 { 2.F, 1.F, 0.5F });
		});

		auto child = make(&root);
		edit(child, [](ref<Transform> local_) { local_.setLocation(math::Location { 1.F, 2.F, 3.F }); });

		// The child offset (1, 2, 3) is scaled by the parent first: (2, 2, 1.5); then rotated, then moved to (10, 0, 0).
		const auto scaled = math::fvec3 { 2.F, 2.F, 1.5F };
		const auto expected = rootRotator.rotated(scaled) + math::fvec3 { 10.F, 0.F, 0.F };

		const auto loc = child.getUniverseLocation().into();
		EXPECT_NEAR(loc.x, expected.x, 1e-3F);
		EXPECT_NEAR(loc.y, expected.y, 1e-3F);
		EXPECT_NEAR(loc.z, expected.z, 1e-3F);
	}

	TEST(HierarchyComponentTest, UniverseTransformMatchesNestedRotationsOverThreeLevels) {
		const auto r1 = math::Rotator { 0.3F, 0.4F, 0.2F };
		const auto r2 = math::Rotator { -0.2F, 0.5F, 0.1F };
		const auto r3 = math::Rotator { 0.1F, -0.3F, 0.6F };

		auto grand = make();
		edit(grand, [&](ref<Transform> local_) { local_.setLocationAndRotator(math::Location { 1.F, 0.F, 0.F }, math::Rotator { r1 }); });

		auto parent = make(&grand);
		edit(parent, [&](ref<Transform> local_) { local_.setLocationAndRotator(math::Location { 0.F, 2.F, 0.F }, math::Rotator { r2 }); });

		auto child = make(&parent);
		edit(child, [&](ref<Transform> local_) { local_.setLocationAndRotator(math::Location { 0.F, 0.F, 3.F }, math::Rotator { r3 }); });

		// Location: every level rotates everything below it, i.e. t1 + R1 * (t2 + R2 * t3).
		const auto expectedLoc = math::fvec3 { 1.F, 0.F, 0.F } +
			r1.rotated(math::fvec3 { 0.F, 2.F, 0.F } + r2.rotated(math::fvec3 { 0.F, 0.F, 3.F }));
		// Direction: R1 * R2 * R3 applied to (1, 2, 3).
		const auto expectedDir = r1.rotated(r2.rotated(r3.rotated(math::fvec3 { 1.F, 2.F, 3.F })));

		const auto universe = child.getUniverseTransform();
		const auto loc = universe.location.into();
		EXPECT_NEAR(loc.x, expectedLoc.x, 1e-3F);
		EXPECT_NEAR(loc.y, expectedLoc.y, 1e-3F);
		EXPECT_NEAR(loc.z, expectedLoc.z, 1e-3F);

		const auto dir = universe.matrix * math::fvec4 { 1.F, 2.F, 3.F, 0.F };
		EXPECT_NEAR(dir.x, expectedDir.x, 1e-3F);
		EXPECT_NEAR(dir.y, expectedDir.y, 1e-3F);
		EXPECT_NEAR(dir.z, expectedDir.z, 1e-3F);

		const auto origin = universe.matrix * math::fvec4 { 0.F, 0.F, 0.F, 1.F };
		EXPECT_NEAR(origin.x, expectedLoc.x, 1e-3F);
		EXPECT_NEAR(origin.y, expectedLoc.y, 1e-3F);
		EXPECT_NEAR(origin.z, expectedLoc.z, 1e-3F);

		// The individual getters are views onto the same walk.
		EXPECT_EQ(child.getUniverseLocation(), universe.location);
	}

	TEST(HierarchyComponentTest, UniverseRotatorAccumulatesOverDeepChainBeyondInlineCapacity) {
		// 12 levels exceed the inline chain buffer (8), each adding 0.05 rad of yaw => 0.6 rad.
		auto chain = std::vector<HierarchyComponent> {};
		chain.reserve(12);
		for (auto i = 0; i < 12; ++i) {
			chain.push_back(make(i == 0 ? nullptr : &chain.back()));
			edit(chain.back(), [](ref<Transform> local_) { local_.setRotator(math::Rotator { 0.F, 0.05F, 0.F }); });
		}

		EXPECT_NEAR(chain.back().getUniverseRotator().yaw(), 0.6F, 1e-3F);
	}

	TEST(HierarchyComponentTest, UniverseTransformKeepsScaleOutOfTheRotationOverFiveLevels) {
		// Every level yaws by 0.1 rad and stretches x by 2; the stretch has to bend the matrix but never the rotator.
		auto chain = std::vector<HierarchyComponent> {};
		chain.reserve(5);
		for (auto i = 0; i < 5; ++i) {
			chain.push_back(make(i == 0 ? nullptr : &chain.back()));
			edit(chain.back(), [](ref<Transform> local_) {
				local_.setRotator(math::Rotator { 0.F, 0.1F, 0.F });
				local_.setScale(math::Vector3f32 { 2.F, 1.F, 1.F });
			});
		}

		const auto universe = chain.back().getUniverseTransform();

		// Rotation: 5 * 0.1 = 0.5 rad of yaw, independent of the scale.
		EXPECT_NEAR(universe.rotator.pitch(), 0.F, 1e-3F);
		EXPECT_NEAR(universe.rotator.yaw(), 0.5F, 1e-3F);
		EXPECT_NEAR(universe.rotator.roll(), 0.F, 1e-3F);

		// Yaw turns around the y axis and the stretch only acts on x, so the y axis passes through all levels unchanged.
		const auto up = universe.matrix * math::fvec4 { 0.F, 1.F, 0.F, 0.F };
		EXPECT_NEAR(up.x, 0.F, 1e-3F);
		EXPECT_NEAR(up.y, 1.F, 1e-3F);
		EXPECT_NEAR(up.z, 0.F, 1e-3F);
	}

	TEST(HierarchyComponentTest, ChildSetterRoundTripsCombinedPoseThroughScaledRotatedParent) {
		auto root = make();
		edit(root, [](ref<Transform> local_) {
			local_.setLocationAndRotator(math::Location { 4.F, -2.F, 1.F }, math::Rotator { 0.2F, 0.4F, -0.3F });
			local_.setScale(math::Vector3f32 { 2.F, 1.F, 0.5F });
		});

		auto child = make(&root);

		child.setRelativeLocationAndRotator(math::Location { 7.F, 3.F, -5.F }, math::Rotator { 0.1F, -0.5F, 0.6F });

		const auto universe = child.getUniverseTransform();
		const auto loc = universe.location.into();
		EXPECT_NEAR(loc.x, 7.F, 1e-3F);
		EXPECT_NEAR(loc.y, 3.F, 1e-3F);
		EXPECT_NEAR(loc.z, -5.F, 1e-3F);

		EXPECT_NEAR(universe.rotator.pitch(), 0.1F, 1e-3F);
		EXPECT_NEAR(universe.rotator.yaw(), -0.5F, 1e-3F);
		EXPECT_NEAR(universe.rotator.roll(), 0.6F, 1e-3F);
	}

	TEST(HierarchyComponentTest, SetLocalTransformStoresWholeValue) {
		auto root = make();

		root.setLocalTransform(
			Transform { math::Location { 1.F, 2.F, 3.F }, math::Rotator { 0.F, 0.5F, 0.F }, math::Vector3f32 { 2.F, 1.F, 0.5F } }
		);

		const auto& local = root.getLocalTransform();
		EXPECT_EQ(local.location(), (math::Location { 1.F, 2.F, 3.F }));
		EXPECT_NEAR(local.rotator().yaw(), 0.5F, 1e-6F);
		EXPECT_EQ(local.scale(), (math::Vector3f32 { 2.F, 1.F, 0.5F }));
	}

	TEST(HierarchyComponentTest, SetLocalTransformsGivesEachComponentItsValue) {
		auto a = make();
		auto b = make();

		const auto components = std::array<ptr<HierarchyComponent>, 2> { &a, &b };

		const auto next = std::array {
			Transform { math::Location { 1.F, 0.F, 0.F }, math::Rotator {}, math::Vector3f32 { 1.F } },
			Transform { math::Location { 0.F, 2.F, 0.F }, math::Rotator {}, math::Vector3f32 { 1.F } }
		};

		HierarchyComponent::setLocalTransforms(components, next);

		EXPECT_EQ(a.getLocalTransform().location(), (math::Location { 1.F, 0.F, 0.F }));
		EXPECT_EQ(b.getLocalTransform().location(), (math::Location { 0.F, 2.F, 0.F }));
	}

	TEST(HierarchyComponentTest, HydrateKeepsTransform) {
		auto source = make();
		source.setLocalTransform(
			Transform { math::Location { 1.F, 2.F, 3.F }, math::Rotator { 0.1F, 0.5F, -0.2F }, math::Vector3f32 { 2.F, 1.F, 0.5F } }
		);

		auto archive = BufferArchive {};

		{
			auto structured = StructuredArchive { archive };
			access::Structure<HierarchyComponent>::serialize(source, structured.insertRootSlot().intoStruct());
		}

		auto target = make();

		hydrateFrom(archive, target);

		const auto& local = target.getLocalTransform();
		EXPECT_EQ(local.location(), (math::Location { 1.F, 2.F, 3.F }));
		EXPECT_NEAR(local.rotator().pitch(), 0.1F, 1e-6F);
		EXPECT_NEAR(local.rotator().yaw(), 0.5F, 1e-6F);
		EXPECT_NEAR(local.rotator().roll(), -0.2F, 1e-6F);
		EXPECT_EQ(local.scale(), (math::Vector3f32 { 2.F, 1.F, 0.5F }));
	}

	TEST(HierarchyComponentTest, HydrateWithoutTransformKeepsCurrent) {
		auto archive = BufferArchive {};

		{
			const auto source = make();

			auto structured = StructuredArchive { archive };
			auto record = structured.insertRootSlot().intoStruct();
			access::Structure<math::Bounding>::serialize(math::Bounding {}, record.insertStructSlot("boundaries"));
			access::Structure<LogicComponent>::serialize(source, ::hg::move(record));
		}

		auto target = make();
		target.setLocalTransform(
			Transform { math::Location { 4.F, 5.F, 6.F }, math::Rotator { 0.1F, 0.5F, -0.2F }, math::Vector3f32 { 3.F, 2.F, 1.F } }
		);

		hydrateFrom(archive, target);

		const auto& local = target.getLocalTransform();
		EXPECT_EQ(local.location(), (math::Location { 4.F, 5.F, 6.F }));
		EXPECT_NEAR(local.rotator().pitch(), 0.1F, 1e-6F);
		EXPECT_NEAR(local.rotator().yaw(), 0.5F, 1e-6F);
		EXPECT_NEAR(local.rotator().roll(), -0.2F, 1e-6F);
		EXPECT_EQ(local.scale(), (math::Vector3f32 { 3.F, 2.F, 1.F }));
	}

	TEST(HierarchyComponentDeathTest, SetLocalTransformsRejectsSpansOfDifferentSize) {
		auto a = make();

		const auto components = std::array<ptr<HierarchyComponent>, 1> { &a };

		const auto next = std::array { Transform {}, Transform {} };

		EXPECT_DEATH(HierarchyComponent::setLocalTransforms(components, next), "");
	}

	/**/

	namespace {
		void edit(ref<HierarchyComponent> target_, auto&& change_) {
			auto next = target_.getLocalTransform();
			change_(next);
			target_.setLocalTransform(next);
		}

		void hydrateFrom(ref<BufferArchive> archive_, ref<HierarchyComponent> target_) {
			archive_.seek(0);
			auto ctx = LoadContext { static_cast<u64>(archive_.totalSize()) };
			const auto root = RootScopedSlot { archive_, ScopedSlotStateFlag::eClean, &ctx };

			access::Structure<HierarchyComponent>::hydrate(root.asStruct(), target_);
		}
	}
}
