#include "GpuTest.hpp"

import Engine.Common;
import Engine.Graphics.Core;

using namespace hg::test::gpu;
using namespace hg;

bool hg::test::gpu::validationLayerAvailable() {
	return std::ranges::contains(
		vk::enumerateInstanceLayerProperties(),
		StringView { "VK_LAYER_KHRONOS_validation" },
		[](const auto& layer_) { return StringView { layer_.layerName.data() }; }
	);
}

void hg::test::gpu::expectNoMessages(ref<const Vector<String>> messages_) {
	String listing {};
	for (const auto& message : messages_) {
		listing.append(message).append("\n");
	}

	EXPECT_TRUE(messages_.empty()) << listing;
}

void GpuTest::SetUp() {

	if (not validated()) {
		_engine = make_uptr<HeadlessEngine>();
		try {
			_engine->preInit();
			_engine->init();
			_engine->postInit();
		} catch (const std::exception& e_) {
			FAIL() << e_.what();
		}

		return;
	}

	if (not validationLayerAvailable()) {
		GTEST_SKIP() << "validation layer not installed";
	}

	// Static storage: the instance create info points at it
	static constexpr auto enables = std::array {
		vk::ValidationFeatureEnableEXT::eSynchronizationValidation
	};
	// Without the heuristic syncval ignores shader (compute) accesses entirely
	static const VkBool32 trueValue = VK_TRUE;
	static const VkLayerSettingEXT setting {
		"VK_LAYER_KHRONOS_validation", "syncval_shader_accesses_heuristic", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1uL, &trueValue
	};
	static const VkLayerSettingsCreateInfoEXT settings { VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT, nullptr, 1uL, &setting };
	static const vk::ValidationFeaturesEXT features { enables, {}, &settings };

	_engine = make_uptr<HeadlessEngine>();
	_engine->instanceNext = &features;
	_engine->onInstance = [this](const vk::Instance instance_) { _validation = make_uptr<ValidationCapture>(instance_); };
	_engine->beforeInstance = [this] {
		if (_validation) {
			_validation->release();
		}
	};

	try {
		_engine->preInit();
		_engine->init();
		_engine->postInit();
	} catch (const std::exception& e_) {
		FAIL() << e_.what();
	}
}

void GpuTest::TearDown() {

	teardownDevice();

	if (not _validation) {
		return;
	}

	expectNoMessages(_validation->messages());
	_validation.reset();
}

sptr<engine::graphics::Device> GpuTest::device() const {
	return _engine ? engine::Graphics::get()->getCurrentDevice() : nullptr;
}

ref<ValidationCapture> GpuTest::validation() {
	assert(_validation != nullptr && "validated() opted out of the capture");
	return *_validation;
}

void GpuTest::teardownDevice() {

	if (not _engine) {
		return;
	}

	_engine->shutdown();
	_engine->exit();
	_engine.reset();
}
