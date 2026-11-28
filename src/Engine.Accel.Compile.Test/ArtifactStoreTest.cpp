#include "pch.h"

/**/

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel;
using namespace hg;

namespace AccelCompile {
	namespace {
		[[nodiscard]] PipelineKey keyOf(const u64 mod_) {
			PipelineKey key {};
			key.stages.push_back({ mod_, 2uLL, 3uLL });
			key.stages.push_back({ mod_ + 1uLL, 0uLL, 0uLL });
			key.follows = 1uLL;
			return key;
		}

		[[nodiscard]] PipelineArtifact artifactOf(const u32 seed_) {
			PipelineArtifact artifact {};
			artifact.stages.push_back({ 0x07230203uL, seed_, 3uL });
			artifact.stages.push_back({ seed_ });
			artifact.flags = { StageFlagBits::eVertex, StageFlagBits::eFragment };
			artifact.layout.push_back({ "albedo", 1uL, seed_, BindType::eTexture });
			artifact.constants.push_back({ StageFlags { StageFlagBits::eVertex }, 0uL, 16uL });

			InterfaceDesc desc {};
			desc.stage = EntryKind::eFragment;
			InterfaceEntry entry {};
			entry.id = "color";
			entry.type.index = 4uL;
			entry.cls = BindClass::eTexture;
			entry.input = false;
			entry.typeName = "vec4";
			desc.entries.push_back(std::move(entry));
			desc.specConstantIds = { "quality" };
			artifact.interfaces.push_back(std::move(desc));
			return artifact;
		}

		[[nodiscard]] Vector<u8> emptyFile() {
			return ArtifactStore {}.serialize();
		}

		/* header, then `count` in its last four bytes */
		void setCount(ref<Vector<u8>> bytes_, const u32 count_) {
			std::memcpy(bytes_.data() + cacheHeaderSize - 4uz, &count_, sizeof(count_));
		}

		template <typename Type_>
		void append(ref<Vector<u8>> bytes_, const Type_ value_) {
			writeLe(bytes_, value_);
		}

		/* serialised store with one entry: key bytes and payload located by walking the layout */
		struct EntryView {
			std::size_t payloadAt;
			std::size_t payloadSize;
			std::size_t checksumAt;
		};

		[[nodiscard]] EntryView firstEntry(ref<const Vector<u8>> bytes_) {
			std::size_t at = cacheHeaderSize;
			u32 keySize = 0uL;
			std::memcpy(&keySize, bytes_.data() + at, 4uz);
			at += 4uz + keySize;
			u64 payloadSize = 0uLL;
			std::memcpy(&payloadSize, bytes_.data() + at, 8uz);
			at += 8uz;
			return { at, static_cast<std::size_t>(payloadSize), at + static_cast<std::size_t>(payloadSize) };
		}

		[[nodiscard]] Vector<u8> payloadOf(ref<const PipelineArtifact> artifact_) {
			ArtifactStore store {};
			store.insert(keyOf(1uLL), PipelineArtifact { artifact_ });
			const auto bytes = store.serialize();
			const auto view = firstEntry(bytes);
			return { bytes.begin() + view.payloadAt, bytes.begin() + view.payloadAt + view.payloadSize };
		}

		/* `u32 keySize, key, u64 payloadSize, payload, u64 checksum` over keySize, key and payload */
		[[nodiscard]] Vector<u8> entryOf(const u64 mod_, ref<const Vector<u8>> payload_) {
			Vector<u8> key {};
			writeKeyBytes(keyOf(mod_), key);

			Vector<u8> out {};
			append(out, static_cast<u32>(key.size()));
			out.insert(out.end(), key.begin(), key.end());
			append(out, static_cast<u64>(payload_.size()));
			out.insert(out.end(), payload_.begin(), payload_.end());

			ContentHasher hasher {};
			hasher.put(static_cast<u32>(key.size()));
			for (const auto byte : key) {
				hasher.mix(byte);
			}
			for (const auto byte : payload_) {
				hasher.mix(byte);
			}
			append(out, hasher.value);
			return out;
		}

