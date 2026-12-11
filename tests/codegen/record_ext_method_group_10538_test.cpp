// Codegen — §27.6 / §28.14 (v0.361) / #10538: a RECORD extension's member
// method group, formed over `this` and handed to a `scoped` function-typed
// parameter.
//
// §27.6 (v0.361): "the instance is captured at formation — by reference for
// class- or interface-typed receivers, **by copy for value-shaped receivers**
// — a record, …". A record receiver is therefore captured BY COPY: the env
// block holds the record's VALUE (its struct bytes), and the thunk reloads
// that struct and spills it to hand the callee its `this` (a pointer to a
// spilled copy, §26.1 / #433).
//
// THE DEFECT (PRE-EXISTING on r30-c1, issue #10538). The MINT side stored the
// receiver's POINTER in the env — the `this`-qualified (and the bare) spelling
// INSIDE the extension's own body lowers to a pointer, §26.1 / #433 — while
// the THUNK read the record's STRUCT out of it, so the record's first field
// was read from the pointer's low half.
//
// MEASURED on r30-c1 (`build/bezelc`, this worktree):
//   * plain: `Console.WriteLine(h.Run())` printed -1205993216 (and 10357600 /
//     1512208288 on later runs — the value is NOT deterministic) where 6 was
//     expected; one run raised `Unhandled exception: System.OverflowException`
//     (exit 70);
//   * `--sanitize=address`: the same program printed -1205993216 and exited 0
//     with NO ASan report;
//   * a record extension over a record with a `string` field SEGVed (139) and,
//     under ASan, reported a stack-buffer-overflow READ of size 8 in
//     `bz$ext$M.N$Shout` through `thunk$0`.
//
// The CLASS twins of the same program are REFUSED by §28.14 (a capture-bearing
// closure is not admitted at a `scoped` parameter), so the record receiver is
// the only admitted shape — and the only one this defect reached.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's repro, split into its declarations and its `Main` body.
const char* kScoped =
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public record R(X: int); "
    "extension R "
    "  public method Twice(): int => this.X * 2; "
    "  public method Make(): owned H "
    "    return new H(this.Twice); "
    "  end Make; "
    "end; ";

// The same record extension, but the group is bound to a LOCAL instead of
// being handed to the `scoped` parameter — the capture is the same shape.
const char* kLocal =
    "public record R(X: int); "
    "extension R "
    "  public method Twice(): int => this.X * 2; "
    "  public method Make(): () -> int "
    "    var f: () -> int := this.Twice; "
    "    return f; "
    "  end Make; "
    "end; ";

// The BARE spelling inside the extension's own body (a member read resolving
// to the receiver, §9 "Value receivers are borrows").
const char* kBare =
    "public record R(X: int); "
    "extension R "
    "  public method Twice(): int => this.X * 2; "
    "  public method Make(): () -> int "
    "    var f: () -> int := Twice; "
    "    return f; "
    "  end Make; "
    "end; ";

void expectOut(const std::string& decls, const std::string& mainBody,
               const std::string& expected) {
    std::string src = "module M; " + decls +
        "public static class Program "
        "  public static method Main(): int " + mainBody +
        " return 0; end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

// The issue's literal repro: the group handed to the `scoped` parameter.
BEZEL_TEST(record_ext_method_group_10538, repro_scoped_parameter) {
    expectOut(kScoped,
              "var r := new R(3); using var h := r.Make(); "
              "Console.WriteLine(h.Run());",
              "6\n");
}

// The `this`-qualified group bound to a local.
BEZEL_TEST(record_ext_method_group_10538, this_qualified_local) {
    expectOut(kLocal,
              "var r := new R(3); var f := r.Make(); "
              "Console.WriteLine(f());",
              "6\n");
}

// The BARE spelling bound to a local.
BEZEL_TEST(record_ext_method_group_10538, bare_spelling_local) {
    expectOut(kBare,
              "var r := new R(3); var f := r.Make(); "
              "Console.WriteLine(f());",
              "6\n");
}

// Bind + invoke 200x: a mis-sized env block (the capture's bytes read as the
// receiver's struct) or a leak in the capture cell surfaces here — and under
// the ASan leg of the suite.
BEZEL_TEST(record_ext_method_group_10538, loop_200_bind_and_invoke) {
    expectOut(kScoped,
              "var ok := 0; "
              "for var i in 0..<200 do "
              "  var r := new R(i); using var h := r.Make(); "
              "  if h.Run() = i * 2 then ok += 1; end if; "
              "end for; "
              "Console.WriteLine(ok);",
              "200\n");
}
