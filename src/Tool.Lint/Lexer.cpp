module;

#include <Engine.Common/String/Utf8String.hpp>

module Tool.Lint;

import Engine.Common;
import Engine.Diagnostics;

import :Lexer;

using namespace hg::tool::lint;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] bool isDigit(const char char_) noexcept;

	/* bytes of non-ASCII characters count as letters */
	[[nodiscard]] bool isWord(const char char_) noexcept;

	[[nodiscard]] size_t wordEnd(const StringView text_, size_t offset_) noexcept;

	[[nodiscard]] size_t numberEnd(const StringView text_, size_t offset_) noexcept;

	/* offset_ is at the opening quote, `npos` if unterminated */
	[[nodiscard]] size_t quotedEnd(const StringView text_, size_t offset_) noexcept;

	/* offset_ is at the opening quote, `npos` if unterminated */
	[[nodiscard]] size_t rawEnd(const StringView text_, const size_t offset_);
}

Lexeme hg::tool::lint::lex(const StringView text_, const size_t offset_) {
	const auto rest = text_.substr(offset_);
	const auto current = rest.front();
	const auto terminated = [](const TokenKind kind_, const size_t end_, ref<const diag::DiagnosticCodeInfo> code_) {
		return Lexeme { kind_, end_, end_ == StringView::npos ? &code_ : nullptr };
	};

	if (rest.starts_with("//")) {
		auto end = offset_;
		while (end < text_.size() && text_[end] != '\n') {
			const auto spliced = spliceEnd(text_, end);
			end = spliced != end ? spliced : end + 1;
		}

		return { TokenKind::eComment, end, nullptr };
	}

	if (rest.starts_with("/*")) {
		for (auto star = text_.find('*', offset_ + 2); star != StringView::npos; star = text_.find('*', star + 1)) {
			auto slash = star + 1;
			while (slash < text_.size() && spliceEnd(text_, slash) != slash) {
				slash = spliceEnd(text_, slash);
			}

			if (slash < text_.size() && text_[slash] == '/') {
				if (slash != star + 1) {
					return { TokenKind::eComment, StringView::npos, &codes::lint("split-comment") };
				}

				return { TokenKind::eComment, slash + 1, nullptr };
			}
		}

		return terminated(TokenKind::eComment, StringView::npos, codes::lint("unterminated-comment"));
	}

	if (isDigit(current) || (current == '.' && rest.size() > 1 && isDigit(rest[1]))) {
		return { TokenKind::eNumber, numberEnd(text_, offset_), nullptr };
	}

	// a literal, possibly behind its prefix
	const auto word = wordEnd(text_, offset_);
	const auto prefix = text_.substr(offset_, word - offset_);
	const auto quote = word < text_.size() ? text_[word] : '\0';
	const auto plain = prefix.empty() || prefix == "u8" || prefix == "u" || prefix == "U" || prefix == "L";
	const auto raw = prefix == "R" || prefix == "u8R" || prefix == "uR" || prefix == "UR" || prefix == "LR";

	if ((raw && quote == '"') || (plain && (quote == '"' || quote == '\''))) {
		const auto isString = quote == '"';
		auto end = raw ? rawEnd(text_, word) : quotedEnd(text_, word);
		// a user-defined literal's suffix belongs to it
		if (end != StringView::npos) {
			end = wordEnd(text_, end);
		}

		return terminated(
			isString ? TokenKind::eString : TokenKind::eCharacter,
			end,
			isString ? codes::lint("unterminated-string") : codes::lint("unterminated-character")
		);
	}

	if (not prefix.empty()) {
		return { TokenKind::eIdentifier, word, nullptr };
	}

	// after an odd run of `-` this one closes a `--`, as in `n-->0`
	const auto dashes = [&] { return offset_ - (text_.substr(0, offset_).find_last_not_of('-') + 1); };
	// only the last `-` of a run looks back, so a long run is read once
	const auto pair = rest.starts_with("::") || (rest.starts_with("->") && dashes() % 2 == 0);
	return { TokenKind::ePunctuation, offset_ + (pair ? 2 : 1), nullptr };
}

