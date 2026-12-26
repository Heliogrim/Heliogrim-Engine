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
}

namespace hg::test {
	template <typename Base_>
	class TableReadback :
		public Base_ {
	public:
		/**
		 * Runs the production upload block, then copies every table of the batch to the host, scene tables first.
		 * `submitted_` runs before the wait.
		 */
		[[nodiscard]] gpu::Words run(
			engine::render::graph::SceneTableInputs inputs_,
			ref<const std::function<void()>> submitted_ = {}
		) {
			using namespace hg::engine::accel;
			using namespace hg::engine::graphics;
			using namespace hg::engine::render::graph;
			using namespace hg::test::gpu;

			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			declareSceneTableUpload(builder, makeSceneScatterEffect(), &inputs_);

			auto imports = ImportMap {};
			importSceneTables(inputs_, imports);

			auto tables = Vector<ptr<const TableUpload>> {};
			auto targets = Vector<ResourceHandle> {};
			const auto collect = [&](std::span<const TableUpload> uploads_, std::span<const StringView> names_) {
				for (auto idx = 0uz; idx < uploads_.size(); ++idx) {
					const auto found = std::ranges::find(decl.resources, names_[idx], &DeclaredResource::name);
					tables.push_back(&uploads_[idx]);
					targets.push_back(ResourceHandle { static_cast<u32>(found - decl.resources.begin()) });
				}
			};
			collect(inputs_.scene.tables, sceneTableImports);
			collect(inputs_.geometry, geometryTableImports);

			auto hosts = Vector<uptr<HostBuffer>> {};
			auto outs = Vector<ResourceHandle> {};
			for (auto idx = 0uz; idx < tables.size(); ++idx) {
				hosts.push_back(make_uptr<HostBuffer>(this->device(), tables[idx]->size, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
				outs.push_back(
					builder.import(
						std::format("tableHost{}", idx),
						bufferDesc(tables[idx]->size),
						RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
					)
				);
			}

			auto&& readPass = builder.pass<NoBody>("tableReadback");
			readPass.kind(PassKind::eTransfer);
			for (auto idx = 0uz; idx < tables.size(); ++idx) {
				readPass.reads(targets[idx], Access::eTransferSrc);
				readPass.writes(outs[idx], Access::eTransferDst);
			}
			auto readBody = LambdaBody {
				[&](ref<PassContext> context_) {
					for (auto idx = 0uz; idx < tables.size(); ++idx) {
						context_.commands().copyBuffer(targets[idx], outs[idx], tables[idx]->size);
					}
				}
			};

			auto compiled = compile(std::move(decl));
			auto blockSource = DeviceBlockSource { this->device() };
			auto pool = ResourcePool { blockSource };
			auto state = FrameState {
				this->device(),
				pool,
				compiled,
				[](StringView) { return 0uLL; },
				TargetExtent { math::uivec3 { 256, 256, 1 } }
			};
			state.activate();

			const auto& declaration = compiled->graph().declaration;
			auto erased = Vector<ErasedBody> {};
			auto bodies = Vector<ptr<PassBody>> {};
			for (const auto& pass : compiled->passes()) {
				const auto& factory = declaration.passes[pass.index].body;
				erased.push_back(factory ? factory() : ErasedBody { nullptr, nullptr });
				// only the readback pass has no body of its own
				bodies.push_back(erased.back() ? static_cast<ptr<PassBody>>(erased.back().get()) : &readBody);
			}

			auto backend = VkPipelineBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = uptr<PipelineCache> {};
			auto pipelines = Vector<nmpt<const AccelerationPipeline>>(compiled->passes().size());
			const auto moves = not inputs_.scene.moves.empty();
			if (moves) {
				cache = make_uptr<PipelineCache>(*this->_scheduler, backend, artifacts);
				for (auto at = 0uz; at < pipelines.size(); ++at) {
					const auto& pass = declaration.passes[compiled->passes()[at].index];
					if (pass.effect == nullptr) {
						continue;
					}

					auto desc = PassPipelineDesc {
						pass.effect,
						Specialisation { .features = compiled->graph().features },
						compiled->passStates()[at]
					};
					desc.kind = pipelineKindOf(*pass.effect).value();
					pipelines[at] = hg::await(cache->await(cache->request(desc, Urgency::eVisible))).value();
					EXPECT_NE(pipelines[at], nullptr);
				}
			}

			// stands in for every table the batch does not have, no null buffer may reach a bind or a barrier
			constexpr auto dummyBytes = 256uLL;
			const auto dummy = HostBuffer {
				this->device(),
				dummyBytes,
				VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
			};
			const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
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

				const auto imported = imports.find(declaration.resources[handle_.index].name);
				if (imported != imports.end()) {
					return SomeVal<DeviceResource>(DeviceResource { imported->second.resource });
				}
				return SomeVal<DeviceResource>(
					DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { dummy.buffer.buffer }, .size = dummyBytes }
				);
			};

			auto pools = CommandPools { this->device() };
			auto executor = Executor { this->device(), *this->_scheduler, pools, nullptr, make_uptr<::hg::driver::vk::VkRCmdTranslator>() };
			auto timeline = ::hg::driver::vk::VkTimeline { this->device()->vkDevice() };
			this->awaitOnFiber(
				[&] {
					const auto value = executor.execute(
						*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, resolve, {}, {}, pipelines
					);
					if (submitted_) {
						submitted_();
					}

					timeline.waitable(value)->wait();
					executor.retire(0uL, timeline);
				}
			);
			timeline.shutdown();
			cache.reset();
			backend.release();
			if (moves) {
				EXPECT_TRUE(inputs_.scattered);
			}
			EXPECT_TRUE(this->validation().messages().empty());

			auto result = gpu::Words {};
			for (const auto& host : hosts) {
				const auto words = host->words();
				result.emplace_back(words.begin(), words.end());
			}
			return result;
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
