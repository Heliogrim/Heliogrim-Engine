module;

module Engine.Accel.Storage;

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import std;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	constexpr std::array<char, 4uz> magic { 'H', 'G', 'A', '1' };
	constexpr u8 knownStageMask = static_cast<u8>(StageFlagBits::eAll);
	/* Vulkan guarantees 128 bytes of push constants; 4096 is above any device limit */
	constexpr u64 maxPushConstantEnd = 4096uLL;
	constexpr u32 maxLayoutSets = 32uL;
	constexpr u32 maxLayoutBindings = 1024uL;

	[[nodiscard]] u64 checksumOf(
		const std::span<const u8> key_,
		const std::span<const u8> payload_,
		const u32 lastRun_,
		const u32 lastDay_
	) noexcept;
	[[nodiscard]] bool isAhead(const u32 now_, const u32 then_) noexcept;
	[[nodiscard]] u32 ageOf(const u32 now_, const u32 then_) noexcept;

	void writeString(ref<Vector<u8>> out_, const StringView value_);
	void writePayload(ref<Vector<u8>> out_, ref<const PipelineArtifact> artifact_);

	[[nodiscard]] bool readCount(ref<ByteReader> in_, ref<u32> count_, const u64 minElement_) noexcept;
	[[nodiscard]] bool readString(ref<ByteReader> in_, ref<String> out_);
	[[nodiscard]] bool readFlag(ref<ByteReader> in_, ref<bool> out_) noexcept;
	[[nodiscard]] bool readInterface(ref<ByteReader> in_, ref<lang::ir::InterfaceDesc> desc_);
	[[nodiscard]] bool readPayload(const std::span<const u8> payload_, ref<PipelineArtifact> out_);
	[[nodiscard]] Vector<u8> keyBytesOf(ref<const lang::ir::PipelineKey> key_);
}

u32 hg::engine::accel::currentDay() noexcept {
	using namespace std::chrono;
	return static_cast<u32>(floor<days>(system_clock::now()).time_since_epoch().count());
}

ArtifactStore::ArtifactStore(mref<ArtifactStore> other_) noexcept :
	_entries(std::move(other_._entries)),
	_index(std::move(other_._index)),
	_dirty(other_._dirty),
	_run(other_._run),
	_today(other_._today),
	_policy(other_._policy) {}

ArtifactStore& ArtifactStore::operator=(mref<ArtifactStore> other_) noexcept {
	if (this != std::addressof(other_)) {
		_entries = std::move(other_._entries);
		_index = std::move(other_._index);
		_dirty = other_._dirty;
		_run = other_._run;
		_today = other_._today;
		_policy = other_._policy;
	}

	return *this;
}

void ArtifactStore::insert(ref<const lang::ir::PipelineKey> key_, mref<PipelineArtifact> artifact_) {
	auto bytes = keyBytesOf(key_);

	auto guard = concurrent::SpinLock { _lock };
	if (_index.contains(bytes)) {
		return;
	}

	auto& entry = _entries.emplace_back(make_uptr<Entry>(bytes, std::move(artifact_)));
	_index.emplace(std::move(bytes), entry.get());
	stamp(*entry);
	_dirty = true;
}

void ArtifactStore::replace(
	ref<const lang::ir::PipelineKey> key_,
	ptr<const PipelineArtifact> hit_,
	mref<PipelineArtifact> artifact_
) {
	auto bytes = keyBytesOf(key_);

	auto guard = concurrent::SpinLock { _lock };
	const auto where = _index.find(bytes);
	if (where == _index.end() || std::addressof(where->second->artifact) != hit_) {
		return;
	}

	// shortcut: a dead entry keeps its SPIR-V until process exit, free dead entries once no handle can reach them (needs handle refcount)
	const_cast<Entry*>(where->second)->dead = true;
	_index.erase(where);
	auto& entry = _entries.emplace_back(make_uptr<Entry>(bytes, std::move(artifact_)));
	_index.emplace(std::move(bytes), entry.get());
	stamp(*entry);
	_dirty = true;
}

void ArtifactStore::setPolicy(const RetirePolicy policy_) noexcept {
	::hg::assertrt(policy_.maxRunsUnused > 0uL && policy_.maxDaysUnused > 0uL);

	auto guard = concurrent::SpinLock { _lock };
	_policy = policy_;
}