		[[nodiscard]] Vector<u8> fileOfEntries(const std::span<const Vector<u8>> entries_) {
			auto bytes = emptyFile();
			setCount(bytes, static_cast<u32>(entries_.size()));
			for (const auto& entry : entries_) {
				bytes.insert(bytes.end(), entry.begin(), entry.end());
			}
			return bytes;
		}

		/* entries 10 and 30 are valid, entry 2 (key 20) carries the hostile payload */
		[[nodiscard]] ArtifactStore loadWithMiddle(ref<const Vector<u8>> hostile_) {
			const std::array<Vector<u8>, 3> entries {
				entryOf(10uLL, payloadOf(artifactOf(1uL))),
				entryOf(20uLL, hostile_),
				entryOf(30uLL, payloadOf(artifactOf(3uL)))
			};
			return ArtifactStore::load(fileOfEntries(entries), currentFingerprint());
		}

		void expectMiddleRejected(ref<const Vector<u8>> hostile_) {
			const auto loaded = loadWithMiddle(hostile_);
			EXPECT_EQ(loaded.size(), 2uz);
			EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
			EXPECT_EQ(loaded.find(keyOf(20uLL)), nullptr);
			EXPECT_NE(loaded.find(keyOf(30uLL)), nullptr);
		}

		[[nodiscard]] Vector<u8> fileOf(const std::span<const u32> mods_) {
			ArtifactStore store {};
			for (const auto mod : mods_) {
				store.insert(keyOf(mod), artifactOf(mod));
			}
			return store.serialize();
		}
	}

	TEST(ArtifactStore, RoundTrip) {
		ArtifactStore store {};
		store.insert(keyOf(10uLL), artifactOf(1uL));
		store.insert(keyOf(20uLL), artifactOf(2uL));
		EXPECT_TRUE(store.dirty());

		const auto bytes = store.serialize();
		const auto loaded = ArtifactStore::load(bytes, currentFingerprint());

		EXPECT_FALSE(loaded.dirty());
		ASSERT_EQ(loaded.size(), 2uz);
		EXPECT_EQ(loaded.serialize(), bytes);

		const auto found = loaded.find(keyOf(20uLL));
		ASSERT_NE(found, nullptr);
		EXPECT_EQ(found->stages, artifactOf(2uL).stages);
		EXPECT_EQ(found->layout.front().id, "albedo");
		EXPECT_EQ(found->layout.front().binding, 2uL);
		EXPECT_EQ(found->constants.front().size, 16uL);
		EXPECT_EQ(found->interfaces, artifactOf(2uL).interfaces);
		EXPECT_EQ(loaded.find(keyOf(30uLL)), nullptr);
	}

	TEST(ArtifactStore, EmptyAndTruncatedLoadEmpty) {
		const auto fp = currentFingerprint();
		const auto full = fileOf(std::array<u32, 1> { 10uL });

		EXPECT_EQ(ArtifactStore::load({}, fp).size(), 0uz);
		EXPECT_EQ(ArtifactStore::load(std::span<const u8> { full }.first(3uz), fp).size(), 0uz);
		EXPECT_EQ(ArtifactStore::load(std::span<const u8> { full }.first(cacheHeaderSize - 1uz), fp).size(), 0uz);
	}

	TEST(ArtifactStore, CountBeyondFileRejectedWithoutAllocation) {
		/* the bytes after the header form one valid entry: only the count guard keeps the file out */
		auto bytes = fileOf(std::array<u32, 1> { 10uL });
		setCount(bytes, 0xFFFFFFFFuL);

		EXPECT_EQ(ArtifactStore::load(bytes, currentFingerprint()).size(), 0uz);
	}

	TEST(ArtifactStore, PayloadSizePastEofDropsRest) {
		auto bytes = fileOf(std::array<u32, 3> { 10uL, 20uL, 30uL });
		/* first entry survives; the second claims a payload past the end of the file */
		const auto first = firstEntry(bytes);
		const auto secondAt = first.checksumAt + 8uz;
		u32 keySize = 0uL;
		std::memcpy(&keySize, bytes.data() + secondAt, 4uz);
		const u64 huge = 0xFFFFFFFFFFFFFFF0uLL;
		std::memcpy(bytes.data() + secondAt + 4uz + keySize, &huge, sizeof(huge));

		const auto loaded = ArtifactStore::load(bytes, currentFingerprint());
		EXPECT_EQ(loaded.size(), 1uz);
		EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
	}

