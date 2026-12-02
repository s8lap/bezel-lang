// Codegen/runtime §28.9 + §28.3 + stdlib §5 (#7170, #7215) — a LINQ callback
// that mints a runtime-managed `string` is ADMITTED, and the runtime reclaims
// every string it produces exactly once, however much of the sequence is
// consumed.
//
// THE RULINGS (v0.361). §28.3 *Calls mint* clause 7 and *Bare-type-parameter
// returns* callee-side clause 1 make the callee-side check VACUOUS at a
// runtime-managed substitution; stdlib §5 says "at value and runtime-managed
// substitutions no ownership attaches"; K1.6 and §28.9 put the reclamation on
// the implementation. So `xs.Select(lambda(x) => $"<{x}>")` is a legal
// program, and the strings it produces must not leak.
//
// THE MECHANISM. A SELECT/ZIP node whose callback produces `string` records
// each produced string (bz_lazy_own_results) and releases it once at its
// dispose. A drain that outlives the pipeline (ToArray, the element-out
// terminals' snapshot, a ToSet, a GroupBy's groupings) takes its own reference
// on each element first. A GroupBy whose key is `string` owns each kept key
// and gives back each duplicate.
//
// Every row compiled to a REJECT before the fix (fail-without: the minting
// selector was refused at compile time). Each runs 200 passes under the
// LSan-armed oracle (runAotChecked), so a single leaked string per pass, a
// double release, or a use-after-free fails the row.

#include <string>

#include "support/aot_support.hpp"   // runAotChecked — the AOT oracle
#include "support/looped_main.hpp"  // loopedMain — 200-pass wrapper
#include "test_harness.hpp"

using bezel::test::runAotChecked;
using bezel::test::loopedMain;

namespace {

// The exit code of a clean run; -999 when the run leaked, crashed, or did not
// compile (never a legal exit value).
int run(const std::string& src) {
    auto r = runAotChecked(loopedMain(src));
    return r.ran ? r.exitCode : -999;
}

std::string prog(const std::string& body) {
    return "module M; import System.Collections.Linq; "
           "class C public static method Main(): int "
           "  using var xs: Array<int> := [3, 1, 22]; "
           "  var t: int := 0; " + body +
           "  return t; "
           "end Main; end C;";
}

}  // namespace

// The issue's repro (docs/research/ergonomics-study/repros/B17.bzl): a
// `String.Join` over an interpolated projection. "<3>,<1>,<22>" is 12 chars.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           b17_join_interpolated_select_admitted_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog("t := String.Join(\",\", xs.Select(lambda(x) => $\"<{x}>\")).Length; ")),
              12);
}

// Partial consumption: `First` and `Take` stop the pipeline early; every
// string the selector produced is still released. "s3" + "s3s1" = 6.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           first_and_take_partial_consumption_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "var f := xs.Select(lambda(x) => $\"s{x}\").First(); t := t + f.Length; "
        "for var w in xs.Select(lambda(x) => $\"s{x}\").Take(2) do t := t + w.Length; end for; ")),
        6);
}

// Partial consumption by an early `break`. "s3" = 2.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           early_break_partial_consumption_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "for var w in xs.Select(lambda(x) => $\"s{x}\") do t := t + w.Length; break; end for; ")),
        2);
}

// Re-enumeration. A lazy pipeline is single-consumption (§29.11), so a named
// query is materialised by ToArray and the snapshot enumerated TWICE — the
// snapshot's elements outlive the pipeline that produced them — then a second
// named query is enumerated directly. 3 * ("s3" + "s1" + "s22") = 21.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           reenumerated_snapshot_and_named_query_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "var q := xs.Select(lambda(x) => $\"s{x}\"); "
        "using var arr := q.ToArray(); "
        "for var w in arr do t := t + w.Length; end for; "
        "for var w in arr do t := t + w.Length; end for; "
        "var q2 := xs.Select(lambda(x) => $\"s{x}\"); "
        "for var w in q2 do t := t + w.Length; end for; ")),
        21);
}

// A nested Select (a minting selector over a minting selector's output), and
// a ToArray snapshot that outlives the pipeline. "<s3>!" ... = 5 + 5 + 6 = 16,
// plus the snapshot's 3 elements = 19.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           nested_select_and_toarray_snapshot_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "for var w in xs.Select(lambda(x) => $\"s{x}\").Select(lambda(s) => $\"<{s}>!\") do "
        "  t := t + w.Length; end for; "
        "using var arr := xs.Select(lambda(x) => $\"a{x}\").ToArray(); t := t + arr.Count; ")),
        19);
}

