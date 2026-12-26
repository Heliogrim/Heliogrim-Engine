#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ExecutorGpu.hpp"
#include "HostBuffer.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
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

	/** Two passes, as transfer commands record no barrier. The uploads must outlive the execution. */
	class TableUploadPasses {
	public:
		using this_type = TableUploadPasses;

	public:
		TableUploadPasses(ref<rg::BlockBuilder> builder_, std::span<const engine::graphics::TableUpload> uploads_) :
			_uploads(uploads_),
			_copy([this](ref<rg::PassContext> context_) { recordCopies(context_); }),
			_upload([this](ref<rg::PassContext> context_) { recordRuns(context_); }) {

			// The last frame wrote these with transfers, so the graph has to wait for that.
			const auto resting = rg::RestingState { vk::ImageLayout::eUndefined, rg::Access::eTransferDst };
			for (auto idx = 0uz; idx < _uploads.size(); ++idx) {
				const auto& upload = _uploads[idx];
				_targets.push_back(builder_.import(std::format("tableUpload{}", idx), bufferDesc(upload.size), resting));
				_sources.push_back(
					upload.copySize > 0uLL ?
						builder_.import(std::format("tableSource{}", idx), bufferDesc(upload.copySize), resting) :
						rg::ResourceHandle {}
				);
			}

			auto copy = builder_.pass<NoBody>("tableCopy");
			copy.kind(rg::PassKind::eTransfer);
			for (auto idx = 0uz; idx < _uploads.size(); ++idx) {
				if (_uploads[idx].copySize > 0uLL) {
					copy.reads(_sources[idx], rg::Access::eTransferSrc);
				}
				copy.writes(_targets[idx], rg::Access::eTransferDst);
			}

			auto upload = builder_.pass<NoBody>("tableUpload");
			upload.kind(rg::PassKind::eTransfer);
			for (const auto target : _targets) {
				upload.writes(target, rg::Access::eTransferDst);
			}
		}

		TableUploadPasses(ref<const this_type>) = delete;

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

	private:
		std::span<const engine::graphics::TableUpload> _uploads;
		Vector<rg::ResourceHandle> _targets;
		// Aligned with `_targets`, unused without a copy.
		Vector<rg::ResourceHandle> _sources;
		LambdaBody _copy;
		LambdaBody _upload;

	public:
		[[nodiscard]] ptr<rg::PassBody> copyBody() {
			return &_copy;
		}

		[[nodiscard]] ptr<rg::PassBody> uploadBody() {
			return &_upload;
		}

		[[nodiscard]] rg::ResourceHandle target(const u32 table_) const {
			return _targets[table_];
		}

		[[nodiscard]] Opt<rg::DeviceResource> resolve(const rg::ResourceHandle handle_) const {
			for (auto idx = 0uz; idx < _uploads.size(); ++idx) {
				const auto& upload = _uploads[idx];
				if (handle_ == _targets[idx]) {
					return SomeVal<rg::DeviceResource>(
						rg::DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { upload.buffer }, .size = upload.size }
					);
				}
				if (upload.copySize > 0uLL && handle_ == _sources[idx]) {
					return SomeVal<rg::DeviceResource>(
						rg::DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { upload.source }, .size = upload.copySize }
					);
				}
			}
			return {};
		}

		[[nodiscard]] static rg::BufferDesc bufferDesc(const u64 size_) {
			return rg::BufferDesc { .size = rg::SizeRule { .mode = rg::SizeRule::Mode::eFixed, .bytes = size_ } };
		}

	private:
		void recordCopies(ref<rg::PassContext> context_) const {
			for (auto idx = 0uz; idx < _uploads.size(); ++idx) {
				const auto& upload = _uploads[idx];
				if (upload.copySize > 0uLL) {
					context_.commands().copyBuffer(_sources[idx], _targets[idx], upload.copySize);
				}
				if (upload.fillSize > 0uLL) {
					context_.commands().fillBuffer(_targets[idx], upload.copySize, upload.fillSize, 0uL);
				}
			}
		}

		void recordRuns(ref<rg::PassContext> context_) const {
			for (auto idx = 0uz; idx < _uploads.size(); ++idx) {
				const auto& upload = _uploads[idx];
				context_.commands().uploadBuffer(_targets[idx], std::span { upload.regions }, std::as_bytes(std::span { upload.bytes }));
			}
		}
	};
}