// shortcut: serialises under the spin lock, snapshot the entries and serialise outside once the store gets large
Opt<Vector<u8>> ArtifactStore::serializeIfDirty() {
	auto guard = concurrent::SpinLock { _lock };
	const auto retiring = std::ranges::any_of(_entries, [this](const auto& entry_) { return not entry_->dead && retires(*entry_); });
	if (not _dirty && not retiring) {
		return None;
	}

	auto out = serializeLocked(currentFingerprint());
	for (const auto& entry : _entries) {
		if (not entry->dead && retires(*entry)) {
			entry->dead = true;
			_index.erase(entry->key);
		}
	}

	_dirty = false;
	return out;
}

ptr<const PipelineArtifact> ArtifactStore::find(ref<const lang::ir::PipelineKey> key_) const {
	const auto bytes = keyBytesOf(key_);

	auto guard = concurrent::SpinLock { _lock };
	const auto where = _index.find(bytes);
	if (where == _index.end()) {
		return nullptr;
	}

	stamp(*where->second);
	return &where->second->artifact;
}

Vector<u8> ArtifactStore::serialize(ref<const ToolchainFingerprint> fingerprint_) const {
	auto guard = concurrent::SpinLock { _lock };
	return serializeLocked(fingerprint_);
}

bool ArtifactStore::dirty() const noexcept {
	auto guard = concurrent::SpinLock { _lock };
	return _dirty;
}

std::size_t ArtifactStore::size() const noexcept {
	auto guard = concurrent::SpinLock { _lock };
	return static_cast<std::size_t>(std::ranges::count_if(_entries, [](const auto& entry_) { return not entry_->dead; }));
}

ArtifactStore ArtifactStore::load(const std::span<const u8> bytes_, ref<const ToolchainFingerprint> expected_, const u32 today_) noexcept {
	auto store = ArtifactStore { today_ };

	try {
		auto in = ByteReader { bytes_ };
		const auto count = readCacheHeader(in, magic, expected_);
		auto run = u32 { 0uL };
		/* keySize, payloadSize, both stamps and checksum are the least an entry takes */
		if (not count.has_value() || not in.read(run) || not in.fits(*count, 4uLL + 8uLL + 8uLL + 8uLL)) {
			return store;
		}

		store._run = run + 1uL;

		for (u32 i = 0uL; i < *count; ++i) {
			auto keySize = u32 { 0uL };
			auto payloadSize = u64 { 0uLL };
			if (not in.read(keySize)) {
				break;
			}

			const auto key = in.take(keySize);
			if (not key.has_value() || not in.read(payloadSize)) {
				break;
			}

			const auto payload = in.take(payloadSize);
			auto lastRun = u32 { 0uL };
			auto lastDay = u32 { 0uL };
			auto checksum = u64 { 0uLL };
			if (not payload.has_value() || not in.read(lastRun) || not in.read(lastDay) || not in.read(checksum)) {
				break;
			}

			if (checksum != checksumOf(*key, *payload, lastRun, lastDay)) {
				continue;
			}

			auto artifact = PipelineArtifact {};
			if (not readPayload(*payload, artifact)) {
				continue;
			}

			auto keyBytes = Vector<u8> { key->begin(), key->end() };
			if (store._index.contains(keyBytes)) {
				continue;
			}

			auto& entry = store._entries.emplace_back(make_uptr<Entry>(keyBytes, std::move(artifact)));
			/* a stamp ahead of now would make the entry immortal; clamp without marking dirty */
			entry->lastRun = isAhead(store._run, lastRun) ? store._run : lastRun;
			entry->lastDay = isAhead(today_, lastDay) ? today_ : lastDay;
			store._index.emplace(std::move(keyBytes), entry.get());
		}
	} catch (...) {
		return ArtifactStore { today_ };
	}

	return store;
}

