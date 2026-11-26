// Codegen — issue #9361: a COLLECTION LITERAL of string-typed locals leaked
// every element local.
//
// THE RULE. §28.11 (v0.360) puts `string` in the *runtime-managed reference*
// row of the collection element-slot table: a built-in collection's STORE
// takes a reference of its OWN ("the store: stores the reference") and gives
// that reference back when the slot goes away. §28.9 (v0.360): a string is
// runtime-managed. So the local the element was read from keeps its OWN
// reference and releases it at its scope end — exactly as for a local-to-local
// copy (`var other := built;`) does.
//
// THE DEFECT. The literal materializer does the TAKE half correctly: it emits
// a `bz_string_retain` per element before the element is stored (`litIsStrArr`
// in `materializeHeapCollectionLiteral`), so the slot holds a reference of its
// own. But the string escape walker's COLLECTION-LITERAL arm
// (`StringEscapeWalker`, `src/codegen/LlvmBackend_Setup.cpp`, reached from
// `Emitter::collectStringReleaseEligible`) read each element as a plain
// ESCAPE — it did not mark the read as a reference-taking site the way the
// `arr.Add(s)` store does. The element local's scope-end release was
// therefore never armed, and its own reference was stranded: the collection
// held one reference that was given back at its free, and the local held
// another that was never dropped.
//
// EVERY POSITION §15.4 NAMES is affected, and the fix covers each of them:
// the local declaration, the `const` local, the assignment, the `return`, the
// CALL ARGUMENT ("the parameter type of a method call") and the INLINE ARRAY
// (§15.4's first target type) — with ONE per-position exception, the
// INLINE ARRAY at a store that does not retain (see the FIX-FORWARD note
// below).
//
// FIX-FORWARD (review r43-rev-m204-9361, REGRESSION). The first cut of this
// fix read the INLINE ARRAY's element slot as reference-taking at EVERY
// position. That is true of the DECLARATION form only (`var a: [1]string :=
// [s];` — `lowerLocalDecl`'s inline-array literal arm RETAINS a borrowed
// element, fix #4296's follow-on). The ASSIGNMENT / RETURN / CALL-ARGUMENT
// forms store the element with a BARE `CreateStore` and NO retain, so there
// the slot holds the SOURCE's own reference and the source must not release
// it; arming it anyway released one reference twice — `bezel: fatal:
// refcount over-release (string)`, exit 134, and a heap-use-after-free READ
// under forced ASan, on `var outer: [1]string; outer := [s];`.
//
// The two rows below pin that shape (the single-element assignment and its
// two-element twin): they are GREEN on the base and on the fixed tip, and RED
// on the rejected tip — they are the regression's own guard.
//
// MEASURED on the base (r30-c1 @ 970e339c0, `bezelc --sanitize=address`, 200
// iterations):
//
//   using var arr: Array<string> := [s];   -> 8090 B leaked in 400 allocations
//   const arr: Array<string> := [s];       -> the same 8090 B / 400 allocations
//   using var l: LinkedList<string> := [s];-> the same 8090 B / 400 allocations
//   using var d: Dictionary<string, int> := [s: 1]; -> the same 8090 B / 400
//   using var st: Stack<string> := [s];    -> the same 8090 B / 400 allocations
//   var a: [1]string := [s];               -> the same 8090 B / 400 allocations
//   Take([s]);                             -> the same 8090 B / 400 allocations
//   return [s];                            -> the same 8090 B / 400 allocations
//
// (the issue's own repro is the first row: the string's 32-byte buffer plus
// its header, per iteration — the STRING leaks, not the collection's
// storage). With the fix every row below prints its own value and leaks
// NOTHING.
//
// FAIL-WITHOUT / PASS-WITH: every row below runs under the ASan + LSan AOT
// runner (`runAotChecked`), so `ran == false` IS the leak assertion — a row
// whose program leaks is RED, not green-with-a-warning. Every program loops
// 200 times so a one-shot leak can never hide under the sanitizer's noise, and
// every row asserts the program's own value (a row whose body is a constant
// cannot see a fix that misreads the data it handles).
//
// THE CONTROL is green on the base and on the fix; it is here to catch the
// plausible WRONG fix, not to pin the leak: a literal of FRESH string
// producers. A fresh producer's reference is TRANSFERRED into the slot (the
// producer has no other holder), so a fix that released every element of the
// literal at the scope end would free a value the slot still holds (a
// use-after-free).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

}  // namespace

