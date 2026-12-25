module Engine.Cell.Package;

import Engine.Async;
import Engine.Common;
import Engine.Diagnostics;
import Engine.IO.Dispatcher;
import Engine.Resource.Archive;
import Engine.Resource.Blob;
import Engine.Resource.Package;
import Engine.Scheduler;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Engine.Storage.Package;
import std;

using namespace ::hg::engine::cell;
using namespace ::hg::engine;
using namespace ::hg;

namespace {
	constexpr auto requestLogMax = 256uz;

	[[nodiscard]] diag::DiagnosticBuilder loadFailed(String message_) {
		return diag::Diagnostic::error(cell::codes::wld("cell-load-failed"), ::hg::move(message_));
	}

	[[nodiscard]] diag::DiagnosticBuilder malformed(String message_) {
		return diag::Diagnostic::error(storage::package::codes::sto("package-malformed"), ::hg::move(message_));
	}

	/* A blocked scheduler worker must run other fibers; a plain thread just yields. */
	void pause() {
		if (scheduler::fiber::self::current() != nullptr) {
			scheduler::fiber::self::yield();
		} else {
			std::this_thread::yield();
		}
	}

	/* Only the header slots and the index are resident; everything else reads as zero. */
	class SparseBlob final : public InheritMeta<SparseBlob, resource::Blob> {
	public:
		explicit SparseBlob(const u64 size_) :
			_size(size_) {}

	private:
		u64 _size;
		Vector<std::pair<u64, Vector<_::byte>>> _regions;

	public:
		void add(const u64 offset_, mref<Vector<_::byte>> bytes_) {
			_regions.emplace_back(offset_, ::hg::move(bytes_));
		}

		std::span<_::byte> read(streamoff offset_, mref<std::span<_::byte>> dst_) const override {
			const auto from = static_cast<u64>(offset_);
			const auto count = from >= _size ? 0uLL : std::min<u64>(dst_.size(), _size - from);
			auto out = dst_.subspan(0, count);
			std::ranges::fill(out, _::byte {});
			for (const auto& [at, bytes] : _regions) {
				const auto lo = std::max(at, from);
				const auto hi = std::min(at + bytes.size(), from + count);
				if (lo < hi) {
					std::memcpy(out.data() + (lo - from), bytes.data() + (lo - at), hi - lo);
				}
			}
			return out;
		}

		std::span<_::byte> write(streamoff, mref<std::span<_::byte>>) override {
			return {};
		}

		bool trim(size_t) override {
			return false;
		}

		[[nodiscard]] streamsize size() const noexcept override {
			return static_cast<streamsize>(_size);
		}
	};

	/* Owns one aligned io buffer until the queue resolves the batch; its join count holds ~CellIo back. */
	class AlignedBuffer final : public io::IoKeepAlive {
	public:
		AlignedBuffer(const u64 size_, const u32 alignment_, ref<std::atomic<u32>> live_, ref<scheduler::JoinCounter> jobs_) :
			_size(size_),
			_alignment(alignment_),
			_live(live_),
			_jobs(jobs_),
			_data(static_cast<ptr<_::byte>>(::operator new(size_, std::align_val_t { alignment_ }))) {
			_live.fetch_add(1u);
			_jobs.add();
		}

		~AlignedBuffer() override {
			::operator delete(_data, std::align_val_t { _alignment });
			_live.fetch_sub(1u);
			/* Last: ~CellIo may release both counters afterwards. */
			_jobs.done();
		}

	private:
		u64 _size;
		u32 _alignment;
		ref<std::atomic<u32>> _live;
		ref<scheduler::JoinCounter> _jobs;
		ptr<_::byte> _data;

	public:
		[[nodiscard]] std::span<_::byte> span() const noexcept {
			return { _data, static_cast<size_t>(_size) };
		}
	};