	TEST(ArtifactStore, BadChecksumDropsOnlyThatEntry) {
		auto bytes = fileOf(std::array<u32, 3> { 10uL, 20uL, 30uL });
		const auto first = firstEntry(bytes);
		const auto secondAt = first.checksumAt + 8uz;
		u32 keySize = 0uL;
		std::memcpy(&keySize, bytes.data() + secondAt, 4uz);
		/* flip one payload byte of the second entry */
		bytes[secondAt + 4uz + keySize + 8uz] ^= u8 { 0xFF };

		const auto loaded = ArtifactStore::load(bytes, currentFingerprint());
		EXPECT_EQ(loaded.size(), 2uz);
		EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
		EXPECT_EQ(loaded.find(keyOf(20uLL)), nullptr);
		EXPECT_NE(loaded.find(keyOf(30uLL)), nullptr);
	}

	TEST(ArtifactStore, FingerprintMismatchDropsAll) {
		const auto bytes = fileOf(std::array<u32, 2> { 10uL, 20uL });
		auto other = currentFingerprint();
		other.accel += 1uL;

		EXPECT_EQ(ArtifactStore::load(bytes, other).size(), 0uz);
		EXPECT_EQ(ArtifactStore::load(bytes, currentFingerprint()).size(), 2uz);
	}

	TEST(ArtifactStore, KeyCompareRejectsHashTwin) {
		/* the store compares the full key bytes, never a hash: a different key must miss whatever it hashes to */
		ArtifactStore store {};
		store.insert(keyOf(10uLL), artifactOf(1uL));

		auto twin = keyOf(10uLL);
		twin.stages.back().toggles = 99uLL;
		EXPECT_EQ(store.find(twin), nullptr);
		EXPECT_NE(store.find(keyOf(10uLL)), nullptr);
	}

	TEST(ArtifactStore, MalformedPayloadDropsEntry) {
		/* the first stage claims 0xFFFFFFFF words in a 4-byte tail */
		Vector<u8> payload {};
		append(payload, 1uL);
		append(payload, 0xFFFFFFFFuL);
		expectMiddleRejected(payload);
	}

	TEST(ArtifactStore, HugeInnerCountRejected) {
		auto payload = payloadOf(artifactOf(2uL));
		const u32 huge = 0xFFFFFFFFuL;
		std::memcpy(payload.data(), &huge, sizeof(huge));
		expectMiddleRejected(payload);
	}

	TEST(ArtifactStore, TrailingBytesRejected) {
		auto payload = payloadOf(artifactOf(2uL));
		payload.push_back(u8 { 0 });
		expectMiddleRejected(payload);
	}

	TEST(ArtifactStore, OutOfRangeStageFlagRejected) {
		for (const u8 bad : { u8 { 0x40 }, u8 { 0x00 }, u8 { 0x03 } }) {
			auto artifact = artifactOf(2uL);
			artifact.flags.front() = static_cast<StageFlagBits>(bad);
			expectMiddleRejected(payloadOf(artifact));
		}
	}

	TEST(ArtifactStore, OutOfRangeEnumRejected) {
		auto artifact = artifactOf(2uL);
		artifact.layout.front().type = static_cast<BindType>(0xFFuL);
		expectMiddleRejected(payloadOf(artifact));
	}

	TEST(ArtifactStore, FlagsStagesSizeMismatchRejected) {
		auto artifact = artifactOf(2uL);
		artifact.flags.pop_back();
		expectMiddleRejected(payloadOf(artifact));
	}

	TEST(ArtifactStore, MoreInterfacesThanStagesRejected) {
		auto artifact = artifactOf(2uL);
		artifact.interfaces.resize(3uz, artifact.interfaces.front());
		expectMiddleRejected(payloadOf(artifact));
	}

	TEST(ArtifactStore, PushConstantGapsRejected) {
		auto noStages = artifactOf(2uL);
		noStages.constants.front().stages = StageFlags {};
		expectMiddleRejected(payloadOf(noStages));

		auto unknownStage = artifactOf(2uL);
		unknownStage.constants.front().stages = StageFlags { static_cast<StageFlagBits>(0x80) };
		expectMiddleRejected(payloadOf(unknownStage));

		auto wrapped = artifactOf(2uL);
		wrapped.constants.front().offset = 0xFFFFFFF0uL;
		wrapped.constants.front().size = 0x20uL;
		expectMiddleRejected(payloadOf(wrapped));
	}

