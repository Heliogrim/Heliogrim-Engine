#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Scene;
import Heliogrim;
import std;
#endif

namespace HeliogrimApi::test_engine {
	using namespace ::hg;

	class RecordingContext final :
		public IComponentRegisterContext {
	public:
		std::unordered_set<ptr<HierarchyComponent>> live {};
		size_t adds = 0uLL;
		size_t removes = 0uLL;
		std::function<void(ptr<HierarchyComponent>)> onRemove {};

		void add(const ptr<HierarchyComponent> component_) override {
			++adds;
			live.insert(component_);
		}

		void add(ref<const ComponentHierarchy>) override {}

		void remove(const ptr<HierarchyComponent> component_) override {
			++removes;
			live.erase(component_);
			if (onRemove) {
				onRemove(component_);
			}
		}

		void remove(ref<const ComponentHierarchy>) override {}
	};

	class MockScene final :
		public engine::scene::SceneBase {
	public:
		RecordingContext context {};

		void prepare() override {}

		void cleanup() override {}

		void broadcast(engine::scene::SceneBroadcastFlags) override {}

		void update(engine::scene::SceneUpdateFlags) override {}

		void postprocess(engine::scene::ScenePostProcessFlags) override {}

		bool add(const ptr<SceneComponent>) override {
			return false;
		}

		bool remove(const ptr<const SceneComponent>) override {
			return false;
		}

		[[nodiscard]] nmpt<IComponentRegisterContext> registerContext() noexcept override {
			return &context;
		}

		[[nodiscard]] bool hasSceneSystem(const ptr<const MetaClass>) const noexcept override {
			return false;
		}

		[[nodiscard]] nmpt<engine::scene::SceneSystemBase> getSceneSystem(size_t) const noexcept override {
			return nullptr;
		}

		[[nodiscard]] nmpt<engine::scene::SceneSystemBase> getSceneSystem(const ptr<const MetaClass>) const noexcept override {
			return nullptr;
		}
	};
}
