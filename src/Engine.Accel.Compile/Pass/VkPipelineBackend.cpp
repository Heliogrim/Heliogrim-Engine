#include "VkPipelineBackend.hpp"

#include <Engine.Graphics/vkinc.hpp>

#include "VkPassBuilder.hpp"
#include "VkPipelineCompiler.hpp"
#include "../VkEffectCompiler.hpp"
#include "../Cache/CacheFile.hpp"
#include "../Profile/EffectProfile.hpp"
#include "../Spec/FixedStateVk.hpp"
#include "../Spec/GraphicsPassSpecification.hpp"
#include "../Spec/SimpleEffectSpecification.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Logging;
import std;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	constexpr std::array<char, 4uz> driverMagic { 'H', 'G', 'D', '1' };

	[[nodiscard]] smr<const EffectProfile> makeProfile();
	[[nodiscard]] smr<SimpleEffectSpecification> makeSpec(ref<const BackendRequest> request_);

	/* deduced return type: defined here, ahead of its uses */
	[[nodiscard]] auto currentDevice() {
		return engine::Graphics::get()->getCurrentDevice();
	}

	[[nodiscard]] vk::PhysicalDeviceProperties deviceProps();
	[[nodiscard]] u64 payloadHash(const std::span<const u8> payload_) noexcept;
	[[nodiscard]] std::span<const u8> acceptedPayload(const std::span<const u8> blob_);
}

VkPipelineBackend::VkPipelineBackend() :
	VkPipelineBackend(std::span<const u8> {}) {}

VkPipelineBackend::VkPipelineBackend(const std::span<const u8> driverBlob_) :
	_seed(driverBlob_.begin(), driverBlob_.end()) {}

VkPipelineBackend::~VkPipelineBackend() {
	release();
}

// shortcut: seed() and release() are not synchronised with a running compile reading _cache and driverBlob() throws without a device, guard _cache with a lock when release can overlap compiles
void VkPipelineBackend::seed(mref<Vector<u8>> blob_) {
	// the lazy init consumes the seed; a seed after that cannot reach the driver cache
	if (_initialised.load(std::memory_order::acquire)) {
		Logger::warn("Pipeline cache seed arrived after initialisation; dropping it.");
		return;
	}

	_seed = std::move(blob_);
}

void VkPipelineBackend::release() {
	if (_vkCompiler != nullptr) {
		_vkCompiler->setPipelineCache(nullptr);
	}

	if (_cache != nullptr) {
		vk::Device { reinterpret_cast<VkDevice>(_device) }.destroyPipelineCache(vk::PipelineCache { _cache });
		_cache = nullptr;
	}
}

smr<const AccelerationPipeline> VkPipelineBackend::create(ref<const BackendRequest> request_) {
	ensureInit();

	auto spec = makeSpec(request_);
	if (spec == nullptr) {
		return nullptr;
	}

	auto result = _compiler->compile(
		{
			.effect = request_.effect,
			.profile = makeProfile(),
			.spec = std::move(spec),
			.tier = request_.tier,
			.material = request_.material
		},
		request_.hit,
		request_.capture,
		request_.feedback
	);

	return std::move(result.pipeline);
}

Opt<lang::ir::PipelineKey> VkPipelineBackend::shaderKeyOf(ref<const BackendRequest> request_) {
	const auto profile = makeProfile();
	const smr<const EffectSpecification> spec = makeSpec(request_);
	if (spec == nullptr) {
		return None;
	}

	auto pass = VkPassBuilder {}.build(smr<const AccelerationEffect> { request_.effect }, spec, profile);
	if (pass == nullptr) {
		return None;
	}

	auto key = _composer.keyOf(
		profile,
		spec,
		pass,
		request_.tier,
		request_.material.has_value() ? request_.material->set.get() : nullptr
	);
	if (not key.has_value()) {
		return None;
	}

	return SomeVal<lang::ir::PipelineKey>(std::move(key).value());
}

Vector<u8> VkPipelineBackend::driverBlob() const {
	ensureInit();

	if (_cache == nullptr) {
		return {};
	}

	auto data = Vector<u8> {};
	try {
		const auto driver = vk::Device { reinterpret_cast<VkDevice>(_device) }.getPipelineCacheData(vk::PipelineCache { _cache });
		data.assign(driver.begin(), driver.end());
	} catch (const vk::SystemError&) {
		return {};
	}

	if (data.empty()) {
		return {};
	}

	auto out = Vector<u8> {};
	writeCacheHeader(out, driverMagic, currentFingerprint());
	writeLe(out, 1uL);
	writeLe(out, static_cast<u64>(data.size()));
	writeLe(out, payloadHash(data));
	out.insert(out.end(), data.begin(), data.end());

	return out;
}

bool VkPipelineBackend::initialised() const noexcept {
	return _initialised.load(std::memory_order::acquire);
}

String VkPipelineBackend::driverFileName() const {
	if (currentDevice() == nullptr) {
		return {};
	}

	const auto props = deviceProps();
	return std::format("accel-driver-{}-{}.bin", props.vendorID, props.deviceID);
}

