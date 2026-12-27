#pragma once

#include <Engine.ACS/Archetype/ArchetypeLayout.inl.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Resource.Archive;
import Engine.Scene;
import Engine.Serialization;
import Engine.Serialization.Structures;
import std;
#endif

namespace hg::test {
	/* The whole file, or None when it cannot be opened. */
	[[nodiscard]] inline Opt<Vector<std::byte>> readFile(ref<const std::filesystem::path> path_) {
		std::ifstream in { path_, std::ios::binary };
		if (not in) {
			return None;
		}

		const std::string raw { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };
		Vector<std::byte> out(raw.size());
		std::memcpy(out.data(), raw.data(), raw.size());
		return Some(::hg::move(out));
	}

	class StubRegisterContext final :
		public IComponentRegisterContext {
	public:
		void add(ptr<HierarchyComponent>) override {}

		void add(ref<const ComponentHierarchy>) override {}

		void remove(ptr<HierarchyComponent>) override {}

		void remove(ref<const ComponentHierarchy>) override {}
	};

	class StubScene final :
		public engine::scene::SceneBase {
	private:
		StubRegisterContext _ctx;

	public:
		void prepare() override {}

		void cleanup() override {}

		void broadcast(engine::scene::SceneBroadcastFlags) override {}

		void update(engine::scene::SceneUpdateFlags) override {}

		void postprocess(engine::scene::ScenePostProcessFlags) override {}

		bool add(const ptr<SceneComponent>) override { return false; }

		bool remove(const ptr<const SceneComponent>) override { return false; }

		nmpt<IComponentRegisterContext> registerContext() noexcept override { return &_ctx; }

		bool hasSceneSystem(const ptr<const MetaClass>) const noexcept override { return false; }

		nmpt<engine::scene::SceneSystemBase> getSceneSystem(size_t) const noexcept override { return nullptr; }

		nmpt<engine::scene::SceneSystemBase> getSceneSystem(const ptr<const MetaClass>) const noexcept override {
			return nullptr;
		}
	};

	template <typename Type_>
	[[nodiscard]] uptr<Type_> make() {
		return make_uptr<Type_>(ComponentGuid {}, CachedActorPointer {}, nullptr);
	}

	template <typename Type_>
	void structuredRoundTrip(ref<const Type_> source_, ref<Type_> target_) {
		using namespace hg::engine::resource;
		using namespace hg::engine::serialization;

		auto archive = BufferArchive {};

		{
			auto structured = StructuredArchive { archive };
			access::Structure<Type_>::serialize(source_, structured.insertRootSlot().intoStruct());
		}

		archive.seek(0);
		auto structured = StructuredArchive { archive };

		access::Structure<Type_>::hydrate(structured.getRootSlot().asStruct(), target_);
	}

	template <typename Type_>
	void layoutRoundTrip(ref<const Type_> source_, ref<Type_> target_) {
		using namespace hg::engine::resource;
		using namespace hg::engine::serialization;

		auto bytes = Vector<std::byte> {};
		::hg::engine::acs::dump_payload(source_, bytes);

		ASSERT_EQ(bytes.size(), ::hg::engine::acs::payload_size<Type_>());
		ASSERT_EQ(::hg::engine::acs::check_payload<Type_>(bytes, 0uLL), ~0uLL);

		::hg::engine::acs::commit_payload(bytes, 0uLL, target_);

		auto ctx = LoadContext { bytes.size() };
		::hg::engine::acs::resolve_payload(bytes, 0uLL, target_, ctx);
	}
}
