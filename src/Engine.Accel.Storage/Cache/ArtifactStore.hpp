#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Async;
import Engine.Common;
import std;
#endif

namespace hg::engine::accel {
	/** Days since the Unix epoch (system clock). */
	[[nodiscard]] u32 currentDay() noexcept;

	/** An entry is dropped on save once unused for `maxRunsUnused` runs or `maxDaysUnused` days. */
	struct RetirePolicy {
		u32 maxRunsUnused = 16uL;
		u32 maxDaysUnused = 30uL;
	};

	/**
	 * @details T1a: pipeline artifacts keyed by the full disk key bytes of a `PipelineKey`. Pure format, no IO: the
	 *  caller reads and writes the bytes. Whole-file rewrite on save. Layout: magic `HGA1`, format, fingerprint, `u32`
	 *  count, `u32 run` (the run that wrote the file), then per entry `u32 keySize, key, u64 payloadSize, payload,
	 *  u32 lastRun, u32 lastDay, u64 checksum`. The checksum is a `ContentHasher` over `keySize`, the key, the payload
	 *  and both stamps, so a damaged key or stamp fails it as well. A hit or an insert stamps the entry with the current
	 *  run and day; `load` starts the next run.
	 */
	class ArtifactStore {
	private:
		struct Entry {
			Vector<u8> key;
			PipelineArtifact artifact;

			/* stamped by the const `find` */
			mutable u32 lastRun = 0uL;
			mutable u32 lastDay = 0uL;
			bool dead = false;
		};

		struct KeyHash {
			[[nodiscard]] std::size_t operator()(ref<const Vector<u8>> key_) const noexcept {
				lang::ir::ContentHasher hasher {};
				hasher.put(std::span<const u8> { key_ });
				return static_cast<std::size_t>(hasher.value);
			}
		};

	public:
		ArtifactStore() noexcept :
			ArtifactStore(currentDay()) {}

		/** `today_` is injectable for tests. */
		explicit ArtifactStore(const u32 today_) noexcept :
			_today(today_) {}

		ArtifactStore(mref<ArtifactStore> other_) noexcept;

	public:
		ArtifactStore& operator=(mref<ArtifactStore> other_) noexcept;

	private:
		mutable concurrent::SpinMutex _lock;
		/** Insertion order for the file; `_index` maps the full key bytes to the entry. */
		Vector<uptr<Entry>> _entries;
		StableUnorderedMap<Vector<u8>, ptr<const Entry>, KeyHash> _index;
		mutable bool _dirty = false;
		u32 _run = 0uL;
		u32 _today = 0uL;

		RetirePolicy _policy {};

	public:
		/** An existing key keeps its first entry and the call is a no-op; otherwise adds the entry and marks the store dirty. */
		void insert(ref<const lang::ir::PipelineKey> key_, mref<PipelineArtifact> artifact_);

		/** Appends `artifact_` and repoints the index only while it still points at `hit_` (from `find`); otherwise a no-op. The old entry stays alive but is never serialised. */
		void replace(ref<const lang::ir::PipelineKey> key_, ptr<const PipelineArtifact> hit_, mref<PipelineArtifact> artifact_);

		/** Both limits must be positive. */
		void setPolicy(const RetirePolicy policy_) noexcept;

		/** Serialises and clears the dirty flag under one lock; empty when nothing changed. */
		[[nodiscard]] Opt<Vector<u8>> serializeIfDirty();

	public:
		/** Full key-bytes compare; the pointer stays valid for the lifetime of the store (entries are never removed). */
		[[nodiscard]] ptr<const PipelineArtifact> find(ref<const lang::ir::PipelineKey> key_) const;

		[[nodiscard]] Vector<u8> serialize(ref<const ToolchainFingerprint> fingerprint_ = currentFingerprint()) const;

		[[nodiscard]] bool dirty() const noexcept;

		[[nodiscard]] std::size_t size() const noexcept;

	public:
		/** Never throws and never allocates from an unchecked length; a damaged file yields fewer (or no) entries. */
		[[nodiscard]] static ArtifactStore load(
			const std::span<const u8> bytes_,
			ref<const ToolchainFingerprint> expected_,
			const u32 today_ = currentDay()
		) noexcept;

	private:
		[[nodiscard]] Vector<u8> serializeLocked(ref<const ToolchainFingerprint> fingerprint_) const;

		[[nodiscard]] bool retires(ref<const Entry> entry_) const noexcept;

		void stamp(ref<const Entry> entry_) const noexcept;
	};
}
