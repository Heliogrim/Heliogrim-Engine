# Finds thrown class types whose exception description lost the copy constructor (llvm/llvm-project#53486) and that `Engine.ExceptionAnchor` misses.
# clang-cl keeps that constructor out of BMIs and PCHs, so `std::exception_ptr` copies such an object byte by byte and frees its members twice.
# python tools/check-exception-copy.py [--nm <llvm-nm>] <build dir> ; prints the types the anchor misses, exit 1 if any
import argparse, collections, concurrent.futures, os, re, subprocess, sys

ANCHOR = 'Engine.ExceptionAnchor.dir'
# Trivially copyable, so the description never names a copy constructor.
TRIVIAL = {'ClassUniqueToAlwaysTrue@'}
# `_CT` describes one catchable type, `_CTA` lists all of them for a thrown type.
DESCRIPTION = re.compile(r' _CT\?\?_R0(\?A[UV]\S*?@@)@8(\?\?\S+Z)?\d+$')
THROWN = re.compile(r' _CTA\d+(\?A[UV]\S*@@)$')


def thrown_types(lines):
    """Per thrown class type of one object: does its description name the copy constructor?"""
    copied = {match[1]: bool(match[2]) for line in lines if (match := DESCRIPTION.search(line))}
    return {match[1]: copied.get(match[1], False) for line in lines if (match := THROWN.search(line))}


def scan(nm, objects):
    out = subprocess.run([nm, '-A', *objects], capture_output=True, text=True, errors='replace')
    if out.returncode:
        sys.exit(out.stderr)
    # -A prefixes every line with `<object>: `
    lines = collections.defaultdict(list)
    for line in out.stdout.splitlines():
        if ' _CT' in line:
            path, _, symbol = line.rstrip().rpartition(': ')
            lines[path].append(' ' + symbol)
    return {path: thrown_types(symbols) for path, symbols in lines.items()}


def covered_types(found):
    """Types the anchor repairs. The linker keeps the first description, and `link_exception_anchor` puts `DiagnosticAnchor` second."""
    first = {}
    for path in sorted((path for path in found if ANCHOR in path), key=lambda path: 'DiagnosticAnchor' in path):
        for kind, copied in found[path].items():
            first.setdefault(kind, copied)
    return {kind for kind, copied in first.items() if copied}


def self_test():
    broken = [' 0 R _CT??_R0?AVruntime_error@std@@@824', ' 0 R _CT??_R0?AVexception@std@@@824', ' 0 R _CTA2?AVruntime_error@std@@']
    assert thrown_types(broken) == {'?AVruntime_error@std@@': False}
    good = [' 0 R _CT??_R0?AVruntime_error@std@@@8??0runtime_error@std@@QEAA@AEBV01@@Z24', ' 0 R _CTA2?AVruntime_error@std@@']
    assert thrown_types(good) == {'?AVruntime_error@std@@': True}
    assert thrown_types([' 0 R _CT??_R0?AUOwn@@@840', ' 0 R _CTA1?AUOwn@@']) == {'?AUOwn@@': False}
    assert thrown_types([' 0 R _CT??_R0H@84', ' 0 R _CTA1H']) == {}
    diagnostic, main = f'{ANCHOR}/DiagnosticAnchor.cpp.obj', f'{ANCHOR}/ExceptionAnchor.cpp.obj'
    assert covered_types({diagnostic: {'A': False, 'B': True}, main: {'A': True}, 'other.obj': {'C': True}}) == {'A', 'B'}
    assert covered_types({diagnostic: {'A': True}, main: {'A': False}}) == set()


def main():
    self_test()
    parser = argparse.ArgumentParser()
    parser.add_argument('--nm', default='llvm-nm')
    parser.add_argument('root')
    args = parser.parse_args()

    objects = [os.path.join(path, name) for path, _, names in os.walk(args.root) for name in names if name.endswith('.obj')]
    batches = [objects[at:at + 40] for at in range(0, len(objects), 40)]
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        found = {path: types for part in pool.map(lambda batch: scan(args.nm, batch), batches) for path, types in part.items()}
    covered = covered_types(found)
    if not covered:
        sys.exit(f'no {ANCHOR} objects below {args.root}, build Engine.ExceptionAnchor first')
    missing = collections.defaultdict(list)
    for path, types in found.items():
        for kind, copied in types.items():
            if not copied and kind not in covered and not any(name in kind for name in TRIVIAL):
                missing[kind].append(path)
    for kind, paths in sorted(missing.items()):
        print(f'{kind}: no copy constructor in {len(paths)} objects and not in the anchor, e.g. {min(paths)}')
    print(f'{len(objects)} objects, {len(missing)} types to add to the anchor (or to TRIVIAL, if trivially copyable)')
    sys.exit(bool(missing))


main()