Vector<u8> ArtifactStore::serializeLocked(ref<const ToolchainFingerprint> fingerprint_) const {
	auto out = Vector<u8> {};
	writeCacheHeader(out, magic, fingerprint_);
	writeLe(out, static_cast<u32>(std::ranges::count_if(_entries, [this](const auto& entry_) { return not entry_->dead && not retires(*entry_); })));
	writeLe(out, _run);

	auto payload = Vector<u8> {};
	for (const auto& entry : _entries) {
		if (entry->dead || retires(*entry)) {
			continue;
		}

		payload.clear();
		writePayload(payload, entry->artifact);

		writeLe(out, static_cast<u32>(entry->key.size()));
		out.insert(out.end(), entry->key.begin(), entry->key.end());
		writeLe(out, static_cast<u64>(payload.size()));
		out.insert(out.end(), payload.begin(), payload.end());
		writeLe(out, entry->lastRun);
		writeLe(out, entry->lastDay);
		writeLe(out, checksumOf(entry->key, payload, entry->lastRun, entry->lastDay));
	}

	return out;
}

bool ArtifactStore::retires(ref<const Entry> entry_) const noexcept {
	return ageOf(_run, entry_.lastRun) >= _policy.maxRunsUnused || ageOf(_today, entry_.lastDay) >= _policy.maxDaysUnused;
}

void ArtifactStore::stamp(ref<const Entry> entry_) const noexcept {
	if (entry_.lastRun != _run || entry_.lastDay != _today) {
		entry_.lastRun = _run;
		entry_.lastDay = _today;
		_dirty = true;
	}
}

/**/

namespace {
	/* keySize, key and payload, so a damaged key fails the entry */
	[[nodiscard]] u64 checksumOf(
		const std::span<const u8> key_,
		const std::span<const u8> payload_,
		const u32 lastRun_,
		const u32 lastDay_
	) noexcept {
		auto hasher = lang::ir::ContentHasher {};
		hasher.put(static_cast<u32>(key_.size()));
		hasher.put(key_);
		hasher.put(payload_);
		hasher.put(lastRun_);
		hasher.put(lastDay_);
		return hasher.value;
	}

	/* wrap-safe: a stamp ahead of `now_` (clock skew) counts as age 0 */
	[[nodiscard]] bool isAhead(const u32 now_, const u32 then_) noexcept {
		return now_ - then_ > 0x7FFFFFFFuL;
	}

	[[nodiscard]] u32 ageOf(const u32 now_, const u32 then_) noexcept {
		return isAhead(now_, then_) ? 0uL : now_ - then_;
	}

	/**/

	// payload writer

	void writeString(ref<Vector<u8>> out_, const StringView value_) {
		writeLe(out_, static_cast<u32>(value_.size()));
		for (const auto ch : value_) {
			out_.push_back(static_cast<u8>(ch));
		}
	}

	void writePayload(ref<Vector<u8>> out_, ref<const PipelineArtifact> artifact_) {
		writeLe(out_, static_cast<u32>(artifact_.stages.size()));
		for (const auto& words : artifact_.stages) {
			writeLe(out_, static_cast<u32>(words.size()));
			for (const auto word : words) {
				writeLe(out_, word);
			}
		}

		writeLe(out_, static_cast<u32>(artifact_.flags.size()));
		for (const auto flag : artifact_.flags) {
			writeLe(out_, flag);
		}

		writeLe(out_, artifact_.kind);

		writeLe(out_, static_cast<u32>(artifact_.layout.size()));
		for (const auto& entry : artifact_.layout) {
			writeString(out_, entry.id);
			writeLe(out_, entry.set);
			writeLe(out_, entry.binding);
			writeLe(out_, entry.type);
			writeLe(out_, entry.count);
		}

		writeLe(out_, static_cast<u32>(artifact_.constants.size()));
		for (const auto& range : artifact_.constants) {
			writeLe(out_, range.stages.unwrap);
			writeLe(out_, range.offset);
			writeLe(out_, range.size);
		}

		writeLe(out_, static_cast<u32>(artifact_.interfaces.size()));
		for (const auto& desc : artifact_.interfaces) {
			writeLe(out_, desc.stage);
			writeLe(out_, static_cast<u32>(desc.entries.size()));
			for (const auto& entry : desc.entries) {
				writeString(out_, entry.id);
				writeLe(out_, entry.type.index);
				writeLe(out_, entry.mode);
				writeLe(out_, entry.cls);
				writeLe(out_, static_cast<u8>(entry.implicit));
				writeLe(out_, static_cast<u8>(entry.input));
				writeLe(out_, static_cast<u8>(entry.arrayed));
				writeString(out_, entry.typeName);
				writeLe(out_, static_cast<u8>(entry.patch));
				writeLe(out_, entry.access);
			}

			for (const auto size : desc.workgroupSize) {
				writeLe(out_, size);
			}

			writeLe(out_, static_cast<u32>(desc.specConstantIds.size()));
			for (const auto& id : desc.specConstantIds) {
				writeString(out_, id);
			}

			writeLe(out_, static_cast<u32>(desc.subgroupOperations.size()));
			for (const auto& name : desc.subgroupOperations) {
				writeString(out_, name);
			}
			writeLe(out_, static_cast<u8>(desc.maximalReconvergence));
		}

		writeLe(out_, artifact_.vertexInput.stride);
		writeLe(out_, artifact_.vertexInput.rate);
		writeLe(out_, static_cast<u32>(artifact_.vertexInput.attributes.size()));
		for (const auto& attribute : artifact_.vertexInput.attributes) {
			writeString(out_, attribute.id);
			writeLe(out_, attribute.location);
			writeLe(out_, attribute.offset);
			writeLe(out_, attribute.format);
		}

		writeLe(out_, static_cast<u32>(artifact_.specConstants.size()));
		for (const auto& record : artifact_.specConstants) {
			writeString(out_, record.id);
			writeLe(out_, record.constantId);
		}
	}

