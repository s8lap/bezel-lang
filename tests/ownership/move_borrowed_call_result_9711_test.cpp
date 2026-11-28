// Spec-derived regression tests for issue #9711: `move b` of a borrow-state
// local bound from a borrow-RETURNING CALL (`d.GetOrNull("k")!`) is a `move` of
// a borrow (the call-result sibling of #9701's element read).
//
// Spec §28.3 (v0.360) producers table: "Indexer access `coll[i]` | Borrowed
// (source: `coll`)"; §28.11 *No element-borrow disposal* ("an element borrow
// obtained from a borrowing-family collection — an indexer-get ..."); §28.3.7
// (v0.360): `var b := owner; var c := move b; // error: b is a borrow; there is
// nothing to transfer`; §28.8 (#395): a moved borrow is not an owned value.
//
// THE DEFECT (#9711): a local bound from a call that returns a borrow of a
// stored element (stdlib §4.9 `GetOrNull`: the indexer's get posture) carried
// no `disposeAliasSource` and no element-read fact, so `move b` was accepted
// and the element was disposed twice (heap-use-after-free under ASan).
//
// ORACLE: `runAotChecked`; every row is a compile-time rejection that pins the
// specific diagnostic text.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

constexpr const char* kPrelude =
    "module M; import System;\n"
    "class Pt\n"
    "  public v: int;\n"
    "  public constructor(v: int) this.v := v; end constructor;\n"
    "end Pt;\n"
    "public class Program\n"
    "  public static method Two2(xs: owned OwningArray<Pt>, v: int): int\n"
    "    using var hold := move xs; return hold.Count + v;\n"
    "  end Two2;\n"
    "  public static method Main(): int\n"
    "    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];\n"
    "    using var d := new OwningDictionary<string, Pt>();\n"
    "    d.Add(\"k\", new Pt(3));\n";

std::string program(const std::string& body) {
    return std::string(kPrelude) + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("`move` is not admitted on a borrow: `") + name +
            "` is a borrow and carries no obligation to transfer")
               .c_str()));
}

}  // namespace

// ROW 1.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_builtin_call_borrow_getornull_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var b := d.GetOrNull(\"k\")!;\n"
        "    var y := move b;\n")), "b");
}

// ROW 2.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_builtin_call_borrow_const_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    const b := d.GetOrNull(\"k\")!;\n"
        "    var y := move b;\n")), "b");
}

// ROW 3.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_builtin_call_borrow_alias_literal_element_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var b := d.GetOrNull(\"k\")!;\n"
        "    var c := b;\n"
        "    var r := Two2([move c], 3);\n")), "c");
}

// ROW 4 — a USER method returning a borrow of a stored field (§28.3.5 row 4:
// no `owned` on the declared return).
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_user_accessor_call_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(std::string(
        "module M; import System;\n"
        "class Pt\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "end Pt;\n"
        "class Holder\n"
        "  public owned P: Pt := new Pt(5);\n"
        "  public method Get(): Pt return P; end Get;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var h := new Holder();\n"
        "    var b := h.Get();\n"
        "    var y := move b;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n")));
}

// CONTROL 1 (base-green): an OWNED call result — `PopAt` — is the owner, and
// `move` of it is §28.3.7's sanctioned transfer; looped 200x so a double
// disposal under ASan would show.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_owned_popat_result_stays_accepted_spec_28_3_7) {
    auto r = runAotChecked(
        "module M; import System;\n"
        "class Pt\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "end Pt;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];\n"
        "      var b := xs.PopAt(0);\n"
        "      using var y := move b;\n"
        "      sum += y.v;\n"
        "    end;\n"
        "    Console.WriteLine(sum);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("200") != std::string::npos);
}