void VkPipelineBackend::ensureInit() const {
	std::call_once(
		_once,
		[this] {
			const auto device = currentDevice();
			if (device == nullptr) {
				throw std::runtime_error("No current device for the pipeline cache.");
			}

			const auto dev = device->vkDevice();
			const auto accepted = acceptedPayload(_seed);

			auto pcci = vk::PipelineCacheCreateInfo {};
			pcci.initialDataSize = accepted.size();
			pcci.pInitialData = accepted.empty() ? nullptr : accepted.data();

			auto cache = vk::PipelineCache {};
			try {
				cache = dev.createPipelineCache(pcci);
			} catch (const vk::SystemError&) {
				// a driver may refuse data it accepted in the header; start empty, and without a cache if that fails as well
				pcci.initialDataSize = 0uz;
				pcci.pInitialData = nullptr;
				try {
					cache = dev.createPipelineCache(pcci);
				} catch (const vk::SystemError&) {}
			}

			// build into locals, commit to members only on success; a throw leaves the seed and members intact for a retry
			auto effectCompiler = uptr<EffectCompiler> {};
			auto vkCompiler = ptr<VkPipelineCompiler> { nullptr };
			const auto rawCache = cache ? reinterpret_cast<_::VkPipelineCache>(cache.operator VkPipelineCache()) : _::VkPipelineCache {};
			try {
				auto compiler = make_uptr<VkPipelineCompiler>();
				compiler->setPipelineCache(rawCache);
				vkCompiler = compiler.get();
				effectCompiler = make_uptr<EffectCompiler>(make_uptr<VkPassBuilder>(), std::move(compiler), make_uptr<StageComposer>());
			} catch (...) {
				if (cache) {
					dev.destroyPipelineCache(cache);
				}

				throw;
			}

			_device = static_cast<VkDevice>(dev);
			_cache = rawCache;
			_vkCompiler = vkCompiler;
			_compiler = std::move(effectCompiler);
			_seed = {};
			_initialised.store(true, std::memory_order::release);
		}
	);
}

/**/

namespace {
	[[nodiscard]] smr<const EffectProfile> makeProfile() {
		return make_smr<EffectProfile>(EffectProfile { ._name = "pipeline-cache" });
	}

	/** Null for a kind this backend cannot build (mesh, raytracing, work graph reach here from a request). */
	[[nodiscard]] smr<SimpleEffectSpecification> makeSpec(ref<const BackendRequest> request_) {
		if (request_.kind != PipelineKind::eCompute && request_.kind != PipelineKind::eGraphics) {
			return nullptr;
		}

		auto spec = make_smr<SimpleEffectSpecification>(Vector<smr<const lang::Symbol>> {});
		spec->setPipelineKind(request_.kind);
		if (request_.kind == PipelineKind::eCompute) {
			spec->setPassSpec(make_uptr<ComputePassSpecification>());

		} else {
			spec->setPassSpec(make_uptr<GraphicsPassSpecification>(toVkSpecification(request_.state)));
		}
		return spec;
	}

	[[nodiscard]] vk::PhysicalDeviceProperties deviceProps() {
		return engine::Graphics::get()->getCurrentDevice()->vkPhysicalDevice().getProperties();
	}

	/** Same mixing as the T1a entry checksums. */
	[[nodiscard]] u64 payloadHash(const std::span<const u8> payload_) noexcept {
		auto hasher = lang::ir::ContentHasher {};
		hasher.put(payload_);
		return hasher.value;
	}

	/** The Vulkan payload of a blob when every header level matches this toolchain and device, else empty. */
	[[nodiscard]] std::span<const u8> acceptedPayload(const std::span<const u8> blob_) {
		auto in = ByteReader { blob_ };
		const auto fp = currentFingerprint();
		const auto count = readCacheHeader(in, driverMagic, fp);
		auto size = u64 { 0uLL };
		if (not count.has_value() || *count != 1uL || not in.read(size)) {
			return {};
		}

		auto hash = u64 { 0uLL };
		if (not in.read(hash)) {
			return {};
		}

		const auto payload = in.take(size);
		if (not payload.has_value() || in.remaining() != 0uz || payloadHash(*payload) != hash) {
			return {};
		}

		auto vkIn = ByteReader { *payload };
		auto headerSize = u32 { 0uL };
		auto version = u32 { 0uL };
		auto vendor = u32 { 0uL };
		auto deviceId = u32 { 0uL };
		if (not (vkIn.read(headerSize) && vkIn.read(version) && vkIn.read(vendor) && vkIn.read(deviceId))) {
			return {};
		}

		const auto uuid = vkIn.take(VK_UUID_SIZE);
		const auto props = deviceProps();
		if (
			headerSize < 32uL || headerSize > payload->size() || version != static_cast<u32>(vk::PipelineCacheHeaderVersion::eOne) || not uuid.has_value()
			|| vendor != props.vendorID || deviceId != props.deviceID
			|| std::memcmp(uuid->data(), props.pipelineCacheUUID.data(), VK_UUID_SIZE) != 0
		) {
			return {};
		}

		return *payload;
	}
}