	/**/

	// payload reader: every count is checked against the remaining bytes before it sizes anything

	[[nodiscard]] bool readCount(ref<ByteReader> in_, ref<u32> count_, const u64 minElement_) noexcept {
		return in_.read(count_) && in_.fits(count_, minElement_);
	}

	[[nodiscard]] bool readString(ref<ByteReader> in_, ref<String> out_) {
		auto size = u32 { 0uL };
		if (not in_.read(size)) {
			return false;
		}

		const auto bytes = in_.take(size);
		if (not bytes.has_value()) {
			return false;
		}

		out_.assign(reinterpret_cast<const char*>(bytes->data()), bytes->size());
		return true;
	}

	[[nodiscard]] bool readFlag(ref<ByteReader> in_, ref<bool> out_) noexcept {
		u8 value = u8 {};
		out_ = value != u8 {};
		if (not in_.read(value) || value > u8 { 1 }) {
			return false;
		}

		out_ = value != u8 {};
		return true;
	}

	[[nodiscard]] bool readInterface(ref<ByteReader> in_, ref<lang::ir::InterfaceDesc> desc_) {
		using namespace lang::ir;

		if (not in_.read(desc_.stage) || desc_.stage > EntryKind::eCompute) {
			return false;
		}

		/* id, type, mode, cls, 3 flags, typeName, patch, access */
		auto count = u32 { 0uL };
		if (not readCount(in_, count, 4uLL + 4uLL + 5uLL + 4uLL + 2uLL)) {
			return false;
		}

		desc_.entries.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			auto entry = InterfaceEntry {};
			if (not readString(in_, entry.id) || not in_.read(entry.type.index) || not in_.read(entry.mode) ||
				not in_.read(entry.cls) || not readFlag(in_, entry.implicit) || not readFlag(in_, entry.input) ||
				not readFlag(in_, entry.arrayed) || not readString(in_, entry.typeName) || not readFlag(in_, entry.patch) ||
				not in_.read(entry.access)) {
				return false;
			}

			if (entry.mode > BindMode::eBind || entry.cls > BindClass::eWorkgroup || entry.access > StorageAccess::eReadWrite) {
				return false;
			}

			desc_.entries.push_back(std::move(entry));
		}

		for (auto& size : desc_.workgroupSize) {
			if (not in_.read(size)) {
				return false;
			}
		}

		if (not readCount(in_, count, 4uLL)) {
			return false;
		}

