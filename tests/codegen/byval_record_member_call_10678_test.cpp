// Regression test for issue #10678 — the RESIDUAL of #10515 and of its
// siblings #10729 (the receiver's own string field read as the receiver of a
// built-in string member) and #10730 (the imported member's receiver verdict):
// a MEMBER CALL on a by-value RECORD parameter still kept the caller's
// reference, so the record's string payload was never released at the
// caller's local's scope end, when the member's body read THROUGH a
// CLASS-typed field, a NESTED RECORD's field, or a COMPUTED PROPERTY.
//
// THE DEFECT. The by-value value-shaped argument gate
// (`valueArgToUserCallNonEscaping`, src/codegen/LlvmBackend_Assign.cpp)
// asks the RECEIVER-mode walk (`valueReceiverWalk`) whether the member
// invoked on the argument keeps the argument's payload. That walk reads the
// receiver's own storage with the parameter mode's discipline (fix #10515): a
// SCALAR field read is a read anywhere, a runtime-managed field read is a
// read only in a string-read position or under `.Length`, and everything
// else is an ESCAPE. Three reads were in neither:
//
//   * a CLASS-typed field read as the TARGET of a member read — `this.B.N`
//     (`B: Box`);
//   * a NESTED RECORD's field read as the TARGET of a member read —
//     `this.I.N` (`I: Inner`);
//   * a COMPUTED PROPERTY whose getter reads the receiver — `this.Twice`,
//     whose getter calls a sibling method (`get => this.Len() * 2;`).
//
// The walk read the first two as a HAND-OUT and reached the receiver ITSELF
// (`this`) for the third — and `this` is an ESCAPE in the receiver mode — so
// the caller's scope-end release of a record local passed BY VALUE to that
// member call was never armed.
//
// MEASURED on r30-c1 @ cfbb5c444 with `bezelc --sanitize=address`, 201
// iterations:
//
//   Direct leak of 6432 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   Indirect leak of 895 byte(s) in 201 object(s) allocated from:
//       #0 ... in main
//   SUMMARY: AddressSanitizer: 7327 byte(s) leaked in 402 allocation(s).
//
// 201 x the 32 B string header plus its bytes — one per call.
//
// THE DOCUMENTS REQUIRE.
//   * spec §28.3 (v0.361): a PLAIN parameter is a borrow SOURCE — the
//     caller's own reference survives the call.
//   * spec §28.9 (v0.361): a runtime-managed value is released exactly once,
//     by the scope that owns it — here the caller's local, at its scope end.
//   * spec §9.7 (v0.361): a record's by-value copy is a RAW aggregate copy —
//     it mints no reference of its own, so the callee's copy SHARES the
//     caller's +1 and the caller keeps the obligation; a record's
//     reference-typed fields are BORROWS, so the object a class-typed field
//     names is not the record's own payload.
//   * spec §9.4 (v0.361) *Value receivers are borrows*: `this` binds a BORROW
//     of the receiver value, so a member that only READS the receiver leaves
//     no unowned alias of the payload behind; a chain that leaves the
//     receiver's value through a class- or interface-typed member names
//     storage in that object — the sound MEDIATING shape.
//
// THE FIX. The receiver-mode walk now reads those three reads as READS:
//   * the receiver's own COMPOSITE field read (a class-typed or nested-record
//     field) as the TARGET of a member read whose RESULT cannot carry a
//     reference — the member read must be a STORAGE read of that object, so
//     that no USER code runs over it;
//   * a member CALL on the receiver (`this.M(...)`) is a READ when the
//     member's own body leaves no unowned alias of the receiver's payload
//     behind — the very verdict the BARE sibling call reads.
//
// Everything else stays the conservative ESCAPE — a bounded leak, never a
// use-after-free: the composite field read ITSELF (handing the field's
// reference out is not a read THROUGH it), a member read whose RESULT can
// carry a reference, a USER member over the composite field, the stored or
// returned or captured payload, and a computed property whose getter stores
// or returns `this` or its payload.
//
// THE ORACLE. `runAotChecked` — the checked AOT path with the
// AddressSanitizer pass over the GENERATED module and LeakSanitizer at
// exit (`detect_leaks=1:exitcode=99`). A leak therefore changes the exit
// code (99) and the report text, so the row is RED on the base and GREEN
// with the fix. `runAot` pins `detect_leaks=0` and could not see this leak
// at all, so it is not the oracle here (CLAUDE.md, *Test and oracle rules*).
//
// THE ROWS LOOP (201 iterations inside the program), so the leak cannot hide
// under the sanitizer's noise.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    return text;
}