// Into a Dictionary: the for-in feeds an indexer store, and ToDictionary keys
// a dictionary by the minted string. 3 + 3 + d["k1"] (2) + d2["k22"].Length
// (3) = 11.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           select_into_dictionary_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "using var d := new Dictionary<string, int>(); "
        "for var s in xs.Select(lambda(x) => $\"k{x}\") do d[s] := s.Length; end for; "
        "using var d2 := xs.Select(lambda(x) => $\"k{x}\").ToDictionary(lambda(s) => s); "
        "t := d.Count + d2.Count + d[\"k1\"] + d2[\"k22\"].Length; ")),
        11);
}

// ToSet over the minted strings: the set holds its own reference on each key
// (a double release aborted with "refcount over-release" before the set took
// its own). 3 distinct strings.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           toset_over_minted_strings_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "using var st := xs.Select(lambda(x) => $\"s{x}\").ToSet(); t := st.Count; ")),
        3);
}

// GroupBy with a minting `string` key: the kept key of each group is owned by
// its grouping, each duplicate key is given back. "g1" (3, 1) and "g0" (22).
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           groupby_minting_string_key_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "t := xs.GroupBy(lambda(x) => $\"g{x mod 2}\").Count(); ")),
        2);
}

// GroupBy over minted ELEMENTS: the groupings outlive the pipeline that
// produced their elements, so they hold their own references (reading them
// was a heap-use-after-free before). "s3" + "s1" + "s22" = 7.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           groupby_over_minted_elements_no_uaf_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "for var g in xs.Select(lambda(x) => $\"s{x}\").GroupBy(lambda(s) => s.Length) do "
        "  for var s in g do t := t + s.Length; end for; end for; ")),
        7);
}

// SelectMany over minted inner sequences, Aggregate, ElementAt and a
// Where+Last over minted strings. Pairs for x in {3, 1, 22}, y in {10, 20}:
// "3.10", "3.20", "1.10",
// "1.20","22.10","22.20" = 4+4+4+4+5+5 = 26; Aggregate "3122" = 4;
// ElementAt(1) "e1" = 2; Last of Where(len > 2) "w22" = 3. Total 35.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           selectmany_aggregate_elementat_last_leakfree_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "using var ys: Array<int> := [10, 20]; "
        "for var s in xs.SelectMany(lambda(x) => ys.Select(lambda(y) => $\"{x}.{y}\")) do "
        "  t := t + s.Length; end for; "
        "t := t + xs.Select(lambda(x) => $\"{x}\").Aggregate(\"\", lambda(acc, s) => acc + s).Length; "
        "t := t + xs.Select(lambda(x) => $\"e{x}\").ElementAt(1).Length; "
        "t := t + xs.Select(lambda(x) => $\"w{x}\").Where(lambda(s) => s.Length > 2).Last().Length; ")),
        35);
}

// narrow #6626 (stdlib §5, spec §28.9, v0.361): the same GroupBy key ownership
// reaches a NON-minting identity key over heap strings — the key selector's
// string result is +1 by the closure-call convention, and the grouping never
// released it (MEASURED on the base: 6 strings leaked per pass). Two groups:
// "a<k>" (twice) and "bb<k>".
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           groupby_identity_key_over_heap_strings_leakfree_spec_28_9_6626) {
    BEZEL_EXPECT_EQ(run(prog(
        "using var ws: Array<string> := [\"a\" + t.ToString(), \"bb\" + t.ToString(), \"a\" + t.ToString()]; "
        "t := ws.GroupBy(lambda(s) => s).Count(); ")),
        2);
}

// fix #7170 / #7215 (stdlib §5, spec §28.9, §29.11, v0.361): a query DRAINED
// into a named `IEnumerable<string>` local is a snapshot behind an OWNING
// wrapper whose Dispose releases each element (bz$strElemRelease). The
// snapshot now takes its own reference on each string, as the `ToArray`
// intercept's does; the drained elements are borrows of the source (or of a
// Select node's pooled results), so the wrapper's release was one too many.
// MEASURED on r30-c1 d6e5e8073: the Where form over heap strings aborts with
// "refcount over-release (string)" on the first pass, and the Select form is
// rejected at compile time. "a0" (2) + "bb0" (3) + "a0!" (3) + "bb0!" (4) = 12.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           named_ienumerable_string_drain_no_over_release_spec_28_9) {
    BEZEL_EXPECT_EQ(run(prog(
        "using var ws: Array<string> := [\"a\" + t.ToString(), \"bb\" + t.ToString()]; "
        "var z: IEnumerable<string> := ws.Where(lambda(s) => s.Length > 0); "
        "for var w in z do t := t + w.Length; end for; "
        "var u: IEnumerable<string> := ws.Select(lambda(s) => s + \"!\"); "
        "for var w in u do t := t + w.Length; end for; ")),
        12);
}

