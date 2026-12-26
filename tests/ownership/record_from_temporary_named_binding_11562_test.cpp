// Regression tests for issue #11562 — §9.7 / §22.5 (v0.377): the §9.7
// borrow-lifetime check must pair a record's field with the ARGUMENT that
// BINDS it.
//
// §9.7 (v0.377), the no-temporary-source bullet: "A borrow-bearing record may
// not be constructed from a temporary bound to one of its borrow-carrying
// fields. A construction argument that is a temporary — a collection or array
// literal, or a fresh call result that is not bound to a named location — has
// a lifetime that ends at the construction expression, so the record would
// immediately outlive that borrow's source (a dangling borrow)."
//
// §22.5 (v0.377): "naming an argument changes which parameter it binds to,
// never when it runs" — the rule that says WHICH argument binds which field.
//
// The check walked the record's fields and the construction's arguments with
// ONE index, so the field at position i was judged against the argument at
// position i. The verdict therefore followed the argument's SPELLING rather
// than its BINDING: a valid program was refused and the dangling construction
// the diagnostic names was admitted.
//
// Every row below is RED on the pre-fix base.
//
// per §9.7, §22.5, §35.3, v0.377, #11562.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::parseAndCheckOwnership;
using bezel::test::runAotChecked;

namespace {

// True iff an ERROR diagnostic whose message contains `needle` was emitted.
bool hasError(const std::string& src, const std::string& needle) {
    auto r = parseAndCheckOwnership(src);
    return bezel::test::hasErrorMessage(r, needle);
}

// The program's stdout with a SINGLE trailing line-ending stripped —
// Console.WriteLine appends Console.NewLine ("\n" on Unix, "\r\n" on
// Windows), so the bare value is the platform-independent expectation.
std::string stdoutOf(const bezel::test::JitResult& r) {
    std::string out = r.stdoutText;
    if (!out.empty() && out.back() == '\n') {
        out.pop_back();
        if (!out.empty() && out.back() == '\r') out.pop_back();
    }
    return out;
}

// The program compiled, ran to completion under the ASan/LSan net, and
// printed exactly `out`. The toolchain-skip check is LOUD (never an absorbing
// guard): a box whose clang cannot link ASan FAILS the row instead of
// reporting a clean pass that proved nothing.
void expectPrinted(const std::string& src, const std::string& out) {
    auto r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(stdoutOf(r), out);
}

// ---------------------------------------------------------------------------
// ROW 1 — the dangling construction is REFUSED (the issue's second repro).
//
// `new RD(B := new Dictionary<int, int>(), A := x)` binds the fresh call result
// to the borrow-carrying field `B` (§22.5: the named argument `B` binds the
// parameter `B`). The temporary's lifetime ends at the construction
// expression, so the record would immediately outlive that borrow's source —
// §9.7 rejects it, naming the field the argument BINDS.
//
// ON THE BASE this program was ADMITTED and printed `5,0`: the positional walk
// paired `A := x` (a named local) with the borrow-carrying field `B` and read
// it as "not a temporary", while the temporary that actually binds `B` was
// judged against the int field `A`.
// ---------------------------------------------------------------------------
BEZEL_TEST(record_from_temporary_named_binding_11562,
           named_temporary_binding_refused_9_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public record RD(A: int, B: Dictionary<int, int>); "
        "public class Program "
        "  public static method Main(): int "
        "    var x := 5; "
        "    var r := new RD(B := new Dictionary<int, int>(), A := x); "
        "    Console.WriteLine($\"{r.A},{r.B.Count}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_TRUE(hasError(src, "a borrow-bearing record may not be "
                                  "constructed from a temporary"));
    // The diagnostic names the field the argument BINDS (`B`), not the field
    // at the argument's source position.
    BEZEL_EXPECT_TRUE(hasError(src, "borrow-carrying field `B`"));
}

// ---------------------------------------------------------------------------
// ROW 2 — the valid construction is ADMITTED (the issue's first repro).
//
// `new RD(B := d, A := 5)` binds the named local `d` to the borrow-carrying
// field `B`. §9.7's own remedy is "bind the source to a named local whose
// scope outlives the record and pass that", so the program is admitted — and
// the record really does hold the dictionary (the program prints `5,0`).
//
// ON THE BASE this program was REFUSED with the §9.7 dangling-borrow
// diagnostic naming the field `B` — the check had paired the OTHER argument
// (`A := 5`, a temporary) with the field `B`.
// ---------------------------------------------------------------------------
BEZEL_TEST(record_from_temporary_named_binding_11562,
           named_local_binding_admitted_9_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public record RD(A: int, B: Dictionary<int, int>); "
        "public class Program "
        "  public static method Main(): int "
        "    var d := new Dictionary<int, int>(); "
        "    var r := new RD(B := d, A := 5); "
        "    Console.WriteLine($\"{r.A},{r.B.Count}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "5,0");
}

