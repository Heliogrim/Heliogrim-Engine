#include <ryml/ryml.hpp>
#include <ryml/ryml_std.hpp>

/**/

#include "Frame.hpp"

#include "Codes.hpp"
#include "JsonWriter.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine::diag;
using namespace hg;

namespace {
	struct ParseFailure {
		Diagnostic diagnostic;
	};

	[[nodiscard]] ryml::csubstr cs(const std::string_view s_);

	[[noreturn]] void onRymlError(ptr<const char> msg_, const std::size_t len_, ryml::Location, ptr<void>); // NOLINT(void-pointer): ryml callback signature

	void parseMessage(const StringView line_, ref<ryml::Tree> tree_);

	[[nodiscard]] ryml::ConstNodeRef field(const ryml::ConstNodeRef node_, const std::string_view key_);

	[[nodiscard]] String textOf(const ryml::ConstNodeRef node_, const std::string_view key_);

	/* the array `argv` of params_ */
	[[nodiscard]] Vector<String> argumentsOf(const ryml::ConstNodeRef params_);

	/* writes the member `argv` */
	void writeArguments(ref<JsonWriter> writer_, ref<const Vector<String>> arguments_);

	template <typename Number_>
	[[nodiscard]] Number_ numberOf(const ryml::ConstNodeRef node_, const std::string_view key_);

	[[nodiscard]] Request readRequest(const ryml::ConstNodeRef root_);

	[[nodiscard]] Reply readReply(const ryml::ConstNodeRef root_);

	[[nodiscard]] Result<String, Diagnostic> finish(ref<JsonWriter> writer_);
}

Result<Request, Diagnostic> hg::editor::agent::parseRequest(const StringView line_) {
	try {
		auto tree = ryml::Tree { ryml::Callbacks { nullptr, nullptr, nullptr, &onRymlError } };
		parseMessage(line_, tree);
		return readRequest(tree.rootref());
	} catch (ref<const ParseFailure> failure) {
		return Unexpected<Diagnostic> { failure.diagnostic };
	}
}

Result<Reply, Diagnostic> hg::editor::agent::parseReply(const StringView line_) {
	try {
		auto tree = ryml::Tree { ryml::Callbacks { nullptr, nullptr, nullptr, &onRymlError } };
		parseMessage(line_, tree);
		return readReply(tree.rootref());
	} catch (ref<const ParseFailure> failure) {
		return Unexpected<Diagnostic> { failure.diagnostic };
	}
}

Result<String, Diagnostic> hg::editor::agent::writeRequest(ref<const Request> request_) {

	auto writer = JsonWriter {};
	writer.beginObject();
	writer.key("jsonrpc");
	writer.string("2.0");
	writer.key("id");
	writer.unsignedNumber(request_.id);
	writer.key("method");

	if (const auto* const connect = std::get_if<ConnectParams>(&request_.params)) {
		writer.string("connect");
		writer.key("params");
		writer.beginObject();
		writeArguments(writer, connect->argv);

	} else {
		const auto& run = std::get<RunParams>(request_.params);
		writer.string("run");
		writer.key("params");
		writer.beginObject();
		writer.key("session");
		writer.string(run.session);
		writeArguments(writer, run.argv);
	}

	writer.endObject();
	writer.endObject();
	return finish(writer);
}

Result<String, Diagnostic> hg::editor::agent::writeReply(ref<const Reply> reply_) {

	auto writer = JsonWriter {};
	writer.beginObject();
	writer.key("jsonrpc");
	writer.string("2.0");
	writer.key("id");
	if (reply_.id.has_value()) {
		writer.unsignedNumber(*reply_.id);

	} else {
		writer.null();
	}

	if (const auto* const error = std::get_if<ErrorResult>(&reply_.body)) {
		writer.key("error");
		writer.beginObject();
		writer.key("code");
		writer.number(error->code);
		writer.key("message");
		writer.string(error->message);

	} else if (const auto* const connect = std::get_if<ConnectResult>(&reply_.body)) {
		writer.key("result");
		writer.beginObject();
		writer.key("session");
		writer.string(connect->session);

	} else {
		const auto& run = std::get<RunResult>(reply_.body);
		writer.key("result");
		writer.beginObject();
		writer.key("exit");
		writer.number(run.exit);
		writer.key("out");
		writer.string(run.out);
		writer.key("err");
		writer.string(run.err);
	}

	writer.endObject();
	writer.endObject();
	return finish(writer);
}

/**/

namespace {
	ryml::csubstr cs(const std::string_view s_) {
		return ryml::csubstr { s_.data(), s_.size() };
	}

	void onRymlError(ptr<const char> msg_, const std::size_t len_, ryml::Location, ptr<void>) { // NOLINT(void-pointer): ryml callback signature
		throw ParseFailure {
			Diagnostic::error(codes::agt("malformed-frame"), String { msg_, len_ })
		};
	}

