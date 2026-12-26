#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ExecutorGpu.hpp"
#include "HostBuffer.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Async;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
import Engine.Scheduler;
import std;
#endif

namespace hg::test::gpu {
	using Words = Vector<Vector<u32>>;

	class NoInterfaces final :
		public rg::InterfaceSource {
	public:
		Result<Vector<engine::accel::lang::ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(rg::EffectRef, ref<const rg::Specialisation>) override {
			return Expected<Vector<engine::accel::lang::ir::InterfaceDesc>> { Vector<engine::accel::lang::ir::InterfaceDesc> {} };
		}

		Vector<String> materialBindingIds(rg::EffectRef) override {
			return {};
		}
	};

	template <typename Record_>
	[[nodiscard]] Record_ recordAt(const std::span<const u32> words_, const u64 index_) {
		auto record = Record_ {};
		const auto bytes = std::as_bytes(words_);
		if ((index_ + 1uLL) * sizeof(Record_) > bytes.size()) {
			ADD_FAILURE() << "Record " << index_ << " is past the end of the table";
			return record;
		}

		std::memcpy(&record, bytes.data() + index_ * sizeof(Record_), sizeof(Record_));
		return record;
	}

	[[nodiscard]] inline rg::BufferDesc bufferDesc(const u64 size_) {
		return rg::BufferDesc { .size = rg::SizeRule { .mode = rg::SizeRule::Mode::eFixed, .bytes = size_ } };
	}

	/** The scatter pipeline; a caller that keeps one compiles once. It outlives its submissions. */
	class ScatterPipeline final {
	public:
		ScatterPipeline() = default;

		ScatterPipeline(ref<const ScatterPipeline>) = delete;

		ScatterPipeline(mref<ScatterPipeline>) = delete;

		~ScatterPipeline() {
			cache.reset();
			backend.release();
		}

	public:
		ref<ScatterPipeline> operator=(ref<const ScatterPipeline>) = delete;

		ref<ScatterPipeline> operator=(mref<ScatterPipeline>) = delete;

	public:
		rg::EffectRef effect = rg::makeSceneScatterEffect();
		engine::accel::VkPipelineBackend backend;
		engine::accel::ArtifactStore artifacts;
		uptr<engine::accel::PipelineCache> cache;
		nmpt<const engine::accel::AccelerationPipeline> pipeline = nullptr;
	};

	struct SubmitOptions {
		bool readback = true;
		nmpt<ScatterPipeline> scatter = nullptr;

		// Two queries, written around the passes named `timedPass`, or around all upload passes if it is empty.
		nmpt<engine::graphics::TimestampPool> timestamps = nullptr;
		StringView timedPass {};
	};
}