// CONTROL 2 (base-green): a user method whose return is `owned` is a fresh
// owner; `move` of its local is a sanctioned transfer.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_owned_user_factory_result_stays_accepted_spec_28_3_7) {
    auto r = runAotChecked(
        "module M; import System;\n"
        "class Pt\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "end Pt;\n"
        "public class Program\n"
        "  public static method Make(v: int): owned Pt return new Pt(v); end Make;\n"
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var b := Make(i);\n"
        "      using var y := move b;\n"
        "      sum += y.v;\n"
        "    end;\n"
        "    Console.WriteLine(sum);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("19900") != std::string::npos);
}

// ---------------------------------------------------------------------------
// fix-forward #9711: OWNED builtin call results. Stdlib §9.6 (v0.360) declares
// `public method ToCharArray(): owned Array<char>;` and §7.1
// `public method ReadAll(): owned Array<byte>;` — the result is a fresh owner,
// so `move b` is §28.3.7's sanctioned transfer. The first #9711 fix classified
// a builtin call a borrow by SUBTRACTING two incomplete owned lists from
// `producerState == Borrowed`, so every owned builtin missing from those lists
// was rejected with a false "`b` is a borrow" diagnostic. Each row is looped
// 200x so a double disposal (or a leak, under the forced-ASan leg) would show.
// RED on the refuted fix (8c62e6894, rebased 6b8dd4812): rejected.
// ---------------------------------------------------------------------------

namespace {

void expectRanAndPrinted(const JitResult& r, const char* needle) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find(needle) != std::string::npos);
}

std::string loopProgram(const char* imports, const char* body) {
    return std::string("module M; import System;") + imports +
           "\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var sum := 0;\n"
           "    for var i in 0..<200 do\n" +
           body +
           "    end;\n"
           "    Console.WriteLine(sum);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 5 — the review's program (stdlib §9.6 `ToCharArray(): owned
// Array<char>`). RED on the refuted fix: "`b` is a borrow".
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_owned_builtin_tochararray_result_is_accepted_spec_28_3_7) {
    expectRanAndPrinted(
        runAotChecked(loopProgram(
            "",
            "      var s := \"abc\";\n"
            "      var b := s.ToCharArray();\n"
            "      using var y := move b;\n"
            "      sum += y.Count;\n")),
        "600");
}

// ROW 6 — the REASSIGNMENT arm: `b := s.ToCharArray()` after a move re-binds
// `b` to a fresh owner, and the second `move b` is a transfer again.
// RED on the refuted fix: both moves rejected.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_owned_builtin_tochararray_reassigned_is_accepted_spec_28_3_7) {
    expectRanAndPrinted(
        runAotChecked(loopProgram(
            "",
            "      var s := \"abc\";\n"
            "      var b := s.ToCharArray();\n"
            "      using var y := move b;\n"
            "      b := s.ToCharArray();\n"
            "      using var z := move b;\n"
            "      sum += y.Count + z.Count;\n")),
        "1200");
}

// ROW 7 — the `?.` spelling (`string?` receiver): still the same owned
// production, now `Array<char>?`. RED on the refuted fix.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_owned_builtin_nullcond_tochararray_is_accepted_spec_28_3_7) {
    expectRanAndPrinted(
        runAotChecked(loopProgram(
            "",
            "      var s: string? := \"abcd\";\n"
            "      var b := s?.ToCharArray();\n"
            "      using var y := move b;\n"
            "      sum += y!.Count;\n")),
        "800");
}

// ROW 8 — a second owned builtin outside both owned lists: stdlib §7.1
// `Stream.ReadAll(): owned Array<byte>` (over `/dev/null`, so the array is
// empty and the count is the loop's own). RED on the refuted fix.
BEZEL_TEST(ownership_move_borrowed_call_result_9711,
           move_of_owned_builtin_stream_readall_is_accepted_spec_28_3_7) {
    expectRanAndPrinted(
        runAotChecked(loopProgram(
            " import System.IO;",
            "      using var fs := new FileStream(\"/dev/null\", FileMode.Open, "
            "FileAccess.Read);\n"
            "      var b := fs.ReadAll();\n"
            "      using var y := move b;\n"
            "      sum += 1 + y.Count;\n")),
        "200");
}
