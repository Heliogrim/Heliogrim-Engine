#pragma once

#include <gtest/gtest.h>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Scheduler;
import std;
#endif

namespace hg::test::gpu {
	using namespace hg;
	using namespace hg::engine;
	using namespace hg::engine::render::graph;
	using namespace hg::engine::accel;

	/** Copies mapped readback bytes into words; trailing bytes short of a word are dropped. */
	[[nodiscard]] inline Vector<u32> wordsOf(const std::span<const std::byte> bytes_) {
		auto out = Vector<u32>(bytes_.size() / sizeof(u32));
		std::memcpy(out.data(), bytes_.data(), out.size() * sizeof(u32));
		return out;
	}

	struct ReadbackData {
		Vector<u32> data;
		u64 frame = 0uLL;

		[[nodiscard]] std::span<const u32> words() const noexcept {
			return data;
		}
	};

	/** Why a probe loop stopped without data. */
	enum class ProbeStop : u8 {
		eDelivered,
		eCompileFailed,
		ePipelineFailed,
		eNoProgress,
		eFrameCap
	};

	class ReadbackProbe {
	private:
		/* Waits and releases every entry not handled yet, also when the read below throws. */
		struct Drain {
			ref<GraphRenderer> renderer;
			std::span<const ReadbackResult> entries;
			std::size_t next = 0uz;

			~Drain() {
				for (; next < entries.size(); ++next) {
					renderer.vkTimeline().waitable(entries[next].value)->wait();
					entries[next].ring->release(entries[next].slot);
				}
			}
		};

	public:
		constexpr static u32 maxFrames = 10'000uL;

	public:
		/** `name_` empty: a frame counts once it rendered with `skipped == 0` (used for graphs without readbacks). */
		ReadbackProbe(ref<GraphRenderer> renderer_, nmpt<const PipelineCache> cache_, const StringView name_) :
			_renderer(renderer_),
			_cache(cache_),
			_name(name_) {}

	private:
		ref<GraphRenderer> _renderer;
		nmpt<const PipelineCache> _cache;
		StringView _name;

		Opt<ReadbackData> _latest {};

	public:
		/**
		 * Fiber only. Renders one frame; awaits every entry's value through the renderer's timeline and releases every slot.
		 * Keeps `name_`'s bytes and returns true only when the frame rendered with `skipped == 0` and delivered that entry.
		 */
		bool frame(
			const FrameTarget target_,
			ref<const FeatureSet> features_,
			const u64 frame_,
			ref<const ImportMap> imports_,
			ref<const Settings> settings_ = Settings {}
		) {
			const auto result = _renderer.frame(target_, features_, settings_, frame_, SwitchState {}, imports_);
			if (_name.empty()) {
				EXPECT_TRUE(result.readbacks.empty());
			}

			auto drain = Drain { _renderer, result.readbacks };

			auto delivered = _name.empty();
			for (; drain.next < result.readbacks.size(); ++drain.next) {
				const auto& entry = result.readbacks[drain.next];
				_renderer.vkTimeline().waitable(entry.value)->wait();
				if (not _name.empty() && entry.name == _name) {
					const auto bytes = entry.ring->read(entry.slot);
					_latest = SomeVal<ReadbackData>(ReadbackData { .data = wordsOf(bytes), .frame = entry.frame });
					delivered = true;
				}

				entry.ring->release(entry.slot);
			}

			return result.rendered && result.skipped == 0uL && delivered;
		}

		/**
		 * Fiber only. Calls `frame` until `frames_` frames returned true. Stops early, without a clock (M7): a compile or cache
		 * failure, a false frame with no compile or pipeline work outstanding before and after it and none finished across it, or `maxFrames` frames.
		 */
		ProbeStop run(
			const u32 frames_,
			const FrameTarget target_,
			ref<const FeatureSet> features_,
			ref<const ImportMap> imports_,
			ref<const Settings> settings_ = Settings {}
		) {
			const auto compileFailures = _renderer.counters().compileFailures;
			const auto cacheFailures = _cache->counters().failures;

			auto delivered = 0uL;
			for (auto n = 0uL; n < maxFrames; ++n) {
				const auto idleBefore = idle();
				const auto progressBefore = progress();
				if (frame(target_, features_, n, imports_, settings_)) {
					if (++delivered >= frames_) {
						return ProbeStop::eDelivered;
					}

					continue;
				}

				if (_renderer.counters().compileFailures > compileFailures) {
					return ProbeStop::eCompileFailed;
				}

				if (_cache->counters().failures > cacheFailures) {
					return ProbeStop::ePipelineFailed;
				}

				if (idleBefore && idle() && progressBefore == progress()) {
					return ProbeStop::eNoProgress;
				}

				scheduler::fiber::self::yield();
			}

			return ProbeStop::eFrameCap;
		}

		[[nodiscard]] ref<const Opt<ReadbackData>> latest() const noexcept {
			return _latest;
		}

	private:
		/** Monotonic; work that started and finished inside one frame is invisible to `idle()`. */
		[[nodiscard]] u64 progress() const {
			return _renderer.counters().compiles + _cache->driverCreates();
		}

		/** `PipelineCache::inflight()` counts driver creates only, so queued requests need `outstanding()`. */
		[[nodiscard]] bool idle() const {
			return _renderer.inflightCompiles() == 0uL && _cache->outstanding() == 0uL;
		}
	};
}
