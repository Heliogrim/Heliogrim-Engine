#include "WavImporter.hpp"

#include <Engine.Common/Buffer.hpp>
#include <Engine.Common/__macro.hpp>

#define DR_WAV_IMPLEMENTATION
#include <dr_libs/dr_wav.h>

#include "AudioFileTypes.hpp"

import Engine.Common;
import Engine.Logging;
import std;

using namespace hg::engine::audio;
using namespace hg;

bool WavImporter::canImport(cref<res::FileTypeId> typeId_, cref<::hg::fs::File> file_) const noexcept {
	return typeId_ == AudioFileType::Wav;
}

WavImporter::descriptor_type WavImporter::descriptor() const noexcept {
	return {};
}

WavImporter::import_result_type WavImporter::import(
	ref<const res::FileTypeId> typeId_,
	ref<const hg::fs::File> file_,
	mref<res::ImportDestination> destination_
) const {

	const std::filesystem::path sourcePath { file_.path() };
	drwav wav;
#if defined(_WIN32)
	const bool opened = drwav_init_file_w(&wav, sourcePath.c_str(), nullptr);
#else
	const bool opened = drwav_init_file(&wav, sourcePath.native().c_str(), nullptr);
#endif
	if (!opened) {
		IM_CORE_ERROR("Could not open file to parse wav data.");
		return import_result_type::ready(import_type {});
	}

	Buffer buffer {
		.size = wav.totalPCMFrameCount * wav.channels * sizeof(float),
		.align = 0uLL,
		.mem = malloc(wav.totalPCMFrameCount * wav.channels * sizeof(float))
	};

	u64 decodedSamples = drwav_read_pcm_frames_f32(&wav, wav.totalPCMFrameCount, static_cast<ptr<float>>(buffer.mem));

	import_type result {
		.channels = static_cast<u8>(wav.channels),
		.format = AudioFormat::eF32,
		.samples = decodedSamples,
		.sampleRate = wav.sampleRate,
		.buffer = buffer
	};

	drwav_uninit(&wav);

	//
	return import_result_type::ready(std::move(result));
}