	TEST(ArtifactStore, LayoutSetAndBindingBoundsRejected) {
		auto set = artifactOf(2uL);
		set.layout.front().set = 32uL;
		expectMiddleRejected(payloadOf(set));

		auto binding = artifactOf(2uL);
		binding.layout.front().binding = 1024uL;
		expectMiddleRejected(payloadOf(binding));
	}

	TEST(ArtifactStore, DuplicateKeyKeepsFirst) {
		const std::array<Vector<u8>, 3> entries {
			entryOf(10uLL, payloadOf(artifactOf(1uL))),
			entryOf(10uLL, payloadOf(artifactOf(2uL))),
			entryOf(30uLL, payloadOf(artifactOf(3uL)))
		};
		const auto loaded = ArtifactStore::load(fileOfEntries(entries), currentFingerprint());

		ASSERT_EQ(loaded.size(), 2uz);
		EXPECT_EQ(loaded.find(keyOf(10uLL))->layout.front().binding, 1uL);
	}

	TEST(ArtifactStore, KeySizePastEofDropsRest) {
		auto bytes = fileOf(std::array<u32, 3> { 10uL, 20uL, 30uL });
		const auto secondAt = firstEntry(bytes).checksumAt + 8uz;
		const u32 huge = 0xFFFFFFFFuL;
		std::memcpy(bytes.data() + secondAt, &huge, sizeof(huge));

		const auto loaded = ArtifactStore::load(bytes, currentFingerprint());
		EXPECT_EQ(loaded.size(), 1uz);
		EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
	}

	TEST(ArtifactStore, FlippedKeyBitFailsChecksum) {
		auto bytes = fileOf(std::array<u32, 3> { 10uL, 20uL, 30uL });
		const auto secondAt = firstEntry(bytes).checksumAt + 8uz;
		bytes[secondAt + 4uz] ^= u8 { 0x01 };

		const auto loaded = ArtifactStore::load(bytes, currentFingerprint());
		EXPECT_EQ(loaded.size(), 2uz);
		EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
		EXPECT_NE(loaded.find(keyOf(30uLL)), nullptr);
	}

	TEST(ArtifactStore, InsertExistingKeyKeepsFirstAndPointer) {
		ArtifactStore store {};
		store.insert(keyOf(10uLL), artifactOf(1uL));
		const auto* first = store.find(keyOf(10uLL));
		store.insert(keyOf(10uLL), artifactOf(2uL));
		for (u64 mod = 100uLL; mod < 164uLL; ++mod) {
			store.insert(keyOf(mod), artifactOf(3uL));
		}

		EXPECT_EQ(store.size(), 65uz);
		EXPECT_EQ(store.find(keyOf(10uLL)), first);
		EXPECT_EQ(first->layout.front().binding, 1uL);
	}

	TEST(ArtifactStore, SerializeIfDirtyClearsFlag) {
		ArtifactStore store {};
		EXPECT_FALSE(store.serializeIfDirty().has_value());

		store.insert(keyOf(10uLL), artifactOf(1uL));
		const auto bytes = store.serializeIfDirty();
		ASSERT_TRUE(bytes.has_value());
		EXPECT_EQ(*bytes, store.serialize());
		EXPECT_FALSE(store.dirty());
		EXPECT_FALSE(store.serializeIfDirty().has_value());
	}

	TEST(ArtifactStore, MoveAssignmentAndCustomFingerprint) {
		auto fp = currentFingerprint();
		fp.accel += 7uL;

		ArtifactStore source {};
		source.insert(keyOf(10uLL), artifactOf(1uL));
		const auto bytes = source.serialize(fp);

		ArtifactStore target {};
		target = ArtifactStore::load(bytes, fp);
		EXPECT_EQ(target.size(), 1uz);
		EXPECT_EQ(ArtifactStore::load(bytes, currentFingerprint()).size(), 0uz);
	}
}
