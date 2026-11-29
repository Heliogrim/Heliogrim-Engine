#pragma once

#include "../EffectCompiler.hpp"
#include "../Stage/StageComposer.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Common;
import std;
#endif

namespace hg::engine::accel {
	/**
	 * @details Creates graphics pipelines through the Vulkan effect compiler; nothing Vulkan is part of the interface.
	 */
	class VkPipelineBackend final :
		public PipelineBackend {
	public:
		VkPipelineBackend();

		/** A blob that does not match the toolchain or the device is dropped silently; the cache then starts empty. */
		explicit VkPipelineBackend(const std::span<const u8> driverBlob_);

		~VkPipelineBackend() override;

	private:
		mutable Vector<u8> _seed;
		mutable std::once_flag _once;
		mutable std::atomic_bool _initialised { false };

		mutable ptr<void> _device = nullptr;
		mutable _::VkPipelineCache _cache {};
		/** Not owned; lives in `_compiler`. */
		mutable ptr<class VkPipelineCompiler> _vkCompiler = nullptr;
		mutable uptr<EffectCompiler> _compiler;
		StageComposer _composer;

	public:
		/** Replaces the seed blob; valid only before the first `create` or `driverBlob` (the driver cache is made from it then). */
		void seed(mref<Vector<u8>> blob_);

		/** Destroys the driver cache; call before the device goes away if the backend outlives it, and only after all compiles have stopped. Idempotent. */
		void release();

	public:
		[[nodiscard]] smr<const AccelerationPipeline> create(ref<const BackendRequest> request_) override;

		/** Hashes the stages only, so the key is the same before and after `create`. */
		[[nodiscard]] Opt<lang::ir::PipelineKey> shaderKeyOf(ref<const BackendRequest> request_) override;

		/** The driver cache wrapped in our header (magic, fingerprint, size); empty when the driver has nothing to save. */
		[[nodiscard]] Vector<u8> driverBlob() const;

		/** True once the driver cache was made (first `create` or `driverBlob`). */
		[[nodiscard]] bool initialised() const noexcept;

		/** `accel-driver-<vendorID>-<deviceID>.bin`, ids in decimal. */
		[[nodiscard]] String driverFileName() const;

	private:
		/** The device does not exist yet when fixtures construct the backend, so the cache is made on first use. */
		void ensureInit() const;
	};
}