size_t hg::tool::lint::directiveEnd(const StringView text_, size_t offset_) {
	while (
		offset_ < text_.size() && text_[offset_] != '\n' && not isComment(text_, offset_) &&
		not isSplitComment(text_, offset_)
	) {
		const auto spliced = spliceEnd(text_, offset_);
		if (spliced != offset_) {
			offset_ = spliced;
			continue;
		}

		if (isBlank(text_[offset_])) {
			++offset_;
			continue;
		}

		// a lone quote is legal here (`#error don't`)
		const auto lexeme = lex(text_, offset_);
		offset_ = lexeme.failure != nullptr ? offset_ + 1 : lexeme.end;
	}

	return offset_;
}

size_t hg::tool::lint::spliceEnd(const StringView text_, const size_t offset_) noexcept {
	if (text_[offset_] != '\\') {
		return offset_;
	}

	auto i = offset_ + 1;
	while (i < text_.size() && isBlank(text_[i])) {
		++i;
	}

	return i < text_.size() && text_[i] == '\n' ? i + 1 : offset_;
}

bool hg::tool::lint::isComment(const StringView text_, const size_t offset_) noexcept {
	const auto rest = text_.substr(offset_);
	return rest.starts_with("//") || rest.starts_with("/*");
}

bool hg::tool::lint::isSplitComment(const StringView text_, const size_t offset_) noexcept {
	if (text_[offset_] != '/') {
		return false;
	}

	auto i = offset_ + 1;
	while (i < text_.size() && spliceEnd(text_, i) != i) {
		i = spliceEnd(text_, i);
	}

	return i != offset_ + 1 && i < text_.size() && (text_[i] == '/' || text_[i] == '*');
}

bool hg::tool::lint::isBlank(const char char_) noexcept {
	return char_ == ' ' || char_ == '\t' || char_ == '\r' || char_ == '\v' || char_ == '\f';
}

/**/

namespace {
	bool isDigit(const char char_) noexcept {
		return char_ >= '0' && char_ <= '9';
	}

	bool isWord(const char char_) noexcept {
		return isDigit(char_) || (char_ >= 'a' && char_ <= 'z') || (char_ >= 'A' && char_ <= 'Z') || char_ == '_' ||
			char_ == '$' || static_cast<u8>(char_) >= 0x80;
	}

	size_t wordEnd(const StringView text_, size_t offset_) noexcept {
		while (offset_ < text_.size() && isWord(text_[offset_])) {
			++offset_;
		}

		return offset_;
	}

	size_t numberEnd(const StringView text_, size_t offset_) noexcept {
		while (offset_ < text_.size()) {
			const auto current = text_[offset_];
			const auto next = offset_ + 1 < text_.size() ? text_[offset_ + 1] : '\0';
			const auto exponent = current == 'e' || current == 'E' || current == 'p' || current == 'P';

			if ((exponent && (next == '+' || next == '-')) || (current == '\'' && isWord(next))) {
				offset_ += 2;

			} else if (isWord(current) || current == '.') {
				++offset_;

			} else {
				break;
			}
		}

		return offset_;
	}

	size_t quotedEnd(const StringView text_, size_t offset_) noexcept {
		const auto quote = text_[offset_++];
		while (offset_ < text_.size() && text_[offset_] != '\n') {
			if (text_[offset_] == quote) {
				return offset_ + 1;
			}

			const auto spliced = spliceEnd(text_, offset_);
			if (spliced != offset_) {
				offset_ = spliced;
				continue;
			}

			offset_ += text_[offset_] == '\\' ? 2 : 1;
		}

		return StringView::npos;
	}

	size_t rawEnd(const StringView text_, const size_t offset_) {
		const auto open = text_.find('(', offset_ + 1);
		if (open == StringView::npos) {
			return StringView::npos;
		}

		auto closing = String { ")" };
		closing.append(text_.substr(offset_ + 1, open - offset_ - 1));
		closing.push_back('"');

		const auto found = text_.find(closing, open + 1);
		return found == StringView::npos ? StringView::npos : found + closing.size();
	}
}
