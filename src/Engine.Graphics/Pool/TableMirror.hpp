#pragma once

#include "../Buffer/BufferRegion.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	template <typename Record_>
	class TableMirror final {
	public:
		using this_type = TableMirror<Record_>;

		static_assert(std::is_trivially_copyable_v<Record_>);
		// Transfer copies need 4-byte regions.
		static_assert(sizeof(Record_) % 4uz == 0uz);

		/** Tightly packed bytes in region order; no regions means no work. */
		struct Runs {
			Vector<BufferRegion> regions;
			Vector<_::byte> bytes;
		};

	public:
		TableMirror() = default;

		TableMirror(ref<const this_type>) = delete;

		TableMirror(mref<this_type>) = delete;

		~TableMirror() = default;

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	private:
		// Guards the records and the dirty bits.
		mutable concurrent::SpinMutex _lock {};
		Vector<Record_> _records;
		Vector<u64> _dirtyBits;

	public:
		void write(const u32 index_, ref<const Record_> record_) {
			const concurrent::SpinLock guard { _lock };
			if (index_ >= _records.size()) {
				::hg::assertd(false);
				return;
			}

			if (std::memcmp(&_records[index_], &record_, sizeof(Record_)) == 0) {
				return;
			}

			std::memcpy(&_records[index_], &record_, sizeof(Record_));
			markDirty(index_, 1uLL);
		}

		/** Fresh records are all-zero bytes, not Record_ {}, to match the zero-filled GPU tail; so they are not marked. */
		void grow(const u32 count_) {
			const concurrent::SpinLock guard { _lock };
			if (count_ <= _records.size()) {
				return;
			}

			const auto first = _records.size();
			_records.resize(count_);
			std::memset(&_records[first], 0, (count_ - first) * sizeof(Record_));
			_dirtyBits.resize((count_ + 63uLL) / 64uLL);
		}

		/** Marks dirty without a value change. */
		void touch(const u32 index_) {
			const concurrent::SpinLock guard { _lock };
			if (index_ >= _records.size()) {
				::hg::assertd(false);
				return;
			}

			markDirty(index_, 1uLL);
		}

		[[nodiscard]] Runs takeRuns() {
			return takeRuns([](const u32) { return false; });
		}

		/** `keep_(index)` is asked once per dirty record, in index order; true leaves its mark set. */
		template <typename Keep_>
		[[nodiscard]] Runs takeRuns(Keep_&& keep_) {
			const concurrent::SpinLock guard { _lock };
			auto out = Runs {};

			auto runStart = 0uLL;
			auto runLength = 0uLL;
			const auto flush = [&] {
				if (runLength > 0uLL) {
					out.regions.push_back(BufferRegion { runStart * sizeof(Record_), runLength * sizeof(Record_) });
					runLength = 0uLL;
				}
			};

			for (auto wordIdx = 0uLL; wordIdx < _dirtyBits.size(); ++wordIdx) {
				const auto word = _dirtyBits[wordIdx];
				if (word == 0uLL) {
					flush();
					continue;
				}

				for (auto bit = 0uLL; bit < 64uLL; ++bit) {
					if (not ((word >> bit) & 1uLL) || keep_(static_cast<u32>(wordIdx * 64uLL + bit))) {
						flush();
						continue;
					}

					if (runLength == 0uLL) {
						runStart = wordIdx * 64uLL + bit;
					}
					++runLength;
				}
			}

			flush();

			/**/

			auto byteCount = 0uLL;
			for (const auto& region : out.regions) {
				byteCount += region.size;
			}
			out.bytes.reserve(byteCount);

			const auto* const mirror = reinterpret_cast<ptr<const _::byte>>(_records.data());
			for (const auto& region : out.regions) {
				out.bytes.insert(out.bytes.end(), mirror + region.dstOffset, mirror + region.dstOffset + region.size);
			}

			// Only after the last allocation, a throw keeps the marks.
			for (const auto& region : out.regions) {
				const auto first = region.dstOffset / sizeof(Record_);
				for (auto i = first; i < first + region.size / sizeof(Record_); ++i) {
					_dirtyBits[i / 64uLL] &= ~(1uLL << (i % 64uLL));
				}
			}

			return out;
		}

		/** Bytes come from the mirror on the next take, so a newer write wins. */
		void requeue(ref<const Runs> runs_) {
			requeueRegions(runs_.regions);
		}

		/** Does not allocate, so a failed take can restore its marks. */
		void requeueRegions(ref<const Vector<BufferRegion>> regions_) {
			const concurrent::SpinLock guard { _lock };
			for (const auto& region : regions_) {
				if (region.dstOffset + region.size > _records.size() * sizeof(Record_)) {
					::hg::assertd(false);
					continue;
				}

				markDirty(region.dstOffset / sizeof(Record_), region.size / sizeof(Record_));
			}
		}

		[[nodiscard]] Record_ read(const u32 index_) const {
			const concurrent::SpinLock guard { _lock };
			if (index_ >= _records.size()) {
				::hg::assertd(false);
				return Record_ {};
			}

			return _records[index_];
		}

		[[nodiscard]] u32 size() const {
			const concurrent::SpinLock guard { _lock };
			return static_cast<u32>(_records.size());
		}

	private:
		void markDirty(const u64 first_, const u64 count_) {
			// Caller holds _lock.
			for (auto index = first_; index < first_ + count_; ++index) {
				_dirtyBits[index / 64uLL] |= 1uLL << (index % 64uLL);
			}
		}
	};
}
