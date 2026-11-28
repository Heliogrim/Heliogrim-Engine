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
	/**
	 * @details T1a: pipeline artifacts keyed by the full disk key bytes of a `PipelineKey`. Pure format, no IO: the
	 *  caller reads and writes the bytes. Whole-file rewrite on save. Layout: magic `HGA1`, format, fingerprint, `u32`
	 *  count, then per entry `u32 keySize, key, u64 payloadSize, payload, u64 checksum`. The checksum is a `ContentHasher`
	 *  over the bytes of `keySize`, the key and the payload, so a damaged key fails it as well.
	 */
	class ArtifactStore {
	public:
		ArtifactStore() = default;

		ArtifactStore(mref<ArtifactStore> other_) noexcept;

		ArtifactStore& operator=(mref<ArtifactStore> other_) noexcept;

		/** Full key-bytes compare; the pointer stays valid for the lifetime of the store (entries are never replaced). */
		[[nodiscard]] ptr<const PipelineArtifact> find(ref<const lang::ir::PipelineKey> key_) const;

		/** An existing key keeps its first entry and the call is a no-op; otherwise adds the entry and marks the store dirty. */
		void insert(ref<const lang::ir::PipelineKey> key_, mref<PipelineArtifact> artifact_);

		[[nodiscard]] Vector<u8> serialize(ref<const ToolchainFingerprint> fingerprint_ = currentFingerprint()) const;

		/** Serialises and clears the dirty flag under one lock; empty when nothing changed. */
		[[nodiscard]] std::optional<Vector<u8>> serializeIfDirty();

		/** Never throws and never allocates from an unchecked length; a damaged file yields fewer (or no) entries. */
		[[nodiscard]] static ArtifactStore load(std::span<const u8> bytes_, ref<const ToolchainFingerprint> expected_) noexcept;

		[[nodiscard]] bool dirty() const noexcept;

		[[nodiscard]] std::size_t size() const noexcept;

	private:
		struct Entry {
			Vector<u8> key;
			PipelineArtifact artifact;
		};

		mutable concurrent::SpinMutex _lock;
		struct KeyHash {
			[[nodiscard]] std::size_t operator()(ref<const Vector<u8>> key_) const noexcept {
				lang::ir::ContentHasher hasher {};
				for (const auto byte : key_) {
					hasher.mix(byte);
				}
				return static_cast<std::size_t>(hasher.value);
			}
		};

		[[nodiscard]] Vector<u8> serializeLocked(ref<const ToolchainFingerprint> fingerprint_) const;

		/** Insertion order for the file; `_index` maps the full key bytes to the entry. */
		Vector<uptr<Entry>> _entries;
		StableUnorderedMap<Vector<u8>, const Entry*, KeyHash> _index;
		bool _dirty = false;
	};
}