// ---------------------------------------------------------------------------
// fix-forward (review rev-c39 of b5486dda1; §28.3 K8.1, §28.9, v0.361): an
// element-out terminal in a DESTRUCTOR body has no K8 boundary to defer its
// snapshot free to (a disposer body has no scope of its own). The terminal
// freed the snapshot BEFORE its consumer took the element. For a Select/Zip
// whose callback produces the string, the snapshot held the element's last
// reference, so this was a heap-use-after-free: MEASURED on b5486dda1 (ASan
// READ in Holder$DisposeCore). On r30-c1 these programs are rejected at
// compile time. The fallback now strands one reference per co-owned element
// (bz_array_strand_coowned_strings). That is a leak, the safe direction which
// a disposer body's other temporaries already take, so the oracle is ASan
// with LSan off (runAotCheckedLenient): 200 passes, with each element printed
// so that a read through a freed string is caught.
//
// fix #10141 (§28.3 K8.1, §28.9, stdlib §5, v0.361): the disposer body IS a
// scope, so the K8 deferral is available there too, and the STRAND — which
// kept every minted element alive by giving each one a reference that was
// never released, one leaked reference per element of the snapshot — is gone.
// The rows below therefore run under the LEAK-ARMED oracle (runAotChecked):
// a leak now fails the row instead of passing it silently.
//
// (The rows' EXPECTATIONS are unchanged: the same 200 lines, the same
// programs. Only the oracle changed — from "ASan, leaks tolerated" to "ASan
// AND LeakSanitizer".)
namespace {

std::string destructorProg(const std::string& dtorBody) {
    return "module M; import System.Collections.Linq; "
           "public class Holder "
           "  private _ws: Array<string>; "
           "  public constructor(ws: Array<string>) _ws := ws; end constructor; "
           "  destructor " + dtorBody + " end destructor; "
           "end Holder; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString()]; "
           "    using var h := new Holder(ws); "
           "    return 1; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    return r; "
           "  end Main; "
           "end P;";
}

// fix #10141 (§28.9, v0.361): the THREE-element twin of the program above
// (the issue's own p26_destructor_mint_first_3.bzl repro). The snapshot holds
// three minted elements and the terminal hands ONE of them out, so this pins
// that the whole POOL is released — a fix that kept only the returned element
// alive would still leak the other two.
std::string destructorProg3(const std::string& dtorBody) {
    return "module M; import System.Collections.Linq; "
           "public class Holder "
           "  private _ws: Array<string>; "
           "  public constructor(ws: Array<string>) _ws := ws; end constructor; "
           "  destructor " + dtorBody + " end destructor; "
           "end Holder; "
           "public class P "
           "  public static method Once(k: int): int "
           "    using var ws: Array<string> := [\"a\" + k.ToString(), \"bb\" + k.ToString(), "
           "\"ccc\" + k.ToString()]; "
           "    using var h := new Holder(ws); "
           "    return 1; "
           "  end Once; "
           "  public static method Main(): int "
           "    var r: int := 0; "
           "    for var k in 1 .. 200 do r := Once(k); end for; "
           "    return r; "
           "  end Main; "
           "end P;";
}

// Stdout of a run that finished with exit 1 and no ASan error, else a marker.
// fix #10141 (§28.9, v0.361): the oracle is now the LEAK-ARMED one
// (runAotChecked), so a leaked reference fails the row: the run does not
// finish with the program's own exit code and the harness reports no ASan
// error, and the row reads "<did not run clean>".
std::string checkedStdout(const std::string& src) {
    auto r = bezel::test::runAotChecked(src);
    if (!r.ran || r.exitCode != 1) return "<did not run clean>";
    return r.stdoutText;
}

// fix-forward #10141 (rev-m92: the #10141 fix-forward turned this shape's
// LEAK into a heap-use-after-free — §28.9, §28.3.11 *The full expression
// boundary*, §28.3 K8.1, v0.361): the program's own output, the exit code,
// and NO sanitizer report at all.
//
// A use-after-free must FAIL this row on its own account, not merely through
// a missing line of stdout: the ASan report IS the defect, so the row looks
// for it explicitly (the harness embeds the sanitizer report in the
// diagnostics). The LEAK arm is `runAotChecked`'s own (LeakSanitizer at exit).
std::string checkedStdoutNoSanitizerError(const std::string& src) {
    auto r = bezel::test::runAotChecked(src);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    if (text.find("ERROR: AddressSanitizer") != std::string::npos ||
        text.find("ERROR: LeakSanitizer") != std::string::npos)
        return "<sanitizer error>";
    if (!r.ran || r.exitCode != 1) return "<did not run clean>";
    return r.stdoutText;
}

template <class F>
std::string expectedLines(F line) {
    std::string out;
    for (int k = 1; k <= 200; ++k) out += line(std::to_string(k)) + "\n";
    return out;
}

}  // namespace

