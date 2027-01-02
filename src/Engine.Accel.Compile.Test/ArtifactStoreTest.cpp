#include "pch.h"

/**/

import Engine.Accel.Compile;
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
			auto key = PipelineKey {};
			key.stages.push_back({ mod_, 2uLL, 3uLL });
			key.stages.push_back({ mod_ + 1uLL, 0uLL, 0uLL });
			key.follows = 1uLL;
			return key;
		}

		[[nodiscard]] InterfaceEntry bindEntry(String id_, const BindClass cls_, const bool input_) {
			auto entry = InterfaceEntry {};
			entry.id = std::move(id_);
			entry.mode = BindMode::eBind;
			entry.cls = cls_;
			entry.input = input_;
			entry.typeName = "buffer";
			return entry;
		}

		/* vertex + fragment; `seed_` is the second word of the first stage */
		[[nodiscard]] PipelineArtifact artifactOf(const u32 seed_) {
			auto artifact = PipelineArtifact {};
			/* header, then one OpEntryPoint (4 words) with execution model 0 (vertex) / 4 (fragment) */
			artifact.stages.push_back({ spirvMagic, seed_, 3uL, 0uL, 0uL, (4uL << 16uL) | 15uL, 0uL, 1uL, 0uL });
			artifact.stages.push_back({ spirvMagic, seed_, 3uL, 0uL, 0uL, (4uL << 16uL) | 15uL, 4uL, 1uL, 0uL });
			artifact.flags = { StageFlagBits::eVertex, StageFlagBits::eFragment };
			artifact.layout.push_back({ "albedo", 0uL, 0uL, BindType::eTexture });
			artifact.layout.push_back({ "scratch", 0uL, 1uL, BindType::eStorageBuffer });
			artifact.constants.push_back({ StageFlags { StageFlagBits::eVertex }, 0uL, 16uL });

			auto vertex = InterfaceDesc {};
			vertex.stage = EntryKind::eVertex;
			auto position = InterfaceEntry {};
			position.id = "position";
			position.type.index = 2uL;
			position.typeName = "vec4";
			vertex.entries.push_back(std::move(position));
			artifact.interfaces.push_back(std::move(vertex));

			auto fragment = InterfaceDesc {};
			fragment.stage = EntryKind::eFragment;
			fragment.entries.push_back(bindEntry("albedo", BindClass::eTexture, true));
			/* written storage buffers are outputs */
			fragment.entries.push_back(bindEntry("scratch", BindClass::eStorageBuffer, false));
			auto color = InterfaceEntry {};
			color.id = "color";
			color.type.index = 4uL;
			color.input = false;
			color.typeName = "vec4";
			fragment.entries.push_back(std::move(color));
			fragment.specConstantIds = { "quality" };
			artifact.interfaces.push_back(std::move(fragment));

			artifact.vertexInput.stride = 16uL;
			artifact.vertexInput.rate = VertexRate::eInstance;
			artifact.vertexInput.attributes.push_back({ "position", 0uL, 4uL, 109uL });
			artifact.specConstants.push_back({ "quality", 0uL });
			return artifact;
		}

		/* one compute stage; `seed_` is the second word */
		[[nodiscard]] PipelineArtifact computeArtifactOf(const u32 seed_) {
			auto artifact = PipelineArtifact {};
			/* one OpEntryPoint with execution model 5 (GLCompute) */
			artifact.stages.push_back({ spirvMagic, seed_, 3uL, 0uL, 0uL, (4uL << 16uL) | 15uL, 5uL, 1uL, 0uL });
			artifact.flags = { StageFlagBits::eCompute };
			artifact.layout.push_back({ "src", 0uL, 0uL, BindType::eStorageBuffer });
			artifact.layout.push_back({ "dst", 0uL, 1uL, BindType::eStorageBuffer });

			auto compute = InterfaceDesc {};
			compute.stage = EntryKind::eCompute;
			compute.entries.push_back(bindEntry("src", BindClass::eStorageBuffer, true));
			compute.entries.push_back(bindEntry("dst", BindClass::eStorageBuffer, false));
			artifact.interfaces.push_back(std::move(compute));
			artifact.kind = PipelineKind::eCompute;
			return artifact;
		}

		/* bindless textures and sampler in set 0, one storage buffer in set 1 */
		[[nodiscard]] PipelineArtifact bindlessArtifactOf(const u32 samplerBinding_, const u32 dataBinding_) {
			auto artifact = computeArtifactOf(1uL);
			artifact.layout = {
				{ "bindless.texture2d", 0uL, 0uL, BindType::eTexture, 0uL },
				{ "bindless.sampler", 0uL, samplerBinding_, BindType::eTextureSampler, 0uL },
				{ "data", 1uL, dataBinding_, BindType::eStorageBuffer }
			};
			artifact.interfaces.front().entries = {
				bindEntry("bindless.texture2d", BindClass::eTexture, true),
				bindEntry("bindless.sampler", BindClass::eSampler, true),
				bindEntry("data", BindClass::eStorageBuffer, true)
			};
			return artifact;
		}

		[[nodiscard]] Vector<u8> emptyFile() {
			return ArtifactStore {}.serialize();
		}

		/* header, then `count` in its last four bytes */
		void setCount(ref<Vector<u8>> bytes_, const u32 count_) {
			std::memcpy(bytes_.data() + cacheHeaderSize - 4uz, &count_, sizeof(count_));
		}

		/* the store-level `u32 run` follows the header */
		void setRun(ref<Vector<u8>> bytes_, const u32 run_) {
			std::memcpy(bytes_.data() + cacheHeaderSize, &run_, sizeof(run_));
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
			/* header, then the store-level `u32 run` */
			auto at = std::size_t { cacheHeaderSize + 4uz };
			auto keySize = 0uL;
			std::memcpy(&keySize, bytes_.data() + at, 4uz);
			at += 4uz + keySize;
			auto payloadSize = 0uLL;
			std::memcpy(&payloadSize, bytes_.data() + at, 8uz);
			at += 8uz;
			/* `checksumAt` is past the `u32 lastRun, u32 lastDay` stamps, so the entry ends at `checksumAt + 8` */
			return { at, static_cast<std::size_t>(payloadSize), at + static_cast<std::size_t>(payloadSize) + 8uz };
		}

		[[nodiscard]] Vector<u8> payloadOf(ref<const PipelineArtifact> artifact_) {
			auto store = ArtifactStore {};
			store.insert(keyOf(1uLL), PipelineArtifact { artifact_ });
			const auto bytes = store.serialize();
			const auto view = firstEntry(bytes);
			return { bytes.begin() + view.payloadAt, bytes.begin() + view.payloadAt + view.payloadSize };
		}

		/* `u32 keySize, key, u64 payloadSize, payload, u32 lastRun, u32 lastDay, u64 checksum` over all but the checksum */
		[[nodiscard]] Vector<u8> entryOf(const u64 mod_, ref<const Vector<u8>> payload_, const u32 lastRun_ = 0uL, const u32 lastDay_ = 0uL) {
			auto key = Vector<u8> {};
			writeKeyBytes(keyOf(mod_), key);

			auto out = Vector<u8> {};
			append(out, static_cast<u32>(key.size()));
			out.insert(out.end(), key.begin(), key.end());
			append(out, static_cast<u64>(payload_.size()));
			out.insert(out.end(), payload_.begin(), payload_.end());
			append(out, lastRun_);
			append(out, lastDay_);

			auto hasher = ContentHasher {};
			hasher.put(static_cast<u32>(key.size()));
			for (const auto byte : key) {
				hasher.mix(byte);
			}

			for (const auto byte : payload_) {
				hasher.mix(byte);
			}

			hasher.put(lastRun_);
			hasher.put(lastDay_);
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

		/* no attributes and no spec constants: the payload ends with `u32 attributeCount, u32 specCount` */
		[[nodiscard]] Vector<u8> emptyTailPayload() {
			auto artifact = artifactOf(2uL);
			artifact.vertexInput = {};
			artifact.interfaces.front().entries.clear();
			artifact.interfaces.back().specConstantIds.clear();
			artifact.specConstants.clear();
			return payloadOf(artifact);
		}

		void expectMiddleRejected(ref<const Vector<u8>> hostile_);

		template <typename Mutate_>
		void expectMutationRejected(Mutate_&& mutate_) {
			auto artifact = artifactOf(2uL);
			mutate_(artifact);
			expectMiddleRejected(payloadOf(artifact));
		}

		void expectMiddleRejected(ref<const Vector<u8>> hostile_) {
			const auto loaded = loadWithMiddle(hostile_);
			EXPECT_EQ(loaded.size(), 2uz);
			EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
			EXPECT_EQ(loaded.find(keyOf(20uLL)), nullptr);
			EXPECT_NE(loaded.find(keyOf(30uLL)), nullptr);
		}

		[[nodiscard]] Vector<u8> fileOf(const std::span<const u32> mods_) {
			auto store = ArtifactStore {};
			for (const auto mod : mods_) {
				store.insert(keyOf(mod), artifactOf(mod));
			}

			return store.serialize();
		}
	}

	TEST(ArtifactStore, RoundTrip) {
		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), artifactOf(1uL));
		store.insert(keyOf(20uLL), artifactOf(2uL));
		EXPECT_TRUE(store.dirty());

		const auto bytes = store.serialize();
		const auto loaded = ArtifactStore::load(bytes, currentFingerprint());

		EXPECT_FALSE(loaded.dirty());
		ASSERT_EQ(loaded.size(), 2uz);
		/* the loaded store is the next run, so only the stored run differs */
		auto expected = bytes;
		setRun(expected, 1uL);
		EXPECT_EQ(loaded.serialize(), expected);

		const auto found = loaded.find(keyOf(20uLL));
		ASSERT_NE(found, nullptr);
		EXPECT_EQ(found->stages, artifactOf(2uL).stages);
		EXPECT_EQ(found->layout.front().id, "albedo");
		EXPECT_EQ(found->stages.front()[1], 2uL);
		EXPECT_EQ(found->vertexInput, artifactOf(2uL).vertexInput);
		EXPECT_EQ(found->specConstants, artifactOf(2uL).specConstants);
		EXPECT_EQ(found->constants.front().size, 16uL);
		EXPECT_EQ(found->interfaces, artifactOf(2uL).interfaces);
		EXPECT_EQ(loaded.find(keyOf(30uLL)), nullptr);
	}

	TEST(ArtifactStore, ComputeRoundTrip) {
		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), computeArtifactOf(1uL));
		const auto loaded = ArtifactStore::load(store.serialize(), currentFingerprint());
		const auto found = loaded.find(keyOf(10uLL));
		ASSERT_NE(found, nullptr);
		EXPECT_EQ(found->kind, PipelineKind::eCompute);
		EXPECT_EQ(found->flags, Vector<StageFlagBits> { StageFlagBits::eCompute });
		EXPECT_EQ(found->stages, computeArtifactOf(1uL).stages);
	}

	TEST(ArtifactStore, SubgroupRequirementRoundTrips) {
		auto artifact = computeArtifactOf(1uL);
		artifact.interfaces.front().subgroupOperations = { "subgroup_add", "subgroup_any" };
		artifact.interfaces.front().maximalReconvergence = true;

		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), PipelineArtifact { artifact });
		const auto loaded = ArtifactStore::load(store.serialize(), currentFingerprint());
		const auto found = loaded.find(keyOf(10uLL));
		ASSERT_NE(found, nullptr);
		EXPECT_EQ(found->interfaces, artifact.interfaces);

		const auto payload = payloadOf(artifact);
		for (auto size = 0uz; size < payload.size(); ++size) {
			expectMiddleRejected(Vector<u8> { payload.begin(), payload.begin() + static_cast<ptrdiff_t>(size) });
		}

		/* without names, the payload first differs in the low byte of their count */
		auto unnamed = artifact;
		unnamed.interfaces.front().subgroupOperations.clear();
		auto oversized = payload;
		const auto countAt = std::ranges::mismatch(oversized, payloadOf(unnamed)).in1;
		ASSERT_GE(oversized.end() - countAt, 4);
		std::ranges::fill_n(countAt, 4, u8 { 0xFF });
		expectMiddleRejected(oversized);

		/* the flag is the only byte that differs */
		artifact.interfaces.front().maximalReconvergence = false;
		auto hostile = payloadOf(artifact);
		const auto at = std::ranges::mismatch(hostile, payload).in1;
		ASSERT_NE(at, hostile.end());
		*at = u8 { 2 };
		expectMiddleRejected(hostile);
	}

	TEST(ArtifactStore, ComputeWithTwoStagesRejected) {
		auto artifact = computeArtifactOf(1uL);
		ASSERT_TRUE(isValidArtifact(artifact));
		/* distinct flags, so only the kind rule can reject it */
		artifact.stages.push_back({ spirvMagic, 1uL, 3uL, 0uL, 0uL, (4uL << 16uL) | 15uL, 0uL, 1uL, 0uL });
		artifact.flags.push_back(StageFlagBits::eVertex);
		auto vertex = InterfaceDesc {};
		vertex.stage = EntryKind::eVertex;
		artifact.interfaces.push_back(std::move(vertex));
		EXPECT_FALSE(isValidArtifact(artifact));

		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), std::move(artifact));
		EXPECT_EQ(ArtifactStore::load(store.serialize(), currentFingerprint()).size(), 0uz);
	}

	TEST(ArtifactStore, ComputeWithVertexInputRejected) {
		auto strided = computeArtifactOf(1uL);
		EXPECT_TRUE(isValidArtifact(strided));
		strided.vertexInput.stride = 16uL;
		EXPECT_FALSE(isValidArtifact(strided));

		auto attributed = computeArtifactOf(1uL);
		attributed.vertexInput.attributes.push_back({ "position", 0uL, 4uL, 109uL });
		EXPECT_FALSE(isValidArtifact(attributed));
	}

	TEST(ArtifactStore, BindlessSetZeroHoleValid) {
		EXPECT_TRUE(isValidArtifact(bindlessArtifactOf(4uL, 0uL)));
	}

	TEST(ArtifactStore, BindlessAtWrongBindingRejected) {
		EXPECT_FALSE(isValidArtifact(bindlessArtifactOf(1uL, 0uL)));
	}

	TEST(ArtifactStore, HoleOutsideBindlessSetRejected) {
		EXPECT_FALSE(isValidArtifact(bindlessArtifactOf(4uL, 1uL)));
	}

	TEST(ArtifactStore, NonBindlessEntryInBindlessSetRejected) {
		auto artifact = bindlessArtifactOf(4uL, 0uL);
		artifact.layout.back().set = 0uL;
		artifact.layout.back().binding = 1uL;
		EXPECT_FALSE(isValidArtifact(artifact));
	}

	TEST(ArtifactStore, BindlessOutsideSetZeroRejected) {
		auto artifact = bindlessArtifactOf(4uL, 1uL);
		artifact.layout.front().set = 1uL;
		EXPECT_FALSE(isValidArtifact(artifact));
	}

	TEST(ArtifactStore, KindDisagreeingWithFlagsRejected) {
		auto graphics = artifactOf(1uL);
		EXPECT_TRUE(isValidArtifact(graphics));
		graphics.kind = PipelineKind::eCompute;
		EXPECT_FALSE(isValidArtifact(graphics));

		auto compute = computeArtifactOf(1uL);
		EXPECT_TRUE(isValidArtifact(compute));
		compute.kind = PipelineKind::eGraphics;
		EXPECT_FALSE(isValidArtifact(compute));
		compute.kind = PipelineKind::eWorkGraph;
		EXPECT_FALSE(isValidArtifact(compute));

		for (const auto kind : { PipelineKind::eMesh, PipelineKind::eRaytracing }) {
			auto other = artifactOf(1uL);
			other.kind = kind;
			EXPECT_FALSE(isValidArtifact(other));
		}
	}

	TEST(ArtifactStore, FormatVersion5Rejected) {
		auto bytes = fileOf(std::array<u32, 2> { 10uL, 20uL });
		/* the version is the u32 right after the magic; one below the current format */
		const u32 stale = cacheFormatVersion - 1uL;
		std::memcpy(bytes.data() + 4uz, &stale, sizeof(stale));
		EXPECT_EQ(ArtifactStore::load(bytes, currentFingerprint()).size(), 0uz);
	}

	TEST(ArtifactStore, OutOfRangeKindRejected) {
		auto artifact = artifactOf(2uL);
		artifact.kind = static_cast<PipelineKind>(0xFFuL);
		expectMiddleRejected(payloadOf(artifact));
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
		auto keySize = 0uL;
		std::memcpy(&keySize, bytes.data() + secondAt, 4uz);
		const auto huge = 0xFFFFFFFFFFFFFFF0uLL;
		std::memcpy(bytes.data() + secondAt + 4uz + keySize, &huge, sizeof(huge));

		const auto loaded = ArtifactStore::load(bytes, currentFingerprint());
		EXPECT_EQ(loaded.size(), 1uz);
		EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
	}

	TEST(ArtifactStore, BadChecksumDropsOnlyThatEntry) {
		auto bytes = fileOf(std::array<u32, 3> { 10uL, 20uL, 30uL });
		const auto first = firstEntry(bytes);
		const auto secondAt = first.checksumAt + 8uz;
		auto keySize = 0uL;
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
		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), artifactOf(1uL));

		auto twin = keyOf(10uLL);
		twin.stages.back().toggles = 99uLL;
		EXPECT_EQ(store.find(twin), nullptr);
		EXPECT_NE(store.find(keyOf(10uLL)), nullptr);
	}

	TEST(ArtifactStore, MalformedPayloadDropsEntry) {
		/* the first stage claims 0xFFFFFFFF words in a 4-byte tail */
		auto payload = Vector<u8> {};
		append(payload, 1uL);
		append(payload, 0xFFFFFFFFuL);
		expectMiddleRejected(payload);
	}

	TEST(ArtifactStore, HugeInnerCountRejected) {
		auto payload = payloadOf(artifactOf(2uL));
		const auto huge = 0xFFFFFFFFuL;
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

	TEST(ArtifactStore, StageEntryPointMismatchRejected) {
		auto swapped = artifactOf(2uL);
		std::swap(swapped.stages.front(), swapped.stages.back());
		expectMiddleRejected(payloadOf(swapped));

		auto none = artifactOf(2uL);
		none.stages.front().resize(5uz);
		expectMiddleRejected(payloadOf(none));

		auto truncated = artifactOf(2uL);
		truncated.stages.front().back() = 0uL;
		truncated.stages.front()[5] = (9uL << 16uL) | 15uL;
		expectMiddleRejected(payloadOf(truncated));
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

	TEST(ArtifactStore, LayoutCountRoundTrips) {
		auto store = ArtifactStore {};
		const std::array<u32, 4> counts { 1uL, 4uL, 0uL, 1024uL };
		for (u32 i = 0uL; i < counts.size(); ++i) {
			auto artifact = artifactOf(2uL);
			artifact.layout.front().count = counts[i];
			store.insert(keyOf(10uLL * (i + 1uL)), std::move(artifact));
		}

		const auto loaded = ArtifactStore::load(store.serialize(), currentFingerprint());
		ASSERT_EQ(loaded.size(), 4uz);
		for (u32 i = 0uL; i < counts.size(); ++i) {
			const auto found = loaded.find(keyOf(10uLL * (i + 1uL)));
			ASSERT_NE(found, nullptr);
			EXPECT_EQ(found->layout.front().count, counts[i]);
		}
	}

	TEST(ArtifactStore, BufferEntryWithCountAboveOneRejected) {
		auto artifact = artifactOf(2uL);
		artifact.layout.back().count = 2uL;
		ASSERT_EQ(artifact.layout.back().type, BindType::eStorageBuffer);
		expectMiddleRejected(payloadOf(artifact));
	}

	TEST(ArtifactStore, BufferEntryWithRuntimeCountRejected) {
		auto artifact = artifactOf(2uL);
		artifact.layout.back().count = 0uL;
		expectMiddleRejected(payloadOf(artifact));
	}

	TEST(ArtifactStore, OversizedCountRejected) {
		auto artifact = artifactOf(2uL);
		artifact.layout.front().count = 1025uL;
		expectMiddleRejected(payloadOf(artifact));
	}

	TEST(ArtifactStore, DuplicateKeyKeepsFirst) {
		const std::array<Vector<u8>, 3> entries {
			entryOf(10uLL, payloadOf(artifactOf(1uL))),
			entryOf(10uLL, payloadOf(artifactOf(2uL))),
			entryOf(30uLL, payloadOf(artifactOf(3uL)))
		};

		const auto loaded = ArtifactStore::load(fileOfEntries(entries), currentFingerprint());

		ASSERT_EQ(loaded.size(), 2uz);
		EXPECT_EQ(loaded.find(keyOf(10uLL))->stages.front()[1], 1uL);
	}

	TEST(ArtifactStore, KeySizePastEofDropsRest) {
		auto bytes = fileOf(std::array<u32, 3> { 10uL, 20uL, 30uL });
		const auto secondAt = firstEntry(bytes).checksumAt + 8uz;
		const auto huge = 0xFFFFFFFFuL;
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
		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), artifactOf(1uL));
		const auto* first = store.find(keyOf(10uLL));
		store.insert(keyOf(10uLL), artifactOf(2uL));
		for (u64 mod = 100uLL; mod < 164uLL; ++mod) {
			store.insert(keyOf(mod), artifactOf(3uL));
		}

		EXPECT_EQ(store.size(), 65uz);
		EXPECT_EQ(store.find(keyOf(10uLL)), first);
		EXPECT_EQ(first->stages.front()[1], 1uL);
	}

	TEST(ArtifactStore, SerializeIfDirtyClearsFlag) {
		auto store = ArtifactStore {};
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

		auto source = ArtifactStore {};
		source.insert(keyOf(10uLL), artifactOf(1uL));
		const auto bytes = source.serialize(fp);

		auto target = ArtifactStore {};
		target = ArtifactStore::load(bytes, fp);
		EXPECT_EQ(target.size(), 1uz);
		EXPECT_EQ(ArtifactStore::load(bytes, currentFingerprint()).size(), 0uz);
	}

	TEST(ArtifactStore, FormatVersion1Rejected) {
		auto bytes = fileOf(std::array<u32, 2> { 10uL, 20uL });
		const auto one = 1uL;
		std::memcpy(bytes.data() + 4uz, &one, sizeof(one));
		EXPECT_EQ(ArtifactStore::load(bytes, currentFingerprint()).size(), 0uz);
	}

	TEST(ArtifactStore, HugeAttributeCountRejected) {
		/* fits guard: 0xFFFFFFFF attributes in an 4-byte tail */
		auto huge = emptyTailPayload();
		const auto count = 0xFFFFFFFFuL;
		std::memcpy(huge.data() + huge.size() - 8uz, &count, sizeof(count));
		expectMiddleRejected(huge);

		/* 33 well-formed records fit the bytes, so only the count bound rejects them; locations are not checked yet */
		auto bounded = emptyTailPayload();
		bounded.resize(bounded.size() - 8uz);
		append(bounded, 33uL);
		for (u32 i = 0uL; i < 33uL; ++i) {
			append(bounded, 0uL);
			append(bounded, i);
			append(bounded, 0uL);
			append(bounded, 109uL);
		}

		append(bounded, 0uL);
		expectMiddleRejected(bounded);
	}

	TEST(ArtifactStore, SpecConstantHugeCountRejected) {
		auto huge = emptyTailPayload();
		const auto count = 0xFFFFFFFFuL;
		std::memcpy(huge.data() + huge.size() - 4uz, &count, sizeof(count));
		expectMiddleRejected(huge);
	}

	TEST(ArtifactStore, SpirvHeaderRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.stages.front().front() = 0uL; });
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.stages.back().resize(4uz); });
	}

	TEST(ArtifactStore, DuplicateStageFlagRejected) {
		/* interface stages follow the flags, so only the duplicate flag is left */
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			a_.flags.back() = StageFlagBits::eVertex;
			a_.interfaces.back().stage = EntryKind::eVertex;
		});
	}

	TEST(ArtifactStore, InterfaceCountMismatchRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.interfaces.pop_back(); });
	}

	TEST(ArtifactStore, InterfaceStageMismatchRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.interfaces.front().stage = EntryKind::eGeometry; });
	}

	TEST(ArtifactStore, LayoutDuplicateSlotRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.layout.back().binding = 0uL; });
	}

	TEST(ArtifactStore, LayoutDuplicateIdRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.layout.back().id = "albedo"; });
	}

	TEST(ArtifactStore, LayoutBindingGapRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.layout.back().binding = 2uL; });
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			for (auto& entry : a_.layout) {
				entry.set = 1uL;
			}
		});
	}

	TEST(ArtifactStore, LayoutIdNotABindEntryRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.layout.back().id = "missing"; });
		/* a forward entry is not a bind entry */
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.layout.back().id = "color"; });
	}

	TEST(ArtifactStore, LayoutTypeClassMismatchRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.layout.front().type = BindType::eUniformBuffer; });
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.layout.back().type = BindType::eTexture; });
	}

	TEST(ArtifactStore, LayoutWrittenStorageBufferAccepted) {
		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), artifactOf(1uL));
		const auto loaded = ArtifactStore::load(store.serialize(), currentFingerprint());
		ASSERT_EQ(loaded.size(), 1uz);
		EXPECT_EQ(loaded.find(keyOf(10uLL))->layout.back().type, BindType::eStorageBuffer);
	}

	TEST(ArtifactStore, LayoutSetBoundRejected) {
		/* five dense sets, one binding each */
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			a_.layout.clear();
			for (u32 set = 0uL; set < 5uL; ++set) {
				a_.layout.push_back({ "albedo" + std::to_string(set), set, 0uL, BindType::eTexture });
				a_.interfaces.back().entries.push_back(bindEntry("albedo" + std::to_string(set), BindClass::eTexture, true));
			}
		});
	}

	TEST(ArtifactStore, LayoutFourSetsAccepted) {
		auto artifact = artifactOf(1uL);
		artifact.layout.clear();
		for (u32 set = 0uL; set < 4uL; ++set) {
			artifact.layout.push_back({ "albedo" + std::to_string(set), set, 0uL, BindType::eTexture });
			artifact.interfaces.back().entries.push_back(bindEntry("albedo" + std::to_string(set), BindClass::eTexture, true));
		}

		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), std::move(artifact));

		const auto loaded = ArtifactStore::load(store.serialize(), currentFingerprint());
		ASSERT_EQ(loaded.size(), 1uz);
		EXPECT_EQ(loaded.find(keyOf(10uLL))->layout.size(), 4uz);
	}

	TEST(ArtifactStore, LayoutNonBindClassRejected) {
		for (const auto cls : { BindClass::eNone, BindClass::ePushConstant, BindClass::eWorkgroup }) {
			auto artifact = artifactOf(2uL);
			artifact.layout.front().type = BindType::eUniformBuffer;
			artifact.interfaces.back().entries.front().cls = cls;
			expectMiddleRejected(payloadOf(artifact));
		}
	}

	TEST(ArtifactStore, PushConstantEmptyStagesRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.constants.front().stages = StageFlags {}; });
	}

	TEST(ArtifactStore, PushConstantAlignmentRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.constants.front().offset = 2uL; });
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.constants.front().size = 6uL; });
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.constants.front().size = 0uL; });
	}

	TEST(ArtifactStore, PushConstantForeignStageRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.constants.front().stages = StageFlags { StageFlagBits::eCompute }; });
	}

	TEST(ArtifactStore, VertexRateEnumRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.vertexInput.rate = static_cast<VertexRate>(2); });
	}

	TEST(ArtifactStore, VertexLocationBoundRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.vertexInput.attributes.front().location = 32uL; });
	}

	TEST(ArtifactStore, VertexDuplicateLocationRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			a_.interfaces.front().entries.push_back(a_.interfaces.front().entries.front());
			a_.interfaces.front().entries.back().id = "normal";
			a_.vertexInput.attributes.push_back({ "normal", 0uL, 8uL, 109uL });
		});
	}

	TEST(ArtifactStore, VertexOffsetBeyondStrideRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.vertexInput.attributes.front().offset = 16uL; });
	}

	TEST(ArtifactStore, VertexStrideBoundRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.vertexInput.stride = 4097uL; });
		/* an attribute at offset 0 cannot fit a zero stride */
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			a_.vertexInput.stride = 0uL;
			a_.vertexInput.attributes.front().offset = 0uL;
		});
	}

	TEST(ArtifactStore, VertexStrideWithoutAttributesRejected) {
		/* the vertex interface expects none either, so only the stride rule is left */
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			a_.vertexInput.attributes.clear();
			a_.interfaces.front().entries.clear();
		});
	}

	TEST(ArtifactStore, VertexUndefinedFormatRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.vertexInput.attributes.front().format = 0uL; });
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.vertexInput.attributes.front().format = 0x7FFFFFFFuL; });
	}

	TEST(ArtifactStore, VertexAttributesWithoutVertexStageRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			a_.stages.erase(a_.stages.begin());
			a_.flags.erase(a_.flags.begin());
			a_.interfaces.erase(a_.interfaces.begin());
			a_.constants.clear();
		});
	}

	TEST(ArtifactStore, VertexAttributeSetMismatchRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.vertexInput.attributes.front().id = "normal"; });
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			a_.vertexInput.attributes.clear();
			a_.vertexInput.stride = 0uL;
		});
	}

	TEST(ArtifactStore, SpecConstantUnsortedRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) {
			a_.interfaces.back().specConstantIds = { "quality", "alpha" };
			a_.specConstants = { { "quality", 0uL }, { "alpha", 1uL } };
		});
	}

	TEST(ArtifactStore, SpecConstantNotDenseRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.specConstants.front().constantId = 1uL; });
	}

	TEST(ArtifactStore, SpecConstantInterfaceMismatchRejected) {
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.specConstants.front().id = "other"; });
		expectMutationRejected([](ref<PipelineArtifact> a_) { a_.specConstants.clear(); });
	}

	TEST(ArtifactStore, UnusedEntryRetiresAfterMaxRuns) {
		const auto policy = RetirePolicy { .maxRunsUnused = 3uL, .maxDaysUnused = 1000uL };
		auto first = ArtifactStore { 100uL };
		first.setPolicy(policy);
		first.insert(keyOf(10uLL), artifactOf(1uL));
		first.insert(keyOf(20uLL), artifactOf(2uL));
		auto bytes = first.serialize();

		for (auto run = 1uz; run <= 3uz; ++run) {
			auto store = ArtifactStore::load(bytes, currentFingerprint(), 100uL);
			store.setPolicy(policy);
			ASSERT_NE(store.find(keyOf(10uLL)), nullptr);
			EXPECT_EQ(store.size(), 2uz);
			const auto saved = store.serializeIfDirty();
			ASSERT_TRUE(saved.has_value());
			bytes = *saved;
		}

		const auto last = ArtifactStore::load(bytes, currentFingerprint(), 100uL);
		EXPECT_NE(last.find(keyOf(10uLL)), nullptr);
		EXPECT_EQ(last.find(keyOf(20uLL)), nullptr);
		EXPECT_EQ(last.size(), 1uz);
	}

	TEST(ArtifactStore, UnusedEntryRetiresAfterMaxDays) {
		auto first = ArtifactStore { 100uL };
		first.insert(keyOf(10uLL), artifactOf(1uL));
		const auto bytes = first.serialize();

		auto young = ArtifactStore::load(bytes, currentFingerprint(), 129uL);
		EXPECT_FALSE(young.serializeIfDirty().has_value());
		EXPECT_EQ(young.size(), 1uz);

		auto old = ArtifactStore::load(bytes, currentFingerprint(), 130uL);
		const auto saved = old.serializeIfDirty();
		ASSERT_TRUE(saved.has_value());
		EXPECT_EQ(ArtifactStore::load(*saved, currentFingerprint(), 130uL).size(), 0uz);

		auto used = ArtifactStore::load(bytes, currentFingerprint(), 130uL);
		EXPECT_NE(used.find(keyOf(10uLL)), nullptr);
		EXPECT_EQ(ArtifactStore::load(used.serialize(), currentFingerprint(), 130uL).size(), 1uz);
	}

	TEST(ArtifactStore, ReplaceKeepsOldPointerValid) {
		auto store = ArtifactStore {};
		store.insert(keyOf(10uLL), artifactOf(1uL));
		const auto* old = store.find(keyOf(10uLL));
		store.replace(keyOf(10uLL), old, artifactOf(2uL));

		const auto* fresh = store.find(keyOf(10uLL));
		ASSERT_NE(fresh, nullptr);
		EXPECT_NE(fresh, old);
		EXPECT_EQ(old->stages.front()[1], 1uL);
		EXPECT_EQ(fresh->stages.front()[1], 2uL);
		EXPECT_EQ(store.size(), 1uz);
		const auto reloaded = ArtifactStore::load(store.serialize(), currentFingerprint());
		EXPECT_EQ(reloaded.size(), 1uz);
		ASSERT_NE(reloaded.find(keyOf(10uLL)), nullptr);
		EXPECT_EQ(reloaded.find(keyOf(10uLL))->stages.front()[1], 2uL);

		/* `old` is no longer the indexed entry: a late replace is a no-op */
		store.replace(keyOf(10uLL), old, artifactOf(3uL));
		EXPECT_EQ(store.find(keyOf(10uLL)), fresh);
	}

	TEST(ArtifactStore, LoadWithoutUseStaysClean) {
		auto first = ArtifactStore {};
		first.insert(keyOf(10uLL), artifactOf(1uL));
		auto loaded = ArtifactStore::load(first.serialize(), currentFingerprint());

		EXPECT_FALSE(loaded.dirty());
		EXPECT_FALSE(loaded.serializeIfDirty().has_value());
		EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
		EXPECT_TRUE(loaded.dirty());
		EXPECT_TRUE(loaded.serializeIfDirty().has_value());

		EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
		EXPECT_FALSE(loaded.dirty());
		EXPECT_FALSE(loaded.serializeIfDirty().has_value());
	}

	TEST(ArtifactStore, FileRunWrapsWithoutLosingUsedEntry) {
		auto bytes = fileOf(std::array<u32, 1> { 10uL });
		setRun(bytes, 0xFFFFFFFFuL);

		auto loaded = ArtifactStore::load(bytes, currentFingerprint());
		ASSERT_EQ(loaded.size(), 1uz);
		EXPECT_NE(loaded.find(keyOf(10uLL)), nullptr);
		EXPECT_EQ(ArtifactStore::load(loaded.serialize(), currentFingerprint()).size(), 1uz);
	}

	TEST(ArtifactStore, StampAheadOfNowIsClampedAndRetires) {
		const auto policy = RetirePolicy { .maxRunsUnused = 3uL, .maxDaysUnused = 1000uL };
		const auto payload = payloadOf(artifactOf(1uL));
		const std::array<Vector<u8>, 2> entries {
			entryOf(10uLL, payload),
			entryOf(20uLL, payload, 5000uL, 9000uL)
		};

		auto bytes = fileOfEntries(entries);

		for (auto run = 1uz; run <= 4uz; ++run) {
			auto store = ArtifactStore::load(bytes, currentFingerprint(), 100uL);
			store.setPolicy(policy);
			ASSERT_NE(store.find(keyOf(10uLL)), nullptr);
			const auto saved = store.serializeIfDirty();
			ASSERT_TRUE(saved.has_value());
			bytes = *saved;
		}

		const auto last = ArtifactStore::load(bytes, currentFingerprint(), 100uL);
		EXPECT_NE(last.find(keyOf(10uLL)), nullptr);
		EXPECT_EQ(last.find(keyOf(20uLL)), nullptr);
	}

	TEST(ArtifactStore, StampAheadBoundary) {
		const auto payload = payloadOf(artifactOf(1uL));
		/* file run 0 loads as run 1: age 0x7FFFFFFF is ancient, 0x80000000 counts as ahead and is clamped */
		const std::array<Vector<u8>, 2> entries {
			entryOf(10uLL, payload, 0x80000002uL, 100uL),
			entryOf(20uLL, payload, 0x80000001uL, 100uL)
		};

		const auto loaded = ArtifactStore::load(fileOfEntries(entries), currentFingerprint(), 100uL);
		ASSERT_EQ(loaded.size(), 2uz);

		const auto reloaded = ArtifactStore::load(loaded.serialize(), currentFingerprint(), 100uL);
		EXPECT_EQ(reloaded.size(), 1uz);
		EXPECT_EQ(reloaded.find(keyOf(10uLL)), nullptr);
		EXPECT_NE(reloaded.find(keyOf(20uLL)), nullptr);
	}

	TEST(CacheFileHeader, RoundTripsAndRejectsDamage) {
		constexpr std::array<char, 4uz> magic { 'H', 'G', 'T', '1' };
		constexpr std::array<char, 4uz> other { 'H', 'G', 'T', '2' };
		const auto fp = currentFingerprint();

		auto bytes = Vector<u8> {};
		writeCacheHeader(bytes, magic, fp);
		ASSERT_EQ(bytes.size(), cacheHeaderSize - 4uz);
		writeLe<u32>(bytes, 7uL);
		ASSERT_EQ(bytes.size(), cacheHeaderSize);

		{
			auto in = ByteReader { bytes };
			const auto version = readCacheHeader(in, magic, fp);
			ASSERT_TRUE(version.has_value());
			EXPECT_EQ(*version, 7u);
			EXPECT_EQ(in.remaining(), 0uz);
		}

		{
			auto in = ByteReader { bytes };
			EXPECT_FALSE(readCacheHeader(in, other, fp).has_value());
		}

		{
			auto changed = fp;
			changed.accel += 1uL;
			auto in = ByteReader { bytes };
			EXPECT_FALSE(readCacheHeader(in, magic, changed).has_value());
		}

		{
			auto wrongVersion = bytes;
			wrongVersion[4uz] ^= 0xFFu;
			auto in = ByteReader { wrongVersion };
			EXPECT_FALSE(readCacheHeader(in, magic, fp).has_value());
		}

		for (auto size = 0uz; size < cacheHeaderSize; ++size) {
			auto in = ByteReader { std::span<const u8> { bytes.data(), size } };
			EXPECT_FALSE(readCacheHeader(in, magic, fp).has_value()) << size;
		}
	}

	TEST(CacheFileHeader, ByteReaderBoundsChecks) {
		const std::array<u8, 6uz> bytes { 1u, 0u, 0u, 0u, 9u, 9u };
		auto in = ByteReader { bytes };
		auto word = 0uL;
		ASSERT_TRUE(in.read(word));
		EXPECT_EQ(word, 1uL);
		EXPECT_EQ(in.remaining(), 2uz);
		EXPECT_FALSE(in.read(word));
		EXPECT_EQ(word, 1uL);
		EXPECT_EQ(in.remaining(), 2uz);
		EXPECT_FALSE(in.take(3uLL).has_value());
		EXPECT_FALSE(in.take(~0uLL).has_value());
		EXPECT_TRUE(in.fits(2uLL, 1uLL));
		EXPECT_FALSE(in.fits(3uLL, 1uLL));
		EXPECT_FALSE(in.fits(~0uLL, 2uLL));
		const auto rest = in.take(2uLL);
		ASSERT_TRUE(rest.has_value());
		EXPECT_EQ(rest->size(), 2uz);
		EXPECT_EQ(in.remaining(), 0uz);
	}

	TEST(ArtifactStoreDay, CurrentDayIsTodayInDays) {
		const auto expected = static_cast<u32>(
			std::chrono::duration_cast<std::chrono::days>(std::chrono::system_clock::now().time_since_epoch()).count()
		);
		const auto day = currentDay();
		EXPECT_GE(day, expected);
		EXPECT_LE(day, expected + 1uL);
		EXPECT_GT(day, 20000uL);
	}
}
