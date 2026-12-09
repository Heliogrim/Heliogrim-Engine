import Engine.Common;
import std;

using namespace hg;

static constexpr char delimiter = '-';

string hg::encodeGuid4228(cref<Guid> guid_) {
	std::stringstream ss {};
	ss << guid_.pre << delimiter << guid_.c0 << delimiter << guid_.c1 << delimiter << guid_.post;
	return ss.str();
}

Guid hg::decodeGuid4228(string_view str_) {

	Guid tmp {};

	const auto c0Idx = str_.find_first_of(delimiter, 1) + 1;
	const auto c1Idx = str_.find_first_of(delimiter, c0Idx) + 1;
	const auto postIdx = str_.find_first_of(delimiter, c1Idx) + 1;

	tmp.pre = std::stoul(string { str_.substr(0, c0Idx - 0 - 1) });
	tmp.c0 = std::stoi(string { str_.substr(c0Idx, c1Idx - c0Idx - 1) });
	tmp.c1 = std::stoi(string { str_.substr(c1Idx, postIdx - c1Idx - 1) });
	tmp.post = std::stoull(string { str_.substr(postIdx, string_view::npos) });

	return tmp;
}

Opt<Guid> hg::try_decode_guid4228(string_view str_) {
	Guid guid {};
	const auto part = [&str_](auto& out_, const bool last_) {
		const auto end = last_ ? str_.size() : str_.find('-');
		if (end == StringView::npos || end == 0uLL) {
			return false;
		}

		const auto [ptr, ec] = std::from_chars(str_.data(), str_.data() + end, out_);
		if (ec != std::errc {} || ptr != str_.data() + end) {
			return false;
		}

		str_.remove_prefix(last_ ? end : end + 1uLL);
		return true;
	};

	if (part(guid.pre, false) && part(guid.c0, false) && part(guid.c1, false) && part(guid.post, true)) {
		return Some(guid);
	}

	return None;
}