		desc_.specConstantIds.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			if (not readString(in_, desc_.specConstantIds.emplace_back())) {
				return false;
			}
		}

		if (not readCount(in_, count, 4uLL)) {
			return false;
		}

		desc_.subgroupOperations.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			if (not readString(in_, desc_.subgroupOperations.emplace_back())) {
				return false;
			}
		}

		return readFlag(in_, desc_.maximalReconvergence);
	}

	/** True when the payload decodes completely and nothing is left over. */
	[[nodiscard]] bool readPayload(const std::span<const u8> payload_, ref<PipelineArtifact> out_) {
		auto in = ByteReader { payload_ };
		auto count = u32 { 0uL };

		if (not readCount(in, count, 4uLL)) {
			return false;
		}

		out_.stages.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			auto words = u32 { 0uL };
			if (not readCount(in, words, 4uLL)) {
				return false;
			}

			const auto bytes = in.take(static_cast<u64>(words) * 4uLL);
			if (not bytes.has_value()) {
				return false;
			}

			auto& stage = out_.stages.emplace_back(words);
			if (words > 0uL) {
				std::memcpy(stage.data(), bytes->data(), bytes->size());
			}
		}

		if (not readCount(in, count, 1uLL)) {
			return false;
		}

		out_.flags.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			auto& flag = out_.flags.emplace_back();
			if (not in.read(flag)) {
				return false;
			}

			const auto value = static_cast<u8>(flag);
			if (std::popcount(value) != 1 || (value & ~knownStageMask) != 0) {
				return false;
			}
		}

		if (out_.flags.size() != out_.stages.size()) {
			return false;
		}

		if (not in.read(out_.kind) || out_.kind > PipelineKind::eWorkGraph) {
			return false;
		}

		/* id, set, binding, type, count */
		if (not readCount(in, count, 4uLL + 4uLL + 4uLL + 4uLL + 4uLL)) {
			return false;
		}

		out_.layout.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			auto& entry = out_.layout.emplace_back();
			if (not readString(in, entry.id) || not in.read(entry.set) || not in.read(entry.binding) || not in.read(entry.type) ||
				not in.read(entry.count)) {
				return false;
			}

			if (entry.set >= maxLayoutSets || entry.binding >= maxLayoutBindings || entry.type > BindType::eStorageImage ||
				entry.count > lang::ir::maxLayoutDescriptorCount) {
				return false;
			}
		}

		if (not readCount(in, count, 1uLL + 4uLL + 4uLL)) {
			return false;
		}

		out_.constants.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			auto range = PushConstant {};
			u8 stages = u8 {};
			if (not in.read(stages) || not in.read(range.offset) || not in.read(range.size)) {
				return false;
			}

			if (stages == u8 {} || (stages & ~knownStageMask) != 0 ||
				static_cast<u64>(range.offset) + static_cast<u64>(range.size) > maxPushConstantEnd) {
				return false;
			}

			range.stages = StageFlags { stages };
			out_.constants.push_back(range);
		}

		/* stage, entry count, workgroup size, spec count, subgroup count, reconvergence flag;
		 * the writer emits at most one interface per stage */
		if (not readCount(in, count, 1uLL + 4uLL + 12uLL + 4uLL + 4uLL + 1uLL) || count > out_.stages.size()) {
			return false;
		}

		out_.interfaces.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			if (not readInterface(in, out_.interfaces.emplace_back())) {
				return false;
			}
		}

		if (not in.read(out_.vertexInput.stride) || not in.read(out_.vertexInput.rate)) {
			return false;
		}

		/* id, location, offset, format */
		if (not readCount(in, count, 16uLL) || count > maxVertexAttributes) {
			return false;
		}

		out_.vertexInput.attributes.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			auto& attribute = out_.vertexInput.attributes.emplace_back();
			if (not readString(in, attribute.id) || not in.read(attribute.location) || not in.read(attribute.offset) ||
				not in.read(attribute.format)) {
				return false;
			}
		}

		/* id, constantId */
		if (not readCount(in, count, 8uLL)) {
			return false;
		}

		out_.specConstants.reserve(count);
		for (u32 i = 0uL; i < count; ++i) {
			auto& record = out_.specConstants.emplace_back();
			if (not readString(in, record.id) || not in.read(record.constantId)) {
				return false;
			}
		}

		return in.remaining() == 0uz && isValidArtifact(out_);
	}

	[[nodiscard]] Vector<u8> keyBytesOf(ref<const lang::ir::PipelineKey> key_) {
		auto bytes = Vector<u8> {};
		writeKeyBytes(key_, bytes);
		return bytes;
	}
}
