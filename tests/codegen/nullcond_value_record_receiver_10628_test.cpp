// Codegen — #10628 / §7.5, §26.5 rule 2, §26.1, §9.4, §9.2, §14.1 (v0.361).
//
// THE DEFECT. A null-conditional CALL at a NON-NULLABLE value-typed (RECORD)
// receiver lowers to NOTHING: the call is dropped, the enclosing store is
// degraded to a zero behind codegen's #2434 note, and the program prints
// nothing — while the `.` spelling of the SAME member on the SAME receiver
// performs the access.
//
// §7.5 (v0.361): "`x?.M` returns null if `x` is null; otherwise it performs the
// access. The result type is always nullable". §26.5 rule 2: the member is
// resolved as `x.M` does, at the receiver's underlying non-nullable type. The
// receiver here is NOT nullable, so it is never null: the access always
// performs and the result is the member's value lifted to nullable.
//
// MECHANISM (MEASURED from the source). `lowerNullCondCall`
// (src/codegen/LlvmBackend_Calls2.cpp) admits a VALUE-shaped receiver only
// when the callee's own `this` IS that value — the `valueRecv` arm added for
// #9243, which serves `extension` methods. A RECORD (or CHOICE) member takes
// its `this` by POINTER (§26.1 / CG29: `this` is the ADDRESS of the by-value
// receiver; §9.4: `this` binds a borrow of the receiver value), so
// `calleeThisTy` was unset for it, `valueRecv` was false, and the receiver —
// a plain struct value, not a pointer — tripped the "fail-fast on
// non-pointer" guard: the function returned `nullptr`, i.e. the `?.` call
// lowered to NOTHING.
//
// The SECOND shape of the same defect: a receiver typed at a NON-NULLABLE
// type parameter (`e: E where E: IGet<string>`, E := `R<string>`) was never
// resolved to its CONCRETE type (§14.1), so the §9.2 devirtualisation to the
// value type's OWN member never ran and the member stayed the INTERFACE's
// own — the very same fail-fast, reached the same way.
//
// MEASURED pre-fix (r30-c1 @ a58e4fadea), `bezelc` on the issue's literal
// repros:
//   Repro A (a directly-typed record receiver) — the program compiled, printed
//     "-" and exited 0, with the note "internal: lowerLocalDecl's initializer
//     expression failed to lower to a value for this local's slot (degraded to
//     a zero-initialized value) — #2434";
//   Repro B (a non-nullable type-parameter receiver) — the program compiled,
//     printed "-" and exited 0, with the note "internal: return-value
//     expression failed to lower to a value (degraded to a zero/null return
//     value) — #2491";
//   the `.` spelling of BOTH repros printed "q" and exited 0.
//
// ORACLE. `runAot` (the strict AOT path — fork-isolated Driver::compileFile +
// clang link + native exec; never the deprecated in-process JIT harness). 200
// iterations, exact stdout, exact exit code, and the ASan / LeakSanitizer
// legs (`assertNoLeak`).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited with the program's own
// exit code, it printed EXACTLY the expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's Repro A, verbatim: a null-conditional CALL at a directly-typed,
// NON-NULLABLE record receiver. §26.5 rule 2 resolves the member as `r.Get`
// does, and §7.5 performs the access (the receiver is never null).
//
// MEASURED pre-fix (r30-c1 @ a58e4fadea): printed "-", exit 0, with the
// #2434 "initializer expression failed to lower to a value" note.
BEZEL_TEST(nullcond_value_record_receiver_10628,
           nullcond_call_at_non_nullable_record_receiver_spec_7_5) {
    JitResult r = runAot(
        "module M; "
        "public record R<T>(tag: T) "
        "  public method Get(x: T): T return x; end Get; "
        "end R; "
        "public class Prog "
        "  public static method Main() "
        "    for var i in 0..<200 do "
        "      var r := new R<string>(\"!\"); "
        "      if i = 199 then "
        "        var a := r?.Get(\"q\"); "
        "        Console.WriteLine(a ?? \"-\"); "
        "      end if; "
        "    end for; "
        "  end Main; "
        "end Prog;");
    expectClean(r, 0, "q\n");
}

// The issue's Repro B, verbatim: a null-conditional CALL at a NON-NULLABLE
// type-parameter receiver bound to a record interface. The receiver is a
// value-typed (record) instantiation under the active monomorphization
// (§14.1), and §9.2 dispatches the member statically to the value type's
// own member.
//
// MEASURED pre-fix (r30-c1 @ a58e4fadea): printed "-", exit 0, with the
// #2491 "return-value expression failed to lower to a value" note.
BEZEL_TEST(nullcond_value_record_receiver_10628,
           nullcond_call_at_bound_record_type_parameter_spec_14_1) {
    JitResult r = runAot(
        "module M; "
        "public interface IGet<T> method Get(x: T): T; end IGet; "
        "public record R<T>(tag: T): IGet<T> "
        "  public method Get(x: T): T return x; end Get; "
        "end R; "
        "public class Prog "
        "  static method DN<E>(e: E): string? where E: IGet<string> "
        "    return e?.Get(\"q\"); end DN; "
        "  public static method Main() "
        "    for var i in 0..<200 do "
        "      var r := new R<string>(\"!\"); "
        "      if i = 199 then "
        "        var a := DN<R<string>>(r); "
        "        Console.WriteLine(a ?? \"-\"); "
        "      end if; "
        "    end for; "
        "  end Main; "
        "end Prog;");
    expectClean(r, 0, "q\n");
}