namespace hg::test {
	template <typename Base_>
	class TableReadback :
		public Base_ {
	public:
		/** Records copy, fill and runs, then copies every table to the host. `submitted_` runs before the wait. */
		[[nodiscard]] gpu::Words run(ref<const engine::graphics::TableUploads> uploads_, ref<const std::function<void()>> submitted_ = {}) {
			using namespace hg::engine::graphics;
			using namespace hg::engine::render::graph;
			using namespace hg::test::gpu;

			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			auto passes = TableUploadPasses { builder, uploads_ };

			auto hosts = Vector<uptr<HostBuffer>> {};
			auto outs = Vector<ResourceHandle> {};
			for (auto idx = 0uz; idx < uploads_.size(); ++idx) {
				hosts.push_back(make_uptr<HostBuffer>(this->device(), uploads_[idx].size, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
				outs.push_back(
					builder.import(
						std::format("tableHost{}", idx),
						TableUploadPasses::bufferDesc(uploads_[idx].size),
						RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
					)
				);
			}

			auto&& readPass = builder.pass<NoBody>("tableReadback");
			readPass.kind(PassKind::eTransfer);
			for (auto idx = 0uz; idx < uploads_.size(); ++idx) {
				readPass.reads(passes.target(static_cast<u32>(idx)), Access::eTransferSrc);
				readPass.writes(outs[idx], Access::eTransferDst);
			}
			auto readBody = LambdaBody {
				[&](ref<PassContext> context_) {
					for (auto idx = 0uz; idx < uploads_.size(); ++idx) {
						context_.commands().copyBuffer(passes.target(static_cast<u32>(idx)), outs[idx], uploads_[idx].size);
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

			const auto bodies = std::array<ptr<PassBody>, 3> { passes.copyBody(), passes.uploadBody(), &readBody };
			const Executor::ResolveFn resolve = [&](const ResourceHandle handle_) -> Opt<DeviceResource> {
				for (auto idx = 0uz; idx < outs.size(); ++idx) {
					if (handle_ == outs[idx]) {
						return SomeVal<DeviceResource>(
							DeviceResource {
								.image = vk::Image {},
								.buffer = vk::Buffer { hosts[idx]->buffer.buffer },
								.size = uploads_[idx].size
							}
						);
					}
				}
				return passes.resolve(handle_);
			};

			auto pools = CommandPools { this->device() };
			auto executor = Executor { this->device(), *this->_scheduler, pools, nullptr, make_uptr<::hg::driver::vk::VkRCmdTranslator>() };
			auto timeline = ::hg::driver::vk::VkTimeline { this->device()->vkDevice() };
			this->awaitOnFiber(
				[&] {
					const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL, {}, resolve);
					if (submitted_) {
						submitted_();
					}

					timeline.waitable(value)->wait();
					executor.retire(0uL, timeline);
				}
			);
			timeline.shutdown();
			EXPECT_TRUE(this->validation().messages().empty());

			auto result = gpu::Words {};
			for (const auto& host : hosts) {
				const auto words = host->words();
				result.emplace_back(words.begin(), words.end());
			}
			return result;
		}

		// shortcut: writes the entries as plain copies without the previous transform, until the scatter pass exists.
		[[nodiscard]] gpu::Words run(
			ref<const engine::graphics::scene::SceneUploads> uploads_,
			ref<const std::function<void()>> submitted_ = {}
		) {
			using namespace engine::graphics;
			using namespace engine::graphics::scene;

			auto tables = uploads_.tables;
			const auto write = [&](const SceneTable table_, const u64 offset_, const auto& value_) {
				auto& upload = tables[static_cast<u32>(table_)];
				upload.regions.push_back(BufferRegion { offset_, sizeof(value_) });
				const auto bytes = reinterpret_cast<ptr<const _::byte>>(&value_);
				upload.bytes.insert(upload.bytes.end(), bytes, bytes + sizeof(value_));
			};

			for (const auto& move : uploads_.moves) {
				const auto offset = u64 { move.dst } * sizeof(InstanceTransform);
				write(SceneTable::eInstanceTransform, offset, move.transform);
				if ((move.flags & static_cast<u32>(ScatterFlag::eDiscontinuity)) != 0u) {
					write(SceneTable::eInstancePrevious, offset, move.transform);
					write(SceneTable::eInstanceStamps, u64 { move.dst } * sizeof(u32), uploads_.serial);
				}
			}

			return run(tables, submitted_);
		}

		gpu::Words frame(ref<engine::graphics::scene::GpuSceneTables> tables_) {
			auto uploads = tables_.takeUploads();
			auto words = run(uploads);
			tables_.accept(std::move(uploads));
			return words;
		}
	};
}
