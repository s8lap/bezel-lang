// Regression tests for issue #10522 — a CLASS PRIMARY-CONSTRUCTOR
// parameter's `:= Expr` default is not checked for the ELEMENT and LENGTH
// rules of a collection literal, so a default whose elements (or whose
// inline-array extent) do not match the parameter's declared type is admitted.
//
// THE ISSUE'S TWO REPROS (v0.361, §5.1 / §15.4 / §22.5 / §22.10):
//
//     public class Box(xs: Array<int> := ["a"])   // a string element
//     public class Box(a: [3]int := [1, 2])       // a length mismatch
//
// MEASURED on r30-c1 (0d768ee4d): BOTH compiled clean (rc=0, no diagnostic).
// The METHOD / declared-constructor parameter twins of the same two shapes
// are REJECTED — the #8687 precedent the issue names:
//
//     method M(xs: Array<int> := ["a"]) -> "the collection-literal element
//         has a type that is not implicitly convertible to the target type
//         (§5.1)"
//     method M(a: [3]int := [1, 2])     -> "inline-array initializer has 2
//         element(s) but the type requires exactly 3 (`[3]…`) (§15.4)"
//
// THE SITE. §22.10 puts a primary-constructor parameter's `:= Expr` default
// in the class HEADER, and §22.5 *Permitted default-value expressions*
// requires the default-value expression to be "type-compatible with the
// parameter's declared type" — the same rule the method / declared-constructor
// parameter default site has screened since #8687 (v0.361), and the same
// §5.1 screen #10475 and #10484 added at this site.
//
// THE DEFECT. §15.4 says "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type" — the target
// here is the parameter's declared type. A default value's literal therefore
// arrives UNTYPED, and every rule decided against the target has nothing to
// decide: §15.4's admissibility list, §15.4's inline-array arity rule ("The
// list must contain exactly N elements; mismatch is a compile error") and
// §5.1's per-element convertibility. The METHOD / declared-constructor
// parameter default site has bound that literal to the parameter's declared
// type since #4332 (§15.4, v0.298); the CLASS primary-constructor site did
// not, so the two sites decided the same §22.5 rule differently.
//
// A third shape measured on the base shows the gap is not cosmetic: the
// dictionary-literal form `Dictionary<string, int> := [1: 2]` (an `int` key
// at a `string` key) was admitted at the class site and reached codegen,
// which emitted MALFORMED IR — "Invalid operands for select instruction! %key.sel
// = select i1 false, ptr %3, i32 1" and then "codegen error: IR verification
// failed (malformed IR emitted)". With the fix it is a clean §5.1 rejection.
//
// THE FIX. The class primary-constructor parameter default site
// (`ExprTC::visitPrimaryCtorDefaults`) now runs the SAME binding the method
// site runs — `ExprTC::bindDefaultCollectionLiteral`, the #4332 wiring
// extracted into ONE funnel: type the literal with the parameter's declared
// type, report a target that is not on §15.4's list, and run the per-element
// assignability check (which carries §15.4's inline-array arity rule). One
// funnel, one rule, one needle — the diagnostic texts are the §15.4 / §5.1
// texts the method site already reports, so the two sites cannot drift.
//
// ORACLE. `runAot`. Each reject row asserts the rejection AND the
// diagnostic's own wording, so a row cannot pass on an unrelated rejection,
// and it asserts the reject was a COMPILE-time reject with a real location
// (never a crash, a timeout or a sanitizer report).
//
// The runtime leg the issue measured has nothing left to observe: with the
// fix the program no longer compiles, so there is no run, no stdout and no
// exit code to assert. The one ACCEPT row below carries the runtime oracle
// instead.
//
// The ACCEPT row is the suite's NAMED BOUNDARY CONTROL: it is green on the
// base and on the fix, and it is RED under the wrong fix the commit body
// names (a fix that rejects the class primary-constructor default site
// wholesale, or that rejects a legal inline-array default at that site). The
// other admitting twins of this shape are corpus candidates under the lane's
// probe directory (`corpus-candidates/`).
//
// Cite: spec §5.1 (implicit conversions — the closed table; the per-element
// and per-key convertibility of a collection literal's elements), §15.4 (a
// collection literal's target types; the inline-array arity rule), §22.5
// (*Permitted default-value expressions*), §22.10 (*Primary constructors*),
// v0.361. Related: #8687 (the method / declared-constructor twin — the
// wording), #4332 (the method site's collection-literal binding this fix
// shares), #10224 (§15.4's inline-array arity rule in the one funnel), #10475
// and #10484 (the §5.1 screen at this site), #2925 (the §5.1 check at the
// method default site).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// §5.1's per-element convertibility, in the compiler's own wording — the text
// the METHOD / declared-constructor parameter default site reports for the
// same shape (the #4332 binding's element check).
constexpr const char* kCollectionLiteralElement =
    "the collection-literal element has a type that is not implicitly "
    "convertible to the target type (§5.1)";

// The dictionary-literal form's KEY position — the same §5.1 element check at
// the other slot of the literal.
constexpr const char* kCollectionLiteralKey =
    "the collection-literal key has a type that is not implicitly "
    "convertible to the target type (§5.1)";

// §15.4's inline-array arity rule, in the compiler's own wording.
constexpr const char* kInlineArrayArity =
    "inline-array initializer has 2 element(s) but the type requires "
    "exactly 3";

// §15.4's own refusal of a target that is not on the list.
constexpr const char* kBadCollectionTarget =
    "a collection literal `[...]` cannot target the type";

