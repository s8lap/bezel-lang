// Regression tests for #9751 — in an owning-match arm, a closure that
// captures a VALUE-TYPE local built from the payload binding by a record
// construction (`var x := new R(b)`), a choice case construction
// (`var x := CB.Has(b)`) or a `with`, or a copied choice-typed field read
// only through a `case`, was ACCEPTED when stored into a longer-lived
// collection, and the stored closure read the disposed payload (ASan
// heap-use-after-free over a 200-iteration loop).
//
// §35.5 (v0.360): an `owned`-payload binding "is an owned local of the arm
// body's scope". §28.3.8 provenance clause 1: "a captured local or parameter
// of a value type that holds borrows (§3.6) [contributes] the sources of the
// borrows it carries, the count *The sources an argument contributes* item 3
// gives the same value as an argument", and the sink rule forbids storing a
// function value with a non-empty source set "in any collection". A record or
// choice built from `b` holds a borrow of `b` (items 1-3), so the closure
// carries `b`'s scope.
//
// Two causes, both on the owning-match route: the provenance trace
// (`collectOwningMatchSourceRoots`) followed copy chains only (`var x := b`,
// `b.f`), never a construction's arguments; and the capture walk skipped
// identifiers read inside a `case`, so a capture read only as a scrutinee
// was invisible (#6653's gap on this route).
//
// Every reject row is RED on r30-c1 @ 8f32cd0fb (accepted there). The two
// CONTROL rows are base-green boundary rows, red under the wrong fix each
// names.
//
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §28.3 *The sources
// an argument contributes*, §3.6, §35.5

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot, runAotChecked
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// One program per row: `body` is the `Has(b)` arm's block. `other` is a Box
// declared before every collection, so a borrow of it outlives them all.
std::string armProgram(const std::string& body) {
    return
    "module M;\n"
    "import System;\n"
    "public class Inner\n"
    "  public n: int;\n"
    "  public constructor(x: int) n := x; end constructor;\n"
    "end Inner;\n"
    "public record R(I: Box);\n"
    "public record H(Inner2: R, K: int);\n"
    "public record RM(I: Box, N: int);\n"
    "public record G<T>(V: T);\n"
    "public record RI(I: Inner);\n"
    "public choice CB None, Has(w: Box);\n"
    "end CB;\n"
    "public choice Mb<T> None, Some(v: T);\n"
    "end Mb;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public owned inner: Inner;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    inner := new Inner(x);\n"
    "  end constructor;\n"
    "end Box;\n"
    "public class Snap\n"
    "  public n: int;\n"
    "  public constructor(b: Box) n := b.v; end constructor;\n"
    "end Snap;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var other := new Box(7);\n"
    "    var outerR := new R(other);\n"
    "    var outerS := new Snap(other);\n"
    "    var rs := new Array<R>();\n"
    "    var fs := new Array<() -> int>();\n"
    "    var f: () -> int := lambda() => 0;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do " + body + " end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    for var r in rs do total := total + r.I.v; end;\n"
    "    Console.WriteLine(total + outerS.n);\n"
    "  end Main;\n"
    "end Program;\n";
}

}  // namespace