// ── THE REGRESSION ROWS ───────────────────────────────────────────────────
//
// The issue's repro, verbatim, in a 200x loop. `s` is a string local; `arr`
// is an `Array<string>` whose slot takes a reference of its own, so `s` keeps
// its own reference and releases it at the scope end.
//
// RED on the base: 8090 B leaked in 400 allocations (200 iterations).
// GREEN with the fix: prints 1490, exits 0, leaks nothing.
BEZEL_TEST(collection_literal_string_element_release_9361,
           using_var_array_literal_local_spec_28_11) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      using var arr: Array<string> := [s];
      acc := acc + arr[0].Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}

// The `const` twin of the row above: the same literal bound to a `const`
// local. §21.1's `const` local owns its value, so the element local still
// keeps its own reference and releases it at the scope end.
//
// RED on the base: the same 8090 B / 400 allocations.
// GREEN with the fix: prints 1490, exits 0, leaks nothing.
BEZEL_TEST(collection_literal_string_element_release_9361,
           const_array_literal_local_spec_28_11) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      const arr: Array<string> := [s];
      acc := acc + arr[0].Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}

// The LIST spelling: a `LinkedList<string>` literal (stdlib §4.6). Its
// element slot is a shared-reference slot too — the literal's insert takes
// the element's +1 (`llitIsStrElem`) and the list's free gives it back.
//
// RED on the base: the same 8090 B / 400 allocations.
// GREEN with the fix: prints 1490, exits 0, leaks nothing.
BEZEL_TEST(collection_literal_string_element_release_9361,
           linked_list_literal_local_spec_28_11) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      using var l: LinkedList<string> := [s];
      acc := acc + l.First!.Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}

// The DICTIONARY spelling: a `Dictionary<string, int>` literal (stdlib §4.8)
// whose KEY is the string local. The dictionary's key slot is not a
// shared-reference slot — the runtime COPIES the key's bytes
// (`bz_dict_set_str` strndup's them), so the key local keeps its own
// reference and must release it at the scope end.
//
// RED on the base: the same 8090 B / 400 allocations.
// GREEN with the fix: prints 200, exits 0, leaks nothing.
BEZEL_TEST(collection_literal_string_element_release_9361,
           dictionary_literal_key_local_spec_28_11) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      using var d: Dictionary<string, int> := [s: 1];
      acc := acc + d[s];
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "200\n");
}

// The RETURN position: the literal is stored into the method's RETURN slot
// (`owned Array<string>`), which takes a reference of its own exactly as the
// local's slot does. The element local goes out of scope when `Make`
// returns, so its reference must be released there.
//
// RED on the base: the same 8090 B / 400 allocations.
// GREEN with the fix: prints 1490, exits 0, leaks nothing.
BEZEL_TEST(collection_literal_string_element_release_9361,
           returned_array_literal_spec_28_11) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Make(i: int): owned Array<string>
    var s: string := "hello" + i.ToString();
    return [s];
  end Make;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr := Make(i);
      acc := acc + arr[0].Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}

// The CALL-ARGUMENT position: §15.4's SECOND target-type context ("the
// parameter type of a method call"; resolution 1, "Literal as a call
// argument"). The literal is materialized against the FORMAL's type, so its
// element slot takes a reference of its own exactly as a local's slot does —
// and the element local, whose scope ends when `Main` returns, keeps its own
// reference and releases it there.
//
// RED on the base: the same 8090 B / 400 allocations.
// GREEN with the fix: prints 1490, exits 0, leaks nothing.
BEZEL_TEST(collection_literal_string_element_release_9361,
           call_argument_literal_local_spec_28_11) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Take(xs: Array<string>): int
    return xs[0].Length;
  end Take;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      acc := acc + Take([s]);
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}