// True when the program was REJECTED at compile time with a real location,
// and one Error diagnostic carries `needle`.
bool rejectedWithNeedle(const std::string& program, const char* needle) {
    auto r = runAot(program);
    if (r.ran) return false;
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(needle) == std::string::npos) continue;
        return true;
    }
    return false;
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the EXACT expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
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
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ═════════ Reject rows ════════════════════════════════════════════════════

// THE ISSUE'S FIRST REPRO. `class Box(xs: Array<int> := ["a"])` — a `string`
// element in an `Array<int>` default.
//
// MEASURED on the pre-fix compiler (r30-c1, 0d768ee4d): the program compiled
// clean (rc=0, no diagnostic). The METHOD-parameter twin of the same shape is
// rejected, with the §5.1 element wording this row pins.
BEZEL_TEST(primary_ctor_default_collection_literal_10522,
           issue_repro_string_element_in_array_int_default_rejected_spec_22_5) {
    BEZEL_EXPECT_TRUE(rejectedWithNeedle(R"BZ(
module Repro;
public class Box(xs: Array<int> := ["a"])
  public method GetX(): int
    return xs.Count;
  end GetX;
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    Console.WriteLine(b.GetX());
    return 0;
  end Main;
end Program;
)BZ", kCollectionLiteralElement));
}

// THE ISSUE'S SECOND REPRO. `class Box(a: [3]int := [1, 2])` — the inline
// array's extent does not match the literal's element count.
//
// §15.4, verbatim: "The list must contain exactly N elements; mismatch is a
// compile error."
//
// MEASURED on the pre-fix compiler: the program compiled clean (rc=0, no
// diagnostic). The METHOD-parameter twin is rejected, with the §15.4 arity
// wording this row pins.
BEZEL_TEST(primary_ctor_default_collection_literal_10522,
           issue_repro_inline_array_length_mismatch_default_rejected_spec_22_5) {
    BEZEL_EXPECT_TRUE(rejectedWithNeedle(R"BZ(
module Repro;
public class Box(a: [3]int := [1, 2])
  public method GetA(): int
    return a[0];
  end GetA;
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    Console.WriteLine(b.GetA());
    return 0;
  end Main;
end Program;
)BZ", kInlineArrayArity));
}

// The DICTIONARY-literal form — the same §5.1 element check at the literal's
// KEY slot: an `int` key at a `Dictionary<string, int>`.
//
// MEASURED on the pre-fix compiler: the program was ADMITTED by sema and
// reached codegen, which emitted MALFORMED IR ("Invalid operands for select
// instruction! %key.sel = select i1 false, ptr %3, i32 1" and then "codegen
// error: IR verification failed (malformed IR emitted)") — the ill-typed key
// was written into a `string` slot. The METHOD-parameter twin is rejected
// with the §5.1 key wording this row pins.
BEZEL_TEST(primary_ctor_default_collection_literal_10522,
           dictionary_literal_key_type_mismatch_default_rejected_spec_22_5) {
    BEZEL_EXPECT_TRUE(rejectedWithNeedle(R"BZ(
module Repro;
public class Box(d: Dictionary<string, int> := [1: 2])
  public method GetD(): int
    return d.Count;
  end GetD;
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    Console.WriteLine(b.GetD());
    return 0;
  end Main;
end Program;
)BZ", kCollectionLiteralKey));
}

// A target that is not on §15.4's list at all: a collection literal at a
// BARE TYPE-PARAMETER target. §15.4's target list is CLOSED — "Inline arrays
// `[N]T` … `Array<T>` … `Set<T>` … `LinkedList<T>` … `Stack<T>` …
// `Queue<T>` … `Dictionary<K, V>` … Any class that is a sequence-literal
// target under §15.4.1" — and a bare `T` is none of them.
//
// MEASURED on the pre-fix compiler: the program compiled clean (rc=0, no
// diagnostic). The METHOD-parameter twin is rejected with the §15.4 wording
// this row pins.
BEZEL_TEST(primary_ctor_default_collection_literal_10522,
           bare_type_parameter_target_collection_literal_default_rejected_spec_22_5) {
    BEZEL_EXPECT_TRUE(rejectedWithNeedle(R"BZ(
module Repro;
public class Box<T>(p: T := [1, 2])
end Box;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ", kBadCollectionTarget));
}

// ═════════ Named boundary control (green on BOTH arms) ════════════════════
// This row is the suite's named control: it is green on the base and on the
// fix, and it is RED under the wrong fix the commit body names. The other
// admitting twins of this shape are corpus candidates under the lane's probe
// directory (`corpus-candidates/`), as the lane brief asks.

// CONTROL — the legal spelling: `a: [3]int := [1, 2, 3]`, the admitting twin
// of the issue's inline-array repro. §15.4's arity rule admits it (exactly N
// elements), §5.1 admits each element, and the default's value reaches the
// parameter and is read back.
//
// WRONG FIX CAUGHT: a fix that rejects the class primary-constructor default
// site wholesale — or one that rejects a collection-literal default at that
// site — would reject this row. MEASURED on the base and on the fix: this
// program is admitted (rc=0), prints `1` and leaks nothing. The program runs
// the construction 200 times so the sanitizer leg has a leak signal.
BEZEL_TEST(primary_ctor_default_collection_literal_10522,
           legal_inline_array_default_admitted_spec_22_5) {
    auto r = runAot(R"BZ(
module Repro;
public class Box(a: [3]int := [1, 2, 3])
  public method GetA(): int
    return a[0];
  end GetA;
end Box;
public class Program
  public static method Main(): int
    var last: int := 0;
    for var i in 0..<200 do
      var b := new Box();
      last := b.GetA();
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "1\n");
    assertNoLeak(r);
}