BEZEL_TEST(lazy_minting_string_reclaim_7170,
           destructor_select_last_minting_no_uaf_spec_28_9) {
    BEZEL_EXPECT_EQ(
        checkedStdout(destructorProg(
            "var d := _ws.Select(lambda(s) => s + \"D\").Last(); "
            "Console.WriteLine(d);")),
        expectedLines([](const std::string& k) { return "bb" + k + "D"; }));
}

BEZEL_TEST(lazy_minting_string_reclaim_7170,
           destructor_zip_first_and_elementat_argument_no_uaf_spec_28_9) {
    BEZEL_EXPECT_EQ(
        checkedStdout(destructorProg(
            "var z := _ws.Zip(_ws, lambda(a, b) => a + b).First(); "
            "Console.WriteLine(z + \"|\" + _ws.Select(lambda(s) => s + \"W\").ElementAt(1));")),
        expectedLines([](const std::string& k) {
            return "a" + k + "a" + k + "|bb" + k + "W";
        }));
}

// fix #10141 (§28.3 K8.1, §28.9, stdlib §5, v0.361): the issue's own
// THREE-element repro (p26_destructor_mint_first_3.bzl). The snapshot holds
// three minted elements and the terminal hands ONE of them out, so this row
// pins that the whole POOL is released — the fix must not merely keep the
// returned element alive (which would leave the other two leaked).
//
// MEASURED on the base (r30-c1 @ 4bfebc142, `bezelc --sanitize=address`,
// `ASAN_OPTIONS=detect_leaks=1`, 200 passes): 23076 B / 1200 allocations —
// three leaked references per pass, one per element of the snapshot.
//
// The element is PRINTED, so a read through a freed string is caught too.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           destructor_select_first_three_elements_pool_released_spec_28_9_10141) {
    BEZEL_EXPECT_EQ(
        checkedStdout(destructorProg3(
            "var d := _ws.Select(lambda(s) => s + \"D\").First(); "
            "Console.WriteLine(d);")),
        expectedLines([](const std::string& k) { return "a" + k + "D"; }));
}

// fix-forward #10141 (rev-m92; §28.9, §28.3.11 *The full expression
// boundary*, §28.3 K8.1, v0.361): the for-in over an element-out terminal's
// ELEMENT inside a DESTRUCTOR body.
//
// THE DEFECT the #10141 fix-forward introduced here. The fix gave the
// disposer body the element-out terminal's K8 snapshot deferral (the snapshot
// is freed at the body's K8 boundary instead of immediately), but the string
// for-in lowering (`lowerStringFor`) still skipped its compensating retain in
// a disposer body — so the K8 flush freed the snapshot, and with it the last
// reference to the element the loop was about to read.
//
// MEASURED on b431dbbaa (`bezelc --sanitize=address`, `ASAN_OPTIONS=
// detect_leaks=1`, 200 passes): `ERROR: AddressSanitizer: heap-use-after-free`
// in `bz$M.Holder$DisposeCore`, freed by `bz$strElemRelease` — where the base
// (r30-c1 @ 4bfebc142) only LEAKED (23076 B / 1200 allocations). The
// method-body twin of this program is clean on every arm.
//
// The row reads the element's code points, so the read of a freed string is
// caught by the ASan leg itself; the oracle is the LEAK-ARMED one
// (`runAotChecked`), and the row additionally refuses any sanitizer report.
BEZEL_TEST(lazy_minting_string_reclaim_7170,
           destructor_forchar_over_terminal_element_no_uaf_spec_28_9_10141) {
    BEZEL_EXPECT_EQ(
        checkedStdoutNoSanitizerError(destructorProg3(
            "for var c in _ws.Select(lambda(s) => s + \"D\").First() do "
            "Console.Write(c.ToString()); end for; "
            "Console.WriteLine(\"\");")),
        expectedLines([](const std::string& k) { return "a" + k + "D"; }));
}
