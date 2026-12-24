import Engine.Cli;
import Engine.Common;
import Tool.Lint;

using namespace hg::tool::lint;
using namespace hg::engine::cli;
using namespace hg;

int main(int argc_, ptr<ptr<char>> argv_) {
	const auto tokens = tokensOf(argc_, argv_);
	const auto streams = Streams::standard();

	if (reportMissingInput(tokens, streams)) {
		return 2;
	}

	return run(
		tokens,
		"Heliogrim-Tool.Linter",
		streams,
		on<checkCommand, runCheck>,
		on<formatCommand, runFormat>,
		on<rulesCommand, runRules>
	);
}