	void parseMessage(const StringView line_, ref<ryml::Tree> tree_) {

		if (line_.size() > maxFrameBytes) {
			throw ParseFailure { Diagnostic::error(codes::agt("frame-too-large"), "the frame exceeds 1 MiB") };
		}

		auto handler = ryml::EventHandlerTree { tree_.callbacks() };
		auto parser = ryml::Parser { &handler };
		ryml::parse_json_in_arena(&parser, ryml::csubstr { "frame" }, cs(line_), &tree_);

		const auto root = tree_.crootref();
		if (not root.is_map() || textOf(root, "jsonrpc") != "2.0") {
			throw ParseFailure { Diagnostic::error(codes::agt("malformed-frame"), "no JSON-RPC 2.0 message") };
		}
	}

	ryml::ConstNodeRef field(const ryml::ConstNodeRef node_, const std::string_view key_) {
		if (not node_.is_map()) {
			throw ParseFailure {
				Diagnostic::error(codes::agt("wrong-type"), std::format("no object around '{}'", key_))
			};
		}

		if (not node_.has_child(cs(key_))) {
			throw ParseFailure {
				Diagnostic::error(codes::agt("missing-field"), std::format("'{}' is missing", key_))
			};
		}

		return node_[cs(key_)];
	}

	String textOf(const ryml::ConstNodeRef node_, const std::string_view key_) {
		const auto node = field(node_, key_);
		if (not node.has_val() || not node.is_val_quoted()) {
			throw ParseFailure {
				Diagnostic::error(codes::agt("wrong-type"), std::format("'{}' is no string", key_))
			};
		}

		return String { node.val().str, node.val().len };
	}

	template <typename Number_>
	Number_ numberOf(const ryml::ConstNodeRef node_, const std::string_view key_) {
		const auto node = field(node_, key_);
		auto number = Number_ {};
		if (node.has_val() && not node.is_val_quoted()) {
			const auto* const last = node.val().str + node.val().len;
			const auto [end, error] = std::from_chars(node.val().str, last, number);
			if (error == std::errc {} && end == last) {
				return number;
			}
		}
		throw ParseFailure {
			Diagnostic::error(codes::agt("wrong-type"), std::format("'{}' is no integer in range", key_))
		};
	}

	Vector<String> argumentsOf(const ryml::ConstNodeRef params_) {

		const auto argv = field(params_, "argv");
		if (not argv.is_seq()) {
			throw ParseFailure { Diagnostic::error(codes::agt("wrong-type"), "'argv' is no array") };
		}

		auto arguments = Vector<String> {};
		for (const auto argument : argv.children()) {
			if (not argument.has_val() || not argument.is_val_quoted()) {
				throw ParseFailure { Diagnostic::error(codes::agt("wrong-type"), "'argv' holds a non-string") };
			}

			arguments.emplace_back(argument.val().str, argument.val().len);
		}
		return arguments;
	}

	void writeArguments(ref<JsonWriter> writer_, ref<const Vector<String>> arguments_) {

		writer_.key("argv");
		writer_.beginArray();
		for (const auto& argument : arguments_) {
			writer_.string(argument);
		}
		writer_.endArray();
	}

	Request readRequest(const ryml::ConstNodeRef root_) {

		const auto id = numberOf<u64>(root_, "id");
		const auto method = textOf(root_, "method");

		if (method == "connect") {
			return Request { id, ConnectParams { argumentsOf(field(root_, "params")) } };
		}

		if (method != "run") {
			throw ParseFailure { Diagnostic::error(codes::agt("unknown-method"), "only 'connect' and 'run' exist") };
		}

		const auto params = field(root_, "params");
		auto run = RunParams { textOf(params, "session"), {} };
		run.argv = argumentsOf(params);
		return Request { id, std::move(run) };
	}

	Reply readReply(const ryml::ConstNodeRef root_) {

		const auto idNode = field(root_, "id");
		auto id = Opt<u64> {};
		if (not idNode.has_val() || idNode.is_val_quoted() || idNode.val() != "null") {
			id = numberOf<u64>(root_, "id");
		}

		if (root_.has_child("error")) {
			const auto error = field(root_, "error");
			return Reply { id, ErrorResult { numberOf<s32>(error, "code"), textOf(error, "message") } };
		}

		const auto result = field(root_, "result");
		if (result.is_map() && result.has_child("session")) {
			return Reply { id, ConnectResult { textOf(result, "session") } };
		}

		return Reply {
			id,
			RunResult { numberOf<s32>(result, "exit"), textOf(result, "out"), textOf(result, "err") }
		};
	}

	Result<String, Diagnostic> finish(ref<JsonWriter> writer_) {
		auto line = writer_.take();
		line += '\n';
		if (line.size() > maxFrameBytes) {
			return Diagnostic::error(codes::agt("frame-too-large"), "the message exceeds 1 MiB, use a smaller page");
		}

		return line;
	}
}
