#include "FlacImporter.hpp"

#include <Engine.Common/Buffer.hpp>
#include <Engine.Common/__macro.hpp>

#define DR_FLAC_IMPLEMENTATION
#include <dr_libs/dr_flac.h>

#include "AudioFileTypes.hpp"

import Engine.Common;
import Engine.Logging;
import std;

using namespace hg::engine::audio;
using namespace hg;

bool FlacImporter::canImport(cref<res::FileTypeId> typeId_, cref<::hg::fs::File> file_) const noexcept {
	return typeId_ == AudioFileType::Flac;
}

FlacImporter::descriptor_type FlacImporter::descriptor() const noexcept {
	return {};
}

FlacImporter::import_result_type FlacImporter::import(
	ref<const res::FileTypeId> typeId_,
	ref<const hg::fs::File> file_,
	mref<res::ImportDestination> destination_
) const {

	const std::filesystem::path sourcePath { file_.path() };
#if defined(_WIN32)
	const ptr<drflac> flac = drflac_open_file_w(sourcePath.c_str(), nullptr);
#else
	const ptr<drflac> flac = drflac_open_file(sourcePath.native().c_str(), nullptr);
#endif
	if (flac == nullptr) {
		IM_CORE_ERROR("Could not open file to parse flac data.");
		return import_result_type::ready(import_type {});
	}

	Buffer buffer {
		.size = flac->totalPCMFrameCount * flac->channels * sizeof(float),
		.align = 0uLL,
		.mem = malloc(flac->totalPCMFrameCount * flac->channels * sizeof(float))
	};

	u64 decodedSamples =
		drflac_read_pcm_frames_f32(flac, flac->totalPCMFrameCount, static_cast<ptr<float>>(buffer.mem));

	import_type result {
		.channels = static_cast<u8>(flac->channels),
		.format = AudioFormat::eF32,
		.samples = decodedSamples,
		.sampleRate = flac->sampleRate,
		.buffer = buffer
	};

	drflac_close(flac);

	//
	return import_result_type::ready(std::move(result));
}
