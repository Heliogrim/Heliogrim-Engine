#include "VorbisImporter.hpp"

#include <Engine.Common/__macro.hpp>

#include <cstdlib>
#include <cstring>
#include <vorbis/vorbisfile.h>

#include "AudioFileTypes.hpp"

import Engine.Common;
import Engine.Logging;
import std;

using namespace hg::engine::audio;
using namespace hg;

bool VorbisImporter::canImport(cref<res::FileTypeId> typeId_, cref<::hg::fs::File> file_) const noexcept {
	return typeId_ == AudioFileType::Ogg;
}

VorbisImporter::descriptor_type VorbisImporter::descriptor() const noexcept {
	return {};
}

VorbisImporter::import_result_type VorbisImporter::import(
	ref<const res::FileTypeId> typeId_,
	ref<const hg::fs::File> file_,
	mref<res::ImportDestination> destination_
) const {

	const std::filesystem::path sourcePath { file_.path() };
	std::ifstream ifs { sourcePath, std::ios::in | std::ios::binary };
	if (not ifs) {
		IM_CORE_ERROR("Could not open file to parse vorbis data.");
		return import_result_type::ready(import_type {});
	}

	Vector<char> encoded { std::istreambuf_iterator<char> { ifs }, std::istreambuf_iterator<char> {} };

	struct MemSrc {
		ptr<const char> data;
		size_t size;
		size_t pos;
	} src { encoded.data(), encoded.size(), 0uz };

	const ov_callbacks callbacks {
		.read_func = [](ptr<void> dst_, size_t size_, size_t nmemb_, ptr<void> src_) -> size_t {
			auto& s = *static_cast<ptr<MemSrc>>(src_);
			const auto n = std::min(size_ * nmemb_, s.size - s.pos);
			std::memcpy(dst_, s.data + s.pos, n);
			s.pos += n;
			return size_ != 0 ? n / size_ : 0;
		},
		.seek_func = [](ptr<void> src_, ogg_int64_t off_, int whence_) -> int {
			auto& s = *static_cast<ptr<MemSrc>>(src_);
			const auto base = whence_ == SEEK_SET
				? 0
				: (whence_ == SEEK_CUR ? static_cast<ogg_int64_t>(s.pos) : static_cast<ogg_int64_t>(s.size));
			const auto next = base + off_;
			if (next < 0 || next > static_cast<ogg_int64_t>(s.size)) {
				return -1;
			}

			s.pos = static_cast<size_t>(next);
			return 0;
		},
		.close_func = nullptr,
		.tell_func = [](ptr<void> src_) -> long { return static_cast<long>(static_cast<ptr<MemSrc>>(src_)->pos); }
	};

	OggVorbis_File vf;
	if (ov_open_callbacks(&src, &vf, nullptr, 0, callbacks) < 0) {
		IM_CORE_ERROR("Could not open file to parse vorbis data.");
		return import_result_type::ready(import_type {});
	}

	auto& info = *vf.vi;
	const u64 samples = ov_pcm_total(&vf, -1);

	Buffer buffer {
		.size = samples * info.channels * sizeof(float),
		.align = 0uLL,
		.mem = malloc(samples * info.channels * sizeof(float))
	};

	bool eof = false;
	int cs = 0;
	char chunk[4096];
	u64 dstOffset = 0;

	while (!eof) {

		auto read = ov_read(&vf, chunk, sizeof(chunk), 0, 2, 1, &cs);

		if (read == 0) {
			eof = true;

		} else if (read < 0) {
			if (read == OV_EBADLINK) {
				throw std::runtime_error("Corrupt bitstream section while reading vorbis file.");
			}

			// .. any other error, might not be problematic
		} else {
			std::memcpy(
				&(static_cast<ptr<char>>(buffer.mem)[dstOffset]),
				chunk,
				read
			);

			dstOffset += read;
		}
	}

	import_type result {
		.channels = static_cast<u8>(info.channels),
		.format = AudioFormat::eF32,
		.samples = samples,
		.sampleRate = static_cast<u64>(info.rate),
		.buffer = buffer
	};

	ov_clear(&vf);

	//
	return import_result_type::ready(std::move(result));
}