	/* Validates a group archive: its slot structure, the actors class tag and every record's type, no crc check. */
	[[nodiscard]] Result<u32, diag::Diagnostics> decodeGroup(ref<Vector<_::byte>> bytes_) {
		using namespace ::hg::engine::serialization;

		auto span = std::span<_::byte> { bytes_ };
		auto archive = resource::MemoryReadonlyArchive { span };

		auto sink = diag::CollectingSink {};
		auto ctx = LoadContext { static_cast<u64>(archive.totalSize()), String { "cell group" } };
		auto count = 0u;
		if (validate(archive, 0LL, ctx).has_value()) {
			archive.seek(0LL);
			const auto root = RootScopedSlot { archive, ScopedSlotStateFlag::eClean, &ctx };
			const auto record = root.asStruct();
			auto tag = ~0u;
			if (record.hasRecordSlot("class")) {
				record.getSlot<u32>("class") >> tag;
			}
			if (tag != static_cast<u32>(ArchiveClass::eActors) || not record.hasRecordSlot(Symbols::Components)) {
				record.slot()->fail(ReadError::Kind::eMalformed, record.slot()->getState().offset, 0LL, "unexpected group archive class");
			} else {
				const auto seq = record.getRecordSlot(Symbols::Components).asSeq();
				const auto records = seq.getRecordCount();
				const auto serial = engine::SerializationModule::get();
				for (auto idx = 0LL; idx < records && not ctx.failed(); ++idx) {
					auto typeId = type_id {};
					const auto entry = seq.getRecordSlot(static_cast<u64>(idx)).asStruct();
					entry.getSlot<u64>(Symbols::Type) >> typeId.data;
					if (not ctx.failed() && (serial == None || serial->getActorScheme(typeId) == None)) {
						entry.slot()->fail(ReadError::Kind::eUnknownType, entry.slot()->getState().offset, 0LL, "group record names an unknown actor type");
					}
				}
				count = records > 0LL ? static_cast<u32>(records) : 0u;
			}
		}

		auto finished = ctx.finish(sink, "while loading cell group");
		if (not finished.has_value()) {
			for (auto& d : finished.error()) {
				sink.emit(::hg::move(d));
			}
		}
		if (sink.hasErrors()) {
			auto text = String { "cell group" };
			for (const auto& item : sink.items()) {
				text.append(": ").append(item.message());
				break;
			}
			return malformed(::hg::move(text));
		}
		return count;
	}
}

struct CellIo::Job {
	std::filesystem::path path;
	/* Empty: read the index, the header and every group; set: read one archive range. */
	Opt<resource::ArchiveGuid> archive;
	u64 offset;
	u64 size;
	/* Index jobs: group read order. */
	math::vec3 focus {};
};

struct CellIo::Read {
	bool ok = false;
	Vector<_::byte> bytes;
};

CellIo::CellIo(ref<io::IoSystem> io_, const u32 cellBytesInFlight_) :
	_io(io_),
	_cellBytesInFlight(cellBytesInFlight_),
	_queue(io_.createQueue(io::IoPriority::eNormal)) {}

CellIo::~CellIo() {
	cancelAll();
	_jobs.wait();
	_queue.reset();
}

void CellIo::submitIndex(const ResidentSlot slot_, ref<const std::filesystem::path> path_, const math::vec3 focus_) {
	spawn(slot_, Job { .path = path_, .archive = None, .offset = 0uLL, .size = 0uLL, .focus = focus_ });
}

void CellIo::submitArchive(
	const ResidentSlot slot_,
	ref<const std::filesystem::path> path_,
	const resource::ArchiveGuid archive_,
	const u64 offset_,
	const u64 size_
) {
	spawn(slot_, Job { .path = path_, .archive = archive_, .offset = offset_, .size = size_ });
}

void CellIo::cancel(const ResidentSlot slot_) {
	::hg::withLock(_mtx, [&] {
		_slots[static_cast<u32>(slot_)].cancelled = true;
		/* A reused slot must not drain results of the cancelled load. */
		std::erase_if(_results, [&](const auto& entry_) { return entry_.first == slot_; });
	});
	_queue->cancel(~0uLL, cellIoTag(slot_));
}

void CellIo::cancelAll() {
	::hg::withLock(_mtx, [&] {
		for (auto& [key, state] : _slots) {
			state.cancelled = true;
		}
		/* Reused slots must not drain results of the cancelled loads. */
		_results.clear();
	});
	_queue->cancel(0xFFFFuLL << 48, cellIoSubsystem << 48);
}