// The program must run to completion, print `expected`, and report no
// LeakSanitizer / AddressSanitizer finding.
void expectNoLeak(const std::string& program, const std::string& expected) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The BOUNDARY CONTROL's oracle: lenient — LeakSanitizer is off (the
// conservative ESCAPE leaks, and that is not pinned here), but the
// generated-code AddressSanitizer is on, so a use-after-free fails the run
// (it aborts the program, so the exit code and the stdout both change).
void expectNoUseAfterFree(const std::string& program,
                          const std::string& expected) {
    auto r = bezel::test::runAotCheckedLenient(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

}  // namespace

// THE REGRESSION ROW: the issue's own repro, verbatim.
//
// RED without the fix: 7327 B / 402 allocations leaked over 201 iterations
// (one 32 B string header plus its bytes per call).
//
// The printed sum is 201: the 201 reads of `Box.N`, which is 1 each.
BEZEL_TEST(codegen_byval_record_member_call_10678,
           t_class_typed_field_read_releases_the_payload_at_the_local_scope_end) {
    expectNoLeak(
        "module M; import System;\n"
        "public class Box\n"
        "  public N: int;\n"
        "  public constructor(v: int) this.N := v; end constructor;\n"
        "end Box;\n"
        "public record Rec(N: int, T: string, B: Box)\n"
        "  public method Get(): int\n"
        "    return this.B.N;\n"
        "  end Get;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec): int\n"
        "    return e.Get();\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..200 do\n"
        "      var b := new Box(1);\n"
        "      var r := new Rec(i, $\"r{i}\", b);\n"
        "      total := total + Take(r);\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        "201\n");
}

// The NESTED-RECORD sibling of the row above: `this.I.N` reads a field of the
// nested record the receiver's field holds — the same read THROUGH the
// receiver.
//
// RED without the fix: the same 7327 B / 402 allocations.
//
// The printed sum is 201: the 201 reads of `Inner.N`, which is 1 each.
BEZEL_TEST(codegen_byval_record_member_call_10678,
           t_nested_record_field_read_releases_the_payload_at_the_local_scope_end) {
    expectNoLeak(
        "module M; import System;\n"
        "public record Inner(N: int)\n"
        "end Inner;\n"
        "public record Rec(N: int, T: string, I: Inner)\n"
        "  public method Get(): int\n"
        "    return this.I.N;\n"
        "  end Get;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec): int\n"
        "    return e.Get();\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\", new Inner(1));\n"
        "      total := total + Take(r);\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        "201\n");
}

// The COMPUTED-PROPERTY sibling of the rows above: the getter calls a
// SIBLING method of the receiver's own type (`this.Len() * 2`), and the
// walk reached the receiver itself for it.
//
// RED without the fix: the same 7327 B / 402 allocations.
//
// The printed sum is 1388: twice the sum of the 201 string lengths
// (10 x 2 + 90 x 3 + 101 x 4 = 694).
BEZEL_TEST(codegen_byval_record_member_call_10678,
           t_computed_property_read_releases_the_payload_at_the_local_scope_end) {
    expectNoLeak(
        "module M; import System;\n"
        "public record Rec(N: int, T: string)\n"
        "  public method Len(): int\n"
        "    return this.T.Length;\n"
        "  end Len;\n"
        "  public property Twice: int\n"
        "    get => this.Len() * 2;\n"
        "  end;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec): int\n"
        "    return e.Twice;\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take(r);\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n",
        "1388\n");
}

// THE BOUNDARY CONTROL (1 of 2): the member hands OUT the receiver's nested
// record — a §9.7 RAW aggregate copy, which mints no reference of its own,
// so the copy SHARES the caller's +1 and the caller's own scope-end release
// must stay unarmed. The row reads the copy AFTER the caller's scope has
// ended, so arming that release would free the string under it.
//
// It is green on the base (the base leaks) and stays green with the fix (the
// conservative ESCAPE leaks, which the lenient oracle tolerates). It is RED
// under the plausible wrong fix "the receiver's own composite field read is a
// read anywhere" (the result test dropped): then the copy is a read, the
// caller's release is armed, and the copy dangles.
//
// The printed sum is 4: the length of the last parked payload "s200".
BEZEL_TEST(codegen_byval_record_member_call_10678,
           t_the_nested_record_copy_parked_in_the_caller_is_not_a_use_after_free) {
    expectNoUseAfterFree(
        "module M; import System;\n"
        "public record Inner(N: int, S: string)\n"
        "end Inner;\n"
        "public record Rec(N: int, T: string, I: Inner)\n"
        "  public method Get(): Inner\n"
        "    return this.I;\n"
        "  end Get;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec): Inner\n"
        "    return e.Get();\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var last := new Inner(0, \"init\");\n"
        "    for var i in 0..200 do\n"
        "      var r := new Rec(i, $\"r{i}\", new Inner(1, $\"s{i}\"));\n"
        "      last := Take(r);\n"
        "    end for;\n"
        "    Console.WriteLine(last.S.Length);\n"
        "  end Main;\n"
        "end Prog;\n",
        "4\n");
}

// THE BOUNDARY CONTROL (2 of 2): the member CALLS a sibling method that
// COPIES the receiver's payload into a record and parks that record in a
// class field. The copy is §9.7's RAW aggregate copy — it mints no reference
// of its own — so the parked copy SHARES the caller's +1 and the caller's
// own scope-end release must stay unarmed; the row reads the parked copy
// AFTER the caller's scope has ended, so arming that release would free the
// string under it.
//
// It is green on the base (the base leaks) and stays green with the fix (the
// conservative ESCAPE leaks, which the lenient oracle tolerates). It is RED
// under the plausible wrong fix "a member call on the receiver is a read"
// (the callee's own receiver verdict ignored): then the sibling call is a
// read, the caller's release is armed, and the parked copy dangles.
//
// The printed sum is 200 (the loop's 200 iterations of 1) + 4 (the length of
// the last parked payload "r199") = 204.
BEZEL_TEST(codegen_byval_record_member_call_10678,
           t_the_payload_copied_by_a_sibling_call_is_not_a_use_after_free) {
    expectNoUseAfterFree(
        "module M; import System;\n"
        "public record Inner(T: string)\n"
        "end Inner;\n"
        "public class Holder\n"
        "  public inner: Inner;\n"
        "  public constructor(i: Inner) this.inner := i; end constructor;\n"
        "end Holder;\n"
        "public record Rec(N: int, T: string)\n"
        "  public method Stash(b: Holder): int\n"
        "    b.inner := new Inner(this.T);\n"
        "    return 1;\n"
        "  end Stash;\n"
        "  public method F(b: Holder): int\n"
        "    return this.Stash(b);\n"
        "  end F;\n"
        "end Rec;\n"
        "public class Prog\n"
        "  static method Take(e: Rec, b: Holder): int\n"
        "    return e.F(b);\n"
        "  end Take;\n"
        "  public static method Main()\n"
        "    var b := new Holder(new Inner(\"init\"));\n"
        "    var total := 0;\n"
        "    for var i in 0..199 do\n"
        "      var r := new Rec(i, $\"r{i}\");\n"
        "      total := total + Take(r, b);\n"
        "    end for;\n"
        "    Console.WriteLine(total + b.inner.T.Length);\n"
        "  end Main;\n"
        "end Prog;\n",
        "204\n");
}