// ---------------------------------------------------------------------------
// ROW 3 — the diagnostic names the field the argument BINDS.
//
// `new R(C := new Dictionary<int, int>(), B := new Dictionary<int, int>(), A :=
// 5)` binds the FIRST temporary to the field `C` (§22.5), not to the field at
// the argument's source position.
//
// ON THE BASE this program was refused too, but the diagnostic named the field
// `B` — the positional walk had paired field `B` with the second argument.
// The verdict is the same; the NAME is what §9.7's remedy depends on ("bind
// the source to a named local … and pass that" — the reader has to know WHICH
// field to bind), so the name is part of the diagnostic's meaning.
// ---------------------------------------------------------------------------
BEZEL_TEST(record_from_temporary_named_binding_11562,
           diagnostic_names_bound_field_9_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public record R(A: int, B: Dictionary<int, int>, C: Dictionary<int, int>); "
        "public class Program "
        "  public static method Main(): int "
        "    var r := new R(C := new Dictionary<int, int>(), "
        "                   B := new Dictionary<int, int>(), A := 5); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_TRUE(hasError(src, "a borrow-bearing record may not be "
                                  "constructed from a temporary"));
    BEZEL_EXPECT_TRUE(hasError(src, "borrow-carrying field `C`"));
}

// ---------------------------------------------------------------------------
// ROW 4 — the CHOICE-CASE twin of ROW 2 (§35.3 / §9.7).
//
// §9.7, read for choices: "Choices that hold borrows … are subject to this
// section's borrow-lifetime rules — the bullet list below, its null-source
// forms included — with 'record' read as 'record or choice' throughout".
// §35.3: "constructing a choice that holds borrows … from a temporary bound
// to a borrow-carrying payload is rejected (bind the source to a named local
// first)".
//
// `Opt.Some(N := 5, V := o)` binds the named local `o` to the
// borrow-carrying payload `V` — so it is admitted.
//
// ON THE BASE this program was REFUSED: the positional walk paired payload `V`
// with the argument `N := 5` (a temporary) and read it as a dangling borrow.
// ---------------------------------------------------------------------------
BEZEL_TEST(record_from_temporary_named_binding_11562,
           choice_named_local_payload_admitted_35_3) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Src public method Id(): int => 1; end Src; "
        "public choice Opt Some(V: Src, N: int), None; end Opt; "
        "public class Program "
        "  public static method Main(): int "
        "    var o := new Src(); "
        "    var a := Opt.Some(N := 5, V := o); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "ok");
}

// ---------------------------------------------------------------------------
// ROW 5 — the §9.7 RETURN escape reads the bound field too.
//
// §9.7 (v0.301): "a borrow-bearing record may not outlive the source of any
// borrow it contains", and a borrow of a plain PARAMETER has no source the
// caller can re-establish. The escape walker pairs the record's fields with
// the construction's arguments, so the same §22.5 binding decides which
// argument is the borrow's source.
//
// `new Holder(p.AsSpan(), N := 1)` binds the span to the borrow-carrying
// field `S` POSITIONALLY and the int field `N` by name — a legal §22.5
// spelling (positional arguments precede named ones). The span's source is
// the parameter `p`, so the return is rejected.
//
// ON THE BASE this program was ADMITTED: the hand-rolled lookup the walker
// used STOPPED at the first positional argument of a mixed call, so the
// borrow-carrying field `S` was left unbound and never checked. The named
// spelling of the same shape (`new Holder(N := 1, S := p.AsSpan())`) was
// already rejected on the base — the verdict must not follow the spelling.
// `Make` is an instance method: since #3054 a static one may lend `p` (§9.7).
// ---------------------------------------------------------------------------
BEZEL_TEST(record_from_temporary_named_binding_11562,
           mixed_call_positional_borrow_escape_rejected_9_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public record Holder(S: ArraySpan<int>, N: int); "
        "public class Program "
        "  public method Make(p: Array<int>): Holder "
        "    return new Holder(p.AsSpan(), N := 1); "
        "  end Make; "
        "  public static method Main(): int "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_TRUE(hasError(src, "may not outlive the source of any borrow "
                                  "it carries"));
}

// ---------------------------------------------------------------------------
// ROW 6 — the §9.7 NULL-SOURCE form reads the bound field too.
//
// §9.7, the null-source form: "A borrow-bearing record may not be stored in
// a static field of any type, except when every reference-typed field … of
// the value is `null`". A record whose only reference-typed component is
// `null` carries no borrow, so it is admissible wherever a null-source value
// is.
//
// `new RN(B := 5, A := null)` binds the `null` to the reference-typed field
// `A` (§22.5) — so the value IS null-source.
//
// ON THE BASE this program was REFUSED: the null-source recognizer paired the
// reference-typed field `A` with the argument at position 0 (`B := 5`), read
// it as non-null, and so denied the form a null `A` establishes. The
// positional spelling of the same value (`new RN(null, 5)`) was admitted on
// the base and stays admitted — the verdict must not follow the spelling.
// ---------------------------------------------------------------------------
BEZEL_TEST(record_from_temporary_named_binding_11562,
           null_source_named_form_admitted_9_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Obj public method Id(): int => 1; end Obj; "
        "public record RN(A: Obj?, B: int); "
        "public class Holder "
        "  private owned _xs: Array<RN> := new Array<RN>(); "
        "  public method Add(): int "
        "    _xs.Add(new RN(B := 5, A := null)); "
        "    return 0; "
        "  end Add; "
        "end Holder; "
        "public class Program "
        "  public static method Main(): int "
        "    using var h := new Holder(); "
        "    h.Add(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectPrinted(src, "ok");
}

} // namespace
