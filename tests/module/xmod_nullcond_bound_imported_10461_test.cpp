// fix #10461 (§14.2 / §7.5 / §7.10 / §2.8.2, v0.361): a `?.` BOUND call on a
// nullable type-parameter receiver IR-FAILED when the bound's INTERFACE was
// declared in an IMPORTED module.
//
// THE DEFECT. §7.5: "`x?.M` returns null if `x` is null; otherwise it performs
// the access" — the SAME access the `.` spelling performs, so the two
// spellings must agree. The `?.` spelling's RESULT SHAPE was computed inside
// a block gated on the callee carrying an `ast::MethodDecl`:
//
//   if (auto* md0 = dynamic_cast<const ast::MethodDecl*>(ms->decl)) { … }
//
// An IMPORTED method has NO AST decl (the loader reconstructs the symbol from
// the metadata and attaches a decl only for a body it re-parses), so at an
// imported interface's bound call the whole block was skipped: the
// interface's own type parameter stayed ERASED (the i32 placeholder) and the
// shape was built from it — the §7.5 nullable-VALUE carrier `{i8, i32}` — in a
// function whose declared result is `string?` (a `ptr`). The IR verifier
// rejects it:
//
//   Function return type does not match operand type of return inst!
//     ret { i8, i32 } %11
//    ptrInvalid InsertValueInst operands!
//     %12 = insertvalue { i8, i32 } { i8 1, i32 undef }, ptr %8, 1
//   bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// The CALL itself was already typed correctly (the call site installs the same
// environment a second time, ungated), so the call returned a `ptr` and the
// surrounding code tried to lift it into the `{i8, i32}` carrier.
//
// MEASURED on the base (`r30-c1`): the cross-module program below is REJECTED
// with the IR-verification error above; the SAME program in ONE module — and
// the cross-module `.` spelling, whose receiver-binding arm is not gated on
// the decl — compile and print `n!`.
//
// §2.8.2: "An external instantiation behaves identically to a same-module
// instantiation of the same generic at the same arguments."
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379); the build order is derived from the
// modules' own `import` declarations.
//
// The 200-iteration loop is the leak oracle's instrument: the `?.` call
// mints a string per iteration, so a leak of it is visible to LeakSanitizer
// under the forced-ASan leg (`BEZEL_AOT_FORCE_SANITIZE=address`) instead of
// hiding under one allocation's noise.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

namespace bezel::module {

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The IMPORTED module: the generic interface IGet<T> and the class CS that
// implements it at `IGet<string>`.
const char* kLib =
    "module Lib; "
    "public interface IGet<T> "
    "  method Get(x: T): T; "
    "end IGet; "
    "public class CS: IGet<string> "
    "  public constructor() end constructor; "
    "  public method Get(x: string): string "
    "    return x + \"!\"; "
    "  end Get; "
    "end CS; ";

// The consumer: the issue's repro, with the loop the leak oracle needs.
// `DN<E>` is a bound call on a nullable TYPE-PARAMETER receiver; `e?.Get("n")`
// is the `?.` spelling of it.
std::string kApp(const std::string& receiverClass) {
    return "module App; import Lib; "
           "public class Prog "
           "  static method DN<E>(e: E?): string? where E: IGet<string> "
           "    return e?.Get(\"n\"); "
           "  end DN; "
           "  public static method Main(): int "
           "    for var i in 0..<200 do "
           "      Console.WriteLine(DN<" + receiverClass +
           ">(new " + receiverClass + "()) ?? \"null\"); "
           "    end for; "
           "    return 0; "
           "  end Main; "
           "end Prog; ";
}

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

// The program ran to completion: it compiled (not a toolchain skip, not an
// unrelated failure), the sanitizer leg really ran, it exited normally with
// the program's own exit code and the exact expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// 200 lines of `n!` — the `?.` call's result, once per iteration.
std::string expectedOutput() {
    std::string out;
    for (int i = 0; i < 200; ++i) {
        out += "n!\n";
    }
    return out;
}

}  // namespace

// §14.2 / §7.5 / §2.8.2: the ISSUE'S REPRO. The bound's interface `IGet` and
// the receiver class `CS` are both declared in the IMPORTED module.
//
// BEFORE the fix: the consumer is REJECTED — the `?.` result shape is built
// from the ERASED interface type parameter, and the IR verifier rejects the
// `ret { i8, i32 }` in a function whose result is `string?`.
//
// AFTER the fix: the program runs, prints `n!` 200 times and exits 0.
BEZEL_TEST(xmod_nullcond_bound_imported_10461,
           imported_interface_bound_nullcond_call_prints_n_bang) {
    JitResult r = runAotModules({ModuleSource{"Lib", kLib},
                                  ModuleSource{"App", kApp("CS")}},
                                 "App");
    expectClean(r, 0, expectedOutput());
}

// The SAME defect with the RECEIVER class declared in the CONSUMER's own
// module and only the INTERFACE imported: the trigger is the imported
// INTERFACE (whose method carries no AST decl), not the imported class.
//
// BEFORE the fix: REJECTED, exactly as the row above.
//
// AFTER the fix: the program runs, prints `n!` 200 times and exits 0.
BEZEL_TEST(xmod_nullcond_bound_imported_10461,
           imported_interface_local_class_bound_nullcond_call_prints_n_bang) {
    const char* kLocalClass =
        "module App; import Lib; "
        "public class LocalCS: IGet<string> "
        "  public constructor() end constructor; "
        "  public method Get(x: string): string "
        "    return x + \"!\"; "
        "  end Get; "
        "end LocalCS; "
        "public class Prog "
        "  static method DN<E>(e: E?): string? where E: IGet<string> "
        "    return e?.Get(\"n\"); "
        "  end DN; "
        "  public static method Main(): int "
        "    for var i in 0..<200 do "
        "      Console.WriteLine(DN<LocalCS>(new LocalCS()) ?? \"null\"); "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end Prog; ";
    JitResult r = runAotModules({ModuleSource{"Lib", kLib},
                                  ModuleSource{"App", kLocalClass}},
                                 "App");
    expectClean(r, 0, expectedOutput());
}

}  // namespace bezel::module