void CellIo::drain(FnRef<void(ResidentSlot, mref<Result<DecodedArchive, diag::Diagnostics>>)> fn_) {
	auto results = decltype(_results) {};
	::hg::withLock(_mtx, [&] { results.swap(_results); });
	for (auto& [slot, result] : results) {
		fn_(slot, ::hg::move(result));
	}
}

bool CellIo::idle(const ResidentSlot slot_) const {
	concurrent::SpinLock lock { _mtx };
	const auto it = _slots.find(static_cast<u32>(slot_));
	return it == _slots.end() || it->second.running == 0u;
}

Vector<CellIoRange> CellIo::requests() const {
	concurrent::SpinLock lock { _mtx };
	return _requests;
}

u64 CellIo::peakBytesInFlight() const noexcept {
	return _peakBytesInFlight.load();
}

u32 CellIo::liveBuffers() const noexcept {
	return _liveBuffers.load();
}

void CellIo::run(const ResidentSlot slot_, ref<const Job> job_) {
	const auto path = job_.path.string();

	auto opened = ::hg::await(_io.open(job_.path, io::IoOpenMode::eUnbuffered));
	if (not opened.has_value()) {
		push(slot_, loadFailed(std::format("cannot open cell package '{}'", path)));
		return;
	}
	const auto file = opened.value();

	const auto readGroup = [&](const resource::ArchiveGuid guid_, const u64 offset_, const u64 size_) {
		auto bytes = read(slot_, file, offset_, size_);
		if (not bytes.ok) {
			push(slot_, loadFailed(std::format("cannot read cell group of '{}'", path)));
			return false;
		}
		auto count = decodeGroup(bytes.bytes);
		if (not count.has_value()) {
			push(slot_, Unexpected<diag::Diagnostics> { ::hg::move(count.error()) });
			return true;
		}
		push(
			slot_,
			DecodedArchive {
				.archive = guid_,
				.offset = offset_,
				.size = size_,
				.content = DecodedGroup { .bytes = ::hg::move(bytes.bytes), .recordCount = count.value() }
			}
		);
		return true;
	};

	if (job_.archive.has_value()) {
		std::ignore = readGroup(job_.archive.value(), job_.offset, job_.size);
		return;
	}

	auto sized = ::hg::await(_io.size(file));
	if (not sized.has_value()) {
		push(slot_, loadFailed(std::format("cannot size cell package '{}'", path)));
		return;
	}

	auto blob = SparseBlob { sized.value() };
	auto slots = read(slot_, file, 0uLL, resource::packageContentBaseV2);
	if (not slots.ok) {
		push(slot_, loadFailed(std::format("cannot read package header of '{}'", path)));
		return;
	}
	blob.add(0uLL, ::hg::move(slots.bytes));

	auto active = storage::package::readActiveSlot(blob);
	if (not active.has_value()) {
		push(slot_, Unexpected<diag::Diagnostics> { diag::Diagnostics { storage::package::toDiagnostic(active.error(), String { path }) } });
		return;
	}

	const auto& header = active.value().slot.header;
	if (header.indexSize > storage::package::maxIndexBytes) {
		push(slot_, malformed(std::format("package index of '{}' exceeds the limit", path)));
		return;
	}
	auto index = read(slot_, file, header.indexOffset, header.indexSize);
	if (not index.ok) {
		push(slot_, loadFailed(std::format("cannot read package index of '{}'", path)));
		return;
	}
	blob.add(header.indexOffset, ::hg::move(index.bytes));

	auto linker = storage::package::readLinker(blob, active.value());
	if (not linker.has_value()) {
		push(slot_, Unexpected<diag::Diagnostics> { diag::Diagnostics { storage::package::toDiagnostic(linker.error(), String { path }) } });
		return;
	}

	/*
	 * Cell archives carry their real encoding, so the header is told apart by its class tag, not by an archive type.
	 * shortcut: probes encoded archives lowest offset first (the writer stores the header first), a foreign layout may read a group extra; upgrade when the index names the header.
	 */
	auto candidates = Vector<resource::package::ReadonlyLinkedArchive> {};
	for (const auto& [guid, linked] : linker.value()) {
		if (linked.header.type == resource::ArchiveType::eSerializedStructure || linked.header.type == resource::ArchiveType::eSerializedLayout) {
			candidates.push_back(linked);
		}
	}
	std::ranges::sort(candidates, [](const auto& l_, const auto& r_) { return l_.data.offset < r_.data.offset; });

	auto found = Opt<resource::package::ReadonlyLinkedArchive> {};
	auto cellHeader = Result<CellHeader, diag::Diagnostics> { malformed(std::format("cell package '{}' has no header archive", path)) };
	auto headerOffset = 0uLL;
	auto headerSize = 0uLL;
	auto firstProblem = Opt<diag::Diagnostics> {};
	for (const auto& candidate : candidates) {
		headerOffset = resource::packageContentBaseV2 + static_cast<u64>(candidate.data.offset);
		headerSize = static_cast<u64>(candidate.data.size);
		auto headerBytes = read(slot_, file, headerOffset, headerSize);
		if (not headerBytes.ok) {
			push(slot_, loadFailed(std::format("cannot read cell header of '{}'", path)));
			return;
		}

		auto span = std::span<_::byte> { headerBytes.bytes };
		auto archive = resource::MemoryReadonlyArchive { span };
		archive.setType(candidate.header.type);
		auto probed = readCellHeader(archive);
		if (probed.has_value()) {
			found = candidate;
			cellHeader = ::hg::move(probed);
			break;
		}
		if (not firstProblem.has_value()) {
			firstProblem = ::hg::move(probed.error());
		}
	}
	if (not found.has_value()) {
		push(slot_, Unexpected<diag::Diagnostics> { firstProblem.has_value() ? ::hg::move(*firstProblem) : ::hg::move(cellHeader.error()) });
		return;
	}
	/* Nearest first: a group ranks by the distance of its leaf bounds to the focus, unranked groups keep header order at the end. */
	auto rank = Vector<f32>(cellHeader.value().groups.size(), std::numeric_limits<f32>::max());
	for (const auto& node : cellHeader.value().hierarchy) {
		if (node.group >= rank.size()) {
			continue;
		}

		const auto delta = node.bounds.center() - job_.focus;
		const auto& extent = node.bounds.extent();
		const auto x = std::max(std::abs(delta.x) - extent.x, 0.F);
		const auto y = std::max(std::abs(delta.y) - extent.y, 0.F);
		const auto z = std::max(std::abs(delta.z) - extent.z, 0.F);
		rank[node.group] = std::min(rank[node.group], x * x + y * y + z * z);
	}

	auto order = Vector<u32>(rank.size());
	std::iota(order.begin(), order.end(), 0u);
	std::ranges::stable_sort(order, std::less {}, [&](const u32 idx_) { return rank[idx_]; });

	/* The render class is always requested; later classes filter here. */
	const auto groups = cellHeader.value().groups;
	push(
		slot_,
		DecodedArchive { .archive = found->header.guid, .offset = headerOffset, .size = headerSize, .content = ::hg::move(cellHeader.value()) }
	);

	/* shortcut: groups are read and decoded one after another in this job, one decode task per batch with W03.15. */
	for (const auto idx : order) {
		const auto& group = groups[idx];
		const auto linked = linker.value().get(group.archive);
		if (not linked.has_value()) {
			push(slot_, malformed(std::format("cell package '{}' lacks a group archive the header names", path)));
			continue;
		}
		/* A failed read means io trouble or a cancel; later groups would fail the same way. */
		if (not readGroup(group.archive, resource::packageContentBaseV2 + static_cast<u64>(linked->data.offset), static_cast<u64>(linked->data.size))) {
			break;
		}
	}
}

