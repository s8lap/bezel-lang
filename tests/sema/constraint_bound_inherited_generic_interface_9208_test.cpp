// fix #9208 (spec §14.1 *Instantiation and its site*, §14.2 *Interface
// conformance* rules 1 and 3, v0.361): a type bound `where T: IEntity<K>`
// REFUSED a candidate that conforms to it through a GENERIC interface
// extension or a GENERIC implementor, because the conformance walk compared
// the bound against the inherited interface's DECLARED (open) spelling —
// `IEntity<K>` — instead of the spelling the INSTANTIATION gives it.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.1, *Instantiation and its site*).
//   "An instantiation of a generic declaration is the constructed type or
//    constructed member obtained by substituting type arguments for its type
//    parameters."
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, *Interface conformance* rule 1).
//   "T is a class that lists I (or any interface extending I) in its
//    inheritance clause"
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, *Interface conformance* rule 3).
//   "T is an interface that has I in its extension chain — either I is named
//    directly in T's inheritance clause, or T extends an interface that
//    itself conforms to I."
//
// THE TWO SHAPES. The inherited interface is read at the INSTANTIATION, so
// the walk must substitute the current node's own type parameters with the
// arguments of the instantiation it reached that node through:
//
//   shape 1 (a GENERIC interface extension) — `interface IFoo<K>: IEntity<K>`
//            and `class Z: IFoo<int>`: `Z` lists `IFoo<int>`, and `IFoo<int>`
//            extends `IEntity<int>`, so `Z` conforms to `IEntity<int>`.
//   shape 2 (a GENERIC implementor) — `class W<Q>: IEntity<Q>` given as the
//            argument `W<int>`: the implementor's inherited interface is
//            `IEntity<int>` at that instantiation.
//
// BEFORE THE FIX (MEASURED on `r30-c1` @ 1c10dfbaf):
//   probe.bzl:17:24: type argument `Z` does not satisfy the constraint
//   `where T: IEntity<int>` (§14.2)
//   probe.bzl:15:24: type argument `W` does not satisfy the constraint
//   `where T: IEntity<int>` (§14.2)
//
// — the bound's own type argument was substituted (#9052), but the INHERITED
// interface was not.
//
// ROWS. Both rows are RED on the base (the instantiation is refused) and
// GREEN with the fix. The must-still-refuse twin (`Repo<string, Z>`, whose
// candidate conforms to `IEntity<int>` and not to `IEntity<string>`) is
// base-green in the same wording and lives in the conformance corpus, not
// here.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer: detected") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
}

}  // namespace

// The 200-iteration loop, so the instantiation and the objects it owns are
// exercised hundreds of times under the sanitizer (a one-shot program can
// hide a wrong ABI or a leak).
constexpr const char* kLoop200 =
    "    for var i in 0..<200 do\n"
    "      using var z := new Z(i);\n"
    "      using var r := new Repo<int, Z>();\n"
    "    end for;\n";

// ── Row 1 (the issue's own repro, shape 1 — a GENERIC interface extension):
// `Repo<int, Z>` is ADMITTED (`Z` lists `IFoo<int>`, which extends
// `IEntity<int>`) and the program prints `ok`.
//
// RED on the base — "type argument `Z` does not satisfy the constraint
// `where T: IEntity<int>` (§14.2)" — GREEN with the fix.
BEZEL_TEST(constraint_bound_inherited_generic_interface_9208,
           issue_repro_generic_interface_extension_is_admitted) {
    const std::string src =
        "module M; "
        "public interface IEntity<K> "
        "  readonly property Id: K; "
        "end IEntity; "
        "public class User(id: int): IEntity<int> "
        "  public readonly property Id: int := id; "
        "end User; "
        "public interface IFoo<K>: IEntity<K> "
        "end IFoo; "
        "public class Z(id: int): IFoo<int> "
        "  public readonly property Id: int := id; "
        "end Z; "
        "public class Repo<K, T> where T: IEntity<K> "
        "end Repo; "
        "public class Program "
        "  public static method Main() "
        + std::string(kLoop200) +
        "    Console.WriteLine(\"ok\"); "
        "  end Main; "
        "end Program;";
    expectClean(runAot(src), 0, "ok\n");
}

// ── Row 2 (the issue's own repro, shape 2 — a GENERIC implementor):
// `Repo<int, W<int>>` is ADMITTED (`W<int>` lists `IEntity<int>`) and the
// program prints `ok`.
//
// RED on the base — "type argument `W` does not satisfy the constraint
// `where T: IEntity<int>` (§14.2)" — GREEN with the fix.
BEZEL_TEST(constraint_bound_inherited_generic_interface_9208,
           issue_repro_generic_implementor_is_admitted) {
    const std::string src =
        "module M; "
        "public interface IEntity<K> "
        "  readonly property Id: K; "
        "end IEntity; "
        "public class User(id: int): IEntity<int> "
        "  public readonly property Id: int := id; "
        "end User; "
        "public class W<Q>(id: Q): IEntity<Q> "
        "  public readonly property Id: Q := id; "
        "end W; "
        "public class Repo<K, T> where T: IEntity<K> "
        "end Repo; "
        "public class Program "
        "  public static method Main() "
        "    for var i in 0..<200 do\n"
        "      using var r := new Repo<int, W<int>>();\n"
        "    end for;\n"
        "    Console.WriteLine(\"ok\"); "
        "  end Main; "
        "end Program;";
    expectClean(runAot(src), 0, "ok\n");
}