namespace hg::test {
	template <typename Base_>
	class TableReadback :
		public Base_ {
	public:
		/** Owns everything a submitted frame uses; the pass bodies and the resolver point into it. */
		class Submission final {
		public:
			Submission(ref<TableReadback> owner_, engine::render::graph::SceneTableInputs inputs_, ref<const gpu::SubmitOptions> options_) :
				owner(owner_),
				inputs(std::move(inputs_)),
				options(options_) {
				using namespace hg::engine::render::graph;
				using namespace hg::engine::accel;
				using namespace hg::engine::graphics;
				using namespace hg::test::gpu;

				if (options.scatter == nullptr) {
					ownScatter = make_uptr<ScatterPipeline>();
					options.scatter = ownScatter.get();
				}

				auto decl = Declaration {};
				auto builder = BlockBuilder { decl };
				declareSceneTableUpload(builder, options.scatter->effect, &inputs);

				imports = ImportMap {};
				importSceneTables(inputs, imports);

				const auto collect = [&](std::span<const TableUpload> uploads_, std::span<const StringView> names_) {
					for (auto idx = 0uz; idx < uploads_.size(); ++idx) {
						const auto found = std::ranges::find(decl.resources, names_[idx], &DeclaredResource::name);
						tables.push_back(&uploads_[idx]);
						targets.push_back(ResourceHandle { static_cast<u32>(found - decl.resources.begin()) });
					}
				};
				collect(inputs.scene.tables, sceneTableImports);
				collect(inputs.geometry, geometryTableImports);

				for (auto idx = 0uz; options.readback && idx < tables.size(); ++idx) {
					hosts.push_back(make_uptr<HostBuffer>(owner.device(), tables[idx]->size, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
					outs.push_back(
						builder.import(
							std::format("tableHost{}", idx),
							bufferDesc(tables[idx]->size),
							RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
						)
					);
				}

				if (options.readback) {
					auto&& readPass = builder.pass<NoBody>("tableReadback");
					readPass.kind(PassKind::eTransfer);
					for (auto idx = 0uz; idx < tables.size(); ++idx) {
						readPass.reads(targets[idx], Access::eTransferSrc);
						readPass.writes(outs[idx], Access::eTransferDst);
					}
					readBody = make_uptr<LambdaBody>(
						[this](ref<PassContext> context_) {
							for (auto idx = 0uz; idx < tables.size(); ++idx) {
								context_.commands().copyBuffer(targets[idx], outs[idx], tables[idx]->size);
							}
						}
					);
				}

				auto& scatter = *options.scatter;
				if (scatter.cache == nullptr) {
					scatter.cache = make_uptr<PipelineCache>(*owner._scheduler, scatter.backend, scatter.artifacts);
				}

				// `compile` skips this step; without it the executor binds nothing the scatter shader declares
				auto graph = ExpandedGraph {};
				graph.declaration = std::move(decl);
				auto source = CachedPipelineSource { *scatter.cache };
				for (const auto& diagnostic : bind(graph, source)) {
					ADD_FAILURE() << diagnostic.message();
				}
				compiled = compile(std::move(graph.declaration));
				blockSource = make_uptr<DeviceBlockSource>(owner.device());
				pool = make_uptr<ResourcePool>(*blockSource);
				state = make_uptr<FrameState>(
					owner.device(),
					*pool,
					compiled,
					[](StringView) { return 0uLL; },
					TargetExtent { math::uivec3 { 256, 256, 1 } }
				);
				state->activate();

				const auto& declaration = compiled->graph().declaration;
				for (const auto& pass : compiled->passes()) {
					const auto& factory = declaration.passes[pass.index].body;
					erased.push_back(factory ? factory() : ErasedBody { nullptr, nullptr });
					// only the readback pass has no body of its own
					bodies.push_back(erased.back() ? static_cast<ptr<PassBody>>(erased.back().get()) : readBody.get());
				}

				if (options.timestamps != nullptr) {
					timePasses();
				}

				pipelines.resize(compiled->passes().size());
				moves = not inputs.scene.moves.empty();
				if (moves) {
					for (auto at = 0uz; at < pipelines.size(); ++at) {
						const auto& pass = declaration.passes[compiled->passes()[at].index];
						if (pass.effect == nullptr) {
							continue;
						}

						// the upload block has one effect, the scatter
						if (scatter.pipeline != nullptr) {
							pipelines[at] = scatter.pipeline;
							continue;
						}

						auto desc = PassPipelineDesc {
							pass.effect,
							Specialisation { .features = compiled->graph().features },
							compiled->passStates()[at]
						};
						desc.kind = pipelineKindOf(*pass.effect).value();
						pipelines[at] = hg::await(scatter.cache->await(scatter.cache->request(desc, Urgency::eVisible))).value();
						EXPECT_NE(pipelines[at], nullptr);
						scatter.pipeline = pipelines[at];
					}
				}

				// stands in for every table the batch does not have, no null buffer may reach a bind or a barrier
				constexpr auto dummyBytes = 256uLL;
				dummy = make_uptr<HostBuffer>(
					owner.device(),
					dummyBytes,
					VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
				);
				resolve = [this](const ResourceHandle handle_) -> Opt<DeviceResource> {
					for (auto idx = 0uz; idx < outs.size(); ++idx) {
						if (handle_ == outs[idx]) {
							return SomeVal<DeviceResource>(
								DeviceResource {
									.image = vk::Image {},
									.buffer = vk::Buffer { hosts[idx]->buffer.buffer },
									.size = tables[idx]->size
								}
							);
						}
					}

					const auto imported = imports.find(compiled->graph().declaration.resources[handle_.index].name);
					if (imported != imports.end()) {
						return SomeVal<DeviceResource>(DeviceResource { imported->second.resource });
					}

					return SomeVal<DeviceResource>(
						DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { dummy->buffer.buffer }, .size = dummyBytes }
					);
				};

				pools = make_uptr<CommandPools>(owner.device());
				executor = make_uptr<Executor>(
					owner.device(),
					*owner._scheduler,
					*pools,
					nullptr,
					make_uptr<::hg::driver::vk::VkRCmdTranslator>()
				);
				timeline = make_uptr<::hg::driver::vk::VkTimeline>(owner.device()->vkDevice());

				owner.awaitOnFiber(
					[this] {
						value = executor->execute(
							*compiled, *state, 0uL, {}, bodies, *timeline, 0uLL, {}, resolve, {}, {}, pipelines
						);
					}
				);
			}

			Submission(ref<const Submission>) = delete;

			Submission(mref<Submission>) = delete;

			~Submission() {
				try {
					finish();
				} catch (const std::exception& error_) {
					ADD_FAILURE() << error_.what();
				} catch (...) {
					ADD_FAILURE() << "unknown exception while finishing a submission";
				}
			}

		public:
			ref<Submission> operator=(ref<const Submission>) = delete;

			ref<Submission> operator=(mref<Submission>) = delete;

		private:
			TableReadback& owner;
			engine::render::graph::SceneTableInputs inputs;
			gpu::SubmitOptions options;

			engine::render::graph::ImportMap imports;
			Vector<ptr<const engine::graphics::TableUpload>> tables;
			Vector<engine::render::graph::ResourceHandle> targets;

			Vector<uptr<gpu::HostBuffer>> hosts;
			Vector<engine::render::graph::ResourceHandle> outs;
			uptr<gpu::LambdaBody> readBody;

			Arci<engine::render::graph::CompiledGraph> compiled;
			uptr<engine::render::graph::DeviceBlockSource> blockSource;
			uptr<engine::render::graph::ResourcePool> pool;
			uptr<engine::render::graph::FrameState> state;
			Vector<engine::render::graph::ErasedBody> erased;
			Vector<ptr<engine::render::graph::PassBody>> bodies;
			Vector<uptr<gpu::LambdaBody>> timers;

			uptr<gpu::ScatterPipeline> ownScatter;
			Vector<nmpt<const engine::accel::AccelerationPipeline>> pipelines;

			uptr<gpu::HostBuffer> dummy;
			engine::render::graph::Executor::ResolveFn resolve;

			uptr<engine::render::graph::CommandPools> pools;
			uptr<engine::render::graph::Executor> executor;
			uptr<driver::vk::VkTimeline> timeline;
			u64 value = 0uLL;

			bool moves = false;
			bool finished = false;
			bool reached = false;

		public:
			/** Waits for this submission, then copies every table of the batch to the host, scene tables first. */
			[[nodiscard]] gpu::Words read() {
				finish();
				if (moves) {
					EXPECT_TRUE(inputs.scattered);
				}
				EXPECT_TRUE(owner.validation().messages().empty());

				auto result = gpu::Words {};
				for (const auto& host : hosts) {
					const auto words = host->words();
					result.emplace_back(words.begin(), words.end());
				}
				return result;
			}

			/** Waits for this submission. None without a timed pass or if the GPU never reached the end. */
			[[nodiscard]] Opt<f64> millis() {
				finish();
				if (timers.empty() || not reached) {
					return None;
				}

				const auto ticks = options.timestamps->read();
				return SomeVal<f64>(
					engine::graphics::timestampIntervalNs(
						ticks[0], ticks[1], options.timestamps->validBits(), options.timestamps->period()
					) * 1.e-6
				);
			}

		private:
			void timePasses() {
				const auto& declaration = compiled->graph().declaration;
				auto selected = Vector<size_t> {};
				for (auto at = 0uz; at < bodies.size(); ++at) {
					const auto& pass = declaration.passes[compiled->passes()[at].index];
					if (bodies[at] != readBody.get() && (options.timedPass.empty() || pass.name == options.timedPass)) {
						selected.push_back(at);
					}
				}

				for (const auto at : selected) {
					const auto first = at == selected.front();
					const auto last = at == selected.back();
					if (not first && not last) {
						continue;
					}

					timers.push_back(
						make_uptr<gpu::LambdaBody>(
							[this, inner = bodies[at], first, last](ref<engine::render::graph::PassContext> context_) {
								auto& pool_ = *options.timestamps;
								// bottom of pipe twice: the interval starts when the work before the pass is done
								if (first) {
									context_.commands().resetTimestamps(pool_, 0uL, 2uL);
									context_.commands().writeTimestamp(pool_, 0uL, vk::PipelineStageFlagBits2::eBottomOfPipe);
								}
								inner->record(context_);
								if (last) {
									context_.commands().writeTimestamp(pool_, 1uL, vk::PipelineStageFlagBits2::eBottomOfPipe);
								}
							}
						)
					);
					bodies[at] = timers.back().get();
				}
			}

			void finish() {
				if (finished) {
					return;
				}

				finished = true;
				owner.awaitOnFiber(
					[this] {
						try {
							timeline->waitable(value)->wait();
						} catch (...) {
							// `finished` is set: the destructor frees the buffers without another wait
							static_cast<void>(vkDeviceWaitIdle(static_cast<VkDevice>(owner.device()->vkDevice())));
							throw;
						}
						// a lost device releases the wait too
						reached = timeline->completed() >= value;
						EXPECT_TRUE(reached);
						if (not reached) {
							// the GPU may still use what gets retired and freed; a lost device returns at once
							static_cast<void>(vkDeviceWaitIdle(static_cast<VkDevice>(owner.device()->vkDevice())));
						}
						executor->retire(0uL, *timeline);
					}
				);
				timeline->shutdown();
			}
		};

	public:
		[[nodiscard]] uptr<Submission> submit(
			engine::render::graph::SceneTableInputs inputs_,
			ref<const gpu::SubmitOptions> options_ = {}
		) {
			return make_uptr<Submission>(*this, std::move(inputs_), options_);
		}

		/**
		 * Runs the production upload block, then copies every table of the batch to the host, scene tables first.
		 * `submitted_` runs before the wait.
		 */
		[[nodiscard]] gpu::Words run(
			engine::render::graph::SceneTableInputs inputs_,
			ref<const std::function<void()>> submitted_ = {}
		) {
			const auto submission = submit(std::move(inputs_));
			if (submitted_) {
				submitted_();
			}
			return submission->read();
		}

		[[nodiscard]] gpu::Words run(
			ref<const engine::graphics::TableUploads> uploads_,
			ref<const std::function<void()>> submitted_ = {}
		) {
			return run(engine::render::graph::SceneTableInputs { .scene = {}, .geometry = uploads_ }, submitted_);
		}

		[[nodiscard]] gpu::Words run(
			ref<const engine::graphics::scene::SceneUploads> uploads_,
			ref<const std::function<void()>> submitted_ = {}
		) {
			return run(engine::render::graph::SceneTableInputs { .scene = uploads_, .geometry = {} }, submitted_);
		}

		gpu::Words frame(ref<engine::graphics::scene::GpuSceneTables> tables_) {
			auto uploads = tables_.takeUploads();
			auto words = run(uploads);
			tables_.accept(std::move(uploads));
			return words;
		}
	};
}