// The INLINE-ARRAY position: §15.4's FIRST target type. An inline array is
// a VALUE type rather than a §28.11 borrowing-family slot, but its `string`
// element slot takes a reference of its OWN by the same rule — the literal
// store retains a borrowed element (#4296's follow-on) and the array's
// scope-end release gives that reference back (#5357) — so the element local
// keeps its own reference and releases it at the scope end.
//
// RED on the base: the same 8090 B / 400 allocations.
// GREEN with the fix: prints 1490, exits 0, leaks nothing.
BEZEL_TEST(collection_literal_string_element_release_9361,
           inline_array_literal_local_spec_28_15_1) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      var a: [1]string := [s];
      acc := acc + a[0].Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}

// The INLINE-ARRAY ASSIGNMENT shape — the REGRESSION the first
// fix-forward of this suite introduced (review r43-rev-m204-9361). The
// DECLARATION form above retains a borrowed element into the slot (fix
// #4296's follow-on), so the source local keeps its own reference and
// releases it; the ASSIGNMENT form stores the element with a BARE
// `CreateStore` and NO retain (the assignment arm's #736 element loop), so
// the slot holds the SOURCE's own reference and the source must NOT release
// it. Reading the assignment store as reference-taking arms the local's
// scope-end release anyway — two releases for one reference.
//
// MEASURED on the rejected tip (4cca49097): `bezel: fatal: refcount
// over-release (string) — two releases for one reference`, exit 134, and a
// heap-use-after-free READ under forced ASan; the two existing rows that pin
// the shape (`inline_array_string_call_result_release_eligible_4296.
// direct_inline_construction_releases_strings` and
// `inline_array_string_call_result_param_alias_uaf_4265.
// narrow_scope_inline_construction_control_stays_clean`) went RED.
//
// GREEN with the fix-forward: prints 1490, exits 0, releases the string
// exactly once — no over-release, no leak.
BEZEL_TEST(collection_literal_string_element_release_9361,
           inline_array_assignment_local_no_over_release_spec_28_15_1) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      var outer: [1]string;
      outer := [s];
      acc := acc + outer[0].Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}

// The TWO-ELEMENT twin of the assignment row above: both elements are
// string locals, and the slot holds BOTH of their references (no retain),
// so neither local may release its own. It catches a fix that repaired only
// the single-element spelling.
//
// GREEN with the fix-forward: prints 2980, exits 0, releases each string
// exactly once — no over-release, no leak.
BEZEL_TEST(collection_literal_string_element_release_9361,
           inline_array_assignment_two_locals_no_over_release_spec_28_15_1) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      var t: string := "world" + i.ToString();
      var outer: [2]string;
      outer := [s, t];
      acc := acc + outer[0].Length + outer[1].Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "2980\n");
}

// The STACK spelling: a `Stack<string>` literal (stdlib §4.11). Its element
// slot is a shared-reference slot too — the literal's insert takes the
// element's +1 (`litIsStrArr`) and the stack's free gives it back.
//
// RED on the base: the same 8090 B / 400 allocations.
// GREEN with the fix: prints 1490, exits 0, leaks nothing.
BEZEL_TEST(collection_literal_string_element_release_9361,
           stack_literal_local_spec_28_11) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var s: string := "hello" + i.ToString();
      using var st: Stack<string> := [s];
      acc := acc + st.Peek().Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}

// ── the BASE-GREEN boundary control (owner, 2026-11-12: at most two per
// suite, each named in the commit body with the wrong fix it catches) ──//
// The literal of FRESH string producers. A fresh producer's reference is
// TRANSFERRED into the slot (the materializer's producer arm), so the slot
// holds the only reference and the literal's free gives it back exactly
// once. It was clean on the base. It catches the plausible wrong fix
// "release every element of the literal at the scope end" (the transferred
// reference would be released twice — a use-after-free in the slot's own
// read).
BEZEL_TEST(collection_literal_string_element_release_9361,
           fresh_string_literal_no_double_free_spec_28_11) {
    expectClean(runAotChecked(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<string> := ["hello" + i.ToString()];
      acc := acc + arr[0].Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "1490\n");
}
