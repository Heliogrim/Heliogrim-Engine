#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ExecutorGpu.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::test::gpu {
	/**
	 * Declares the passes of one take: copy and fill of grown buffers, then the dirty runs.
	 * Two passes, as neither transfer command records a barrier. The uploads must outlive the execution.
	 */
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