// The issue's own repro: `var x := new R(b)` over `record R(I: Box)`, the closure stored into `fs`. Base: accepted, ASan heap-use-after-free in the stored lambda.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, issue_repro_record_ctor_capture) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public record R(I: Box);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var x := new R(b); fs.Add(lambda() => x.I.v); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// The issue's copied-field bullet: `var x: Mb<Inner> := b.m` (a borrow-bearing generic choice field of the payload), read in the closure only as a `case` scrutinee. Base: accepted (the capture walk never entered the `case`), ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, copied_generic_choice_field_read_by_case) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Inner\n"
    "  public n: int;\n"
    "  public constructor(x: int) n := x; end constructor;\n"
    "end Inner;\n"
    "public choice Mb<T> None, Some(v: T);\n"
    "end Mb;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public owned inner: Inner;\n"
    "  public m: Mb<Inner>;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    inner := new Inner(x);\n"
    "    m := Mb<Inner>.Some(inner);\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var x: Mb<Inner> := b.m; fs.Add(lambda() => (case x of Some(w) => w.n, None => 0)); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// The issue comment's shape: a copied record field whose auto-property is a borrow-bearing choice (`property C: CB`), read in the closure as `case x.C of …` (§9.2: a body record's storage is its auto-properties). Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §9.2, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, copied_record_with_choice_autoproperty_read_by_case) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Inner: IN\n"
    "  public n: int;\n"
    "  public constructor(x: int) n := x; end constructor;\n"
    "  public method N(): int => n;\n"
    "end Inner;\n"
    "public interface IN\n"
    "  method N(): int;\n"
    "end IN;\n"
    "public choice CB None, Has(w: Inner);\n"
    "end CB;\n"
    "public record RC\n"
    "  public readonly property C: CB;\n"
    "  public constructor(c: CB) C := c; end constructor;\n"
    "end RC;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public owned inner: Inner;\n"
    "  public r: RC;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    inner := new Inner(x);\n"
    "    r := new RC(CB.Has(inner));\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var x: RC := b.r; fs.Add(lambda() => (case x.C of Has(w) => w.n, None => 0)); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// A record built from `b` (`new R(b)`) and then wrapped by another record (`new H(r, 1)`): the borrow is carried transitively through both constructions and the arm-local alias. Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, nested_record_ctor_through_local) {
    auto r = runAot(armProgram(
        "var r := new R(b); var x := new H(r, 1); fs.Add(lambda() => x.Inner2.I.v);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// The same construction bound to a nullable local (`var x: R? := new R(b)`); §3.6 reads `R?` as `R`. Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, nullable_record_local) {
    auto r = runAot(armProgram(
        "var x: R? := new R(b); fs.Add(lambda() => x!.I.v);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// A generic record instantiated at a class (`new G<Box>(b)` over `record G<T>(V: T)`) holds a borrow at that instantiation (§3.6 rule 2). Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, generic_record_ctor) {
    auto r = runAot(armProgram(
        "var x := new G<Box>(b); fs.Add(lambda() => x.V.v);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// A choice case construction (`CB.Has(b)` over `choice CB None, Has(w: Box)`) holds a borrow of its class-typed payload, and the closure reads the capture only as a `case` scrutinee. Base: accepted on both counts (the trace rooted `CB.Has(b)` at `CB`, and the capture walk never entered the `case`), ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, choice_case_ctor_read_by_case) {
    auto r = runAot(armProgram(
        "var x := CB.Has(b); fs.Add(lambda() => (case x of Has(w) => w.v, None => 0));"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// A generic choice case construction (`Mb<Box>.Some(b)`). Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, generic_choice_case_ctor) {
    auto r = runAot(armProgram(
        "var x := Mb<Box>.Some(b); fs.Add(lambda() => (case x of Some(w) => w.v, None => 0));"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// The issue's assignment-sink spelling: the closure is first bound to a function-typed arm-local, then stored (§28.3.8 provenance clause 6). Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, assignment_sink_via_function_local) {
    auto r = runAot(armProgram(
        "var x := new R(b); var g: () -> int := lambda() => x.I.v; fs.Add(g);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// The constructor argument is a class-typed member of the payload (`new RI(b.inner)`), a borrow rooted at `b` (§28.3 *The sources an argument contributes* item 1). Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, member_of_payload_as_ctor_arg) {
    auto r = runAot(armProgram(
        "var x := new RI(b.inner); fs.Add(lambda() => x.I.n);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// A `with` that assigns the payload into a record built from a longer-lived source (`new R(other) with(I := b)`, §9.5) holds the assigned borrow. Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, with_assigns_payload) {
    auto r = runAot(armProgram(
        "var x := new R(other) with(I := b); fs.Add(lambda() => x.I.v);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// An arm-local that reaches the record built from `b` by REASSIGNMENT is followed by the ordered walk's taint, which reads the same trace. Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, reassigned_local_taint) {
    auto r = runAot(armProgram(
        "var x := new R(other); x := new R(b); fs.Add(lambda() => x.I.v);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// The closure captures `b` itself, but reads it only inside a `case` scrutinee (`case CB.Has(b) of …`). Base: accepted (the capture walk never entered the `case`), ASan use of the freed payload.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, payload_in_case_scrutinee_of_lambda) {
    auto r = runAot(armProgram(
        "fs.Add(lambda() => (case CB.Has(b) of Has(w) => w.v, None => 0));"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// A plain inline array built from the payload (`var x: [1]Box := [b]`, §15.1) holds its element's borrow (§3.6). Base: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §3.6, §15.1, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, inline_array_literal_of_payload) {
    auto r = runAot(armProgram(
        "var x: [1]Box := [b]; fs.Add(lambda() => x[0].v);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b` into `fs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be stored in any collection (§28.3.8 provenance clause 1 and sink rule)"));
}

// The record itself, not a closure, stored into a borrowing collection that outlives the arm (`rs.Add(new R(b))`): the direct store route reads the same trace (§28.11 borrowing-collection store rule). Base: accepted, ASan heap-use-after-free at the later read.
// per §28.11 (v0.360) borrowing-collection store rule, §28.3.8, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, record_ctor_stored_directly) {
    auto r = runAot(armProgram(
        "rs.Add(new R(b));"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this `.Add(...)` stores a borrow of owning-match payload binding `b` into `rs`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "(§28.11 borrowing-collection store rule)"));
}

// The record assigned to a local declared outside the construct (`outerR := new R(b)`): §28.3.8's local-scope rule. Base: accepted.
// per §28.3.8 (v0.360) local-scope rule, §3.6, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, record_ctor_assigned_to_outer_local) {
    auto r = runAot(armProgram(
        "outerR := new R(b);"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this assignment stores owning-match payload binding `b`"));
}

// An expression-position arm whose VALUE is the record built from `b` (`Has(b) => new R(b)`): the record outlives the construct, whose completion disposes the payload. Base: accepted, ASan heap-use-after-free at `rr.I.v`.
// per §35.5 (v0.360), §28.3.8, §3.6, K8.3/K8.4
BEZEL_TEST(owning_match_ctor_provenance_9751, arm_value_record_ctor) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public record R(I: Box);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var other := new Box(7);\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      var rr := (case move o of Has(b) => new R(b), Empty => new R(other));\n"
    "      total := total + rr.I.v;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "this arm's value borrows owning-match payload binding `b`"));
}

// CONTROL (base-green; red under a fix that follows every constructor argument whatever its type): `new RM(other, b.v)` reads `b` but its `int` argument is a copy, so the record carries only `other`'s borrow, whose scope encloses `f`'s. 200 iterations under ASan: sum of 7 + i.
// The closure goes to a local: "While its source set is non-empty, a function value may not be stored in a field, in any collection" (§39.1, the sink rule, v0.388).
// per §28.3 (v0.360) *The sources an argument contributes* item 5, §28.3.8 provenance clause 1, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, control_scalar_arg_of_payload_admitted) {
    auto r = runAotChecked(armProgram(
        "var x := new RM(other, b.v); f := lambda() => x.I.v + x.N; total := total + f();"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("21307\n"));
}

// CONTROL (base-green; red under a fix that follows a CLASS construction's arguments): `new Snap(b)` builds a fresh owned object that copies `b.v`, so assigning it to an outer local is a transfer of a fresh value, not a borrow of `b`. 200 iterations under ASan: 200 + the last payload's 199.
// per §28.3 (v0.360) *The sources an argument contributes* item 5, §28.3.8 provenance clause 1, §35.5
BEZEL_TEST(owning_match_ctor_provenance_9751, control_class_ctor_from_payload_admitted) {
    auto r = runAotChecked(armProgram(
        "outerS := new Snap(b); total := total + 1;"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("399\n"));
}