void CellIo::spawn(const ResidentSlot slot_, mref<Job> job_) {
	::hg::withLock(_mtx, [&] {
		auto& state = _slots[static_cast<u32>(slot_)];
		/* Caller contract: a busy slot would drop the new job's results through its cancel flag. */
		::hg::assertrt(state.running == 0u);
		++state.running;
		state.cancelled = false;
	});

	_jobs.add();
	scheduler::exec(
		[this, slot_, job = ::hg::move(job_)]() {
			run(slot_, job);
			::hg::withLock(_mtx, [&] { --_slots[static_cast<u32>(slot_)].running; });
			/* Last: ~CellIo may run afterwards. */
			_jobs.done();
		}
	);
}

void CellIo::push(const ResidentSlot slot_, mref<Result<DecodedArchive, diag::Diagnostics>> result_) {
	concurrent::SpinLock lock { _mtx };
	if (_slots[static_cast<u32>(slot_)].cancelled) {
		return;
	}
	_results.emplace_back(slot_, ::hg::move(result_));
}

CellIo::Read CellIo::read(const ResidentSlot slot_, ref<const Arci<io::IoFile>> file_, const u64 offset_, const u64 size_) {
	auto out = Read {};
	if (::hg::withLock(_mtx, [&] { return _slots[static_cast<u32>(slot_)].cancelled; })) {
		return out;
	}
	out.bytes.resize(static_cast<size_t>(size_));

	/* shortcut: sector rounding and splitting duplicate IoFileBlob.cpp, move into the W03.7 chunk reader (W03.15). */
	const auto alignment = static_cast<u64>(file_->alignment());
	const auto first = offset_ / alignment * alignment;
	const auto last = (offset_ + size_ + alignment - 1uLL) / alignment * alignment;
	const auto chunkMax = std::max(cellIoRequestMaxBytes / alignment * alignment, alignment);

	for (auto at = first; at < last;) {
		const auto chunk = std::min(chunkMax, last - at);

		/* Gate on the aligned size; an idle queue always admits one chunk. */
		for (;;) {
			auto current = _bytesInFlight.load();
			if (current != 0uLL && current + chunk > _cellBytesInFlight) {
				pause();
				continue;
			}
			if (_bytesInFlight.compare_exchange_weak(current, current + chunk)) {
				auto peak = _peakBytesInFlight.load();
				while (peak < current + chunk && not _peakBytesInFlight.compare_exchange_weak(peak, current + chunk)) {}
				break;
			}
		}

		auto buffer = Arci<AlignedBuffer>::create(chunk, static_cast<u32>(alignment), _liveBuffers, _jobs);
		const auto data = buffer->span();
		/* Test observation only, so a running streamer must not grow it. */
		::hg::withLock(
			_mtx,
			[&] {
				if (_requests.size() < requestLogMax) {
					_requests.emplace_back(CellIoRange { .offset = at, .size = chunk });
				}
			}
		);

		auto batch = Vector<io::IoRequest> {};
		batch.emplace_back(
			io::IoRequest {
				.op = io::IoOp::eRead,
				.file = file_,
				.offset = at,
				.buffer = data,
				.tag = cellIoTag(slot_),
				.keepAlive = Arci<AlignedBuffer> { buffer }.into<io::IoKeepAlive>()
			}
		);
		auto done = ::hg::await(_queue->submit(::hg::move(batch)));
		_bytesInFlight.fetch_sub(chunk);

		if (not done.has_value() || done.value().empty()) {
			return out;
		}
		const auto& completion = done.value().front();
		if (completion.status != io::IoStatus::eDone && completion.status != io::IoStatus::eShort) {
			return out;
		}
		if (::hg::withLock(_mtx, [&] { return _slots[static_cast<u32>(slot_)].cancelled; })) {
			return out;
		}

		/* Copy the overlap of this chunk with the requested window; a short read past eof leaves zeros. */
		const auto lo = std::max(at, offset_);
		const auto hi = std::min(at + std::min<u64>(chunk, completion.bytes), offset_ + size_);
		if (lo < hi) {
			std::memcpy(out.bytes.data() + (lo - offset_), data.data() + (lo - at), static_cast<size_t>(hi - lo));
		}
		at += chunk;
	}

	out.ok = true;
	return out;
}
