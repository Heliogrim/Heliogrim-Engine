#include "Audio.hpp"

#include <Engine.Common/__macro.hpp>

#include "Importer/AudioFileTypes.hpp"
#include "Importer/FlacImporter.hpp"
#include "Importer/VorbisImporter.hpp"
#include "Importer/WavImporter.hpp"

#ifdef WIN32
import Support.Audio.Win32;
#endif

import Engine.Asserts;
import Engine.Common;
import Engine.Config;
import Engine.Core;
import Engine.Resource;

using namespace hg::engine;
using namespace hg;

constinit std::atomic<ptr<engine::Audio>> engine::Audio::_moduleSlot { nullptr };
static_assert(engine::core::ModuleSlotAccess::published<engine::Audio>);

Audio::Audio(ref<Engine> engine_) noexcept :
	CoreModule(engine_) {}

Audio::~Audio() noexcept = default;

ref<audio::AudioOutput> Audio::output() noexcept {
	::hg::assertrt(_output != nullptr);
	return *_output;
}

void Audio::setup() {
	registerImporter();

#ifdef WIN32
	auto device = audio::makeWasapiDevice();
#else
	uptr<audio::OutputDevice> device {};
#endif
	_output = make_uptr<audio::AudioOutput>(_engine->getConfig(), std::move(device));
}

// opens the real audio device, so automated tests must not start an Audio module
void Audio::start() {
	_output->start();
}

void Audio::stop() {
	_output->stop();
}

void Audio::destroy() {
	_output.reset();
	unregisterImporter();
}

void Audio::registerImporter() {

	auto manager { ResourceManager::get() };

	//
	manager->importer().registerImporter(audio::AudioFileType::Flac, make_sptr<audio::FlacImporter>());
	manager->importer().registerImporter(audio::AudioFileType::Ogg, make_sptr<audio::VorbisImporter>());
	manager->importer().registerImporter(audio::AudioFileType::Wav, make_sptr<audio::WavImporter>());
}

void Audio::unregisterImporter() {

	auto manager { ResourceManager::get() };

	/**/
	manager->importer().unregisterImporter(audio::AudioFileType::Flac);
	manager->importer().unregisterImporter(audio::AudioFileType::Ogg);
	manager->importer().unregisterImporter(audio::AudioFileType::Wav);
}
