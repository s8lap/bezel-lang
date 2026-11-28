// Spec-derived tests for issue #9723 — an OWNING-match transferred payload
// binding (`case move o of Has(b) => ...`) captured by a closure, or borrowed,
// and stored into a collection that outlives the arm.
//
// §35.5 *The owning match* (v0.360): "an `owned`-payload binding ... is an
// owned local of the arm body's scope". §28.3.8 provenance clause 1: a lambda
// literal contributes "a captured owned local its enclosing scope", and the
// sink rule: "While its source set is non-empty, a function value may not be
// stored in a field, in any collection, ...". §28.11 rejects a borrow of a
// scope-bound binding stored into a collection that outlives that scope.
//
// The plain owned-local twin (`var bx := new Box(i); fs.Add(lambda() =>
// bx.v);`) is rejected by the §28.11 store check; the arm binding has no
// entry in that check's depth map, and the owning-match arm walk (#4663,
// #4720) knew only the assignment and `return` store shapes, so every reject
// row below compiled clean on r30-c1 @ 950d66ce2 and failed under ASan.
//
// Every reject row asserts the diagnostic text, not just `!r.ran`.
//
// per §28.3.8 (v0.360) sink rule, provenance clauses 1 and 6; §28.11; §35.5

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

static const char* kOwnedLocalClause =
    "is an owned local of the arm body's scope, disposed at the arm's end "
    "(§35.5, K8.3)";
static const char* kSinkClause =
    "may not be stored in any collection (§28.3.8 provenance clause 1 and "
    "sink rule)";
static const char* kStoreClause =
    "borrow would outlive its source (§28.11 borrowing-collection store rule)";

// #9723's own repro. MEASURED on r30-c1 @ 950d66ce2: accepted, and under ASan
// the stored closures SEGV in `lam$0` reading `b.v` through a dead capture.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, issue_repro_arm_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "        Has(b) => fs.Add(lambda() => b.v),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The non-closure spelling: the binding itself stored into a borrowing
// collection (`fs.Add(b)`, `fs: Array<Box>`). The plain owned-local twin is
// rejected by §28.11's store rule. MEASURED on the base: accepted, ASan
// heap-use-after-free on the later `f.v` read.
// per §28.11 (v0.360) borrowing-collection store rule, §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, arm_binding_borrow_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "    var fs := new Array<Box>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => fs.Add(b),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f.v; end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this `.Add(...)` stores a borrow of owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kStoreClause));
}

// The closure reaches the store through an arm-local (`var g := lambda() =>
// b.v; fs.Add(g);`): §28.3.8 provenance clause 6, a local contributes the set
// of the forms it holds. MEASURED on the base: accepted, ASan SEGV in `lam$0`.
// per §28.3.8 (v0.360) provenance clauses 1 and 6, sink rule, §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, closure_through_arm_local_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "        Has(b) => do var g := lambda() => b.v; fs.Add(g); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The owning match over a temporary scrutinee (§35.5 form 1,
// `case OSlot.Has(new Box(i)) of`). Same escape, same verdict.
// per §28.3.8 (v0.360) sink rule, §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, temporary_scrutinee_arm_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "\n"
    "      case OSlot.Has(new Box(i)) of\n"
    "        Has(b) => fs.Add(lambda() => b.v),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// A sibling element-store member, `Queue<T>.Enqueue`.
// per §28.3.8 (v0.360) sink rule ("in any collection"), §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, arm_capture_enqueued) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "    var fs := new Queue<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => fs.Enqueue(lambda() => b.v),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this `.Enqueue(...)` stores a closure that captures owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// A `Dictionary<K, V>` value slot: each argument of the store is checked.
// per §28.3.8 (v0.360) sink rule ("in any collection"), §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, arm_capture_added_as_dictionary_value) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "    var fs := new Dictionary<int, () -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => fs.Add(i, lambda() => b.v),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var k in fs.Keys do total := total + fs[k](); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The sink rule is decided at the site, not by which arm runs: the program
// selects `Empty` on every iteration and is still rejected, as the plain
// owned-local twin is. On the base it compiled clean.
// per §28.3.8 (v0.360) sink rule ("judged at the site"), §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, arm_not_taken_still_rejected) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "    while i < 200 do\n"
    "      var o := OSlot.Empty;\n"
    "      case move o of\n"
    "        Has(b) => fs.Add(lambda() => b.v),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(fs.Count);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}

// The ASSIGNMENT store through an arm-local closure (`var g := lambda() =>
// b.v; f := g;`). The arm walk rejected the literal (`f := lambda() => b.v`)
// but its borrow gate admits no function type, so the alias was never traced.
// MEASURED on the base: accepted, ASan heap-use-after-free in `lam$1`.
// per §28.3.8 (v0.360) provenance clause 6, §35.5, K8.4
BEZEL_TEST(owning_match_arm_collection_store_9723, closure_through_arm_local_assigned_to_outer_local) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "    var f: () -> int := lambda() => 0;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var g := lambda() => b.v; f := g; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      total := total + f();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this assignment's closure captures owning-match payload binding `b`"));
}

// The copy-then-capture remedy at the assignment sink: `var v := b.v;
// f := lambda() => v;`. §28.3.8 clause 1: "a captured value that carries no
// borrow — a value type that holds none ... — contributes nothing". The base
// traced the `int` copy back to `b` through the alias map and rejected it.
// per §28.3.8 (v0.360) provenance clause 1
BEZEL_TEST(owning_match_arm_collection_store_9723, copy_then_capture_assigned_to_outer_local_accepted) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "    var f: () -> int := lambda() => 0;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var v := b.v; f := lambda() => v; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      total := total + f();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
}

// Boundary control (green on the base): the remedy the new diagnostic names,
// copy the data and capture the copy, still compiles and runs clean.
// per §28.3.8 (v0.360) provenance clause 1
BEZEL_TEST(owning_match_arm_collection_store_9723, copy_then_capture_added_to_collection_accepted) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "        Has(b) => do\n"
    "          var v := b.v;\n"
    "          fs.Add(lambda() => v);\n"
    "        end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
}

// Boundary control (green on the base): a BORROW of the binding stored into a
// collection declared inside the arm. The collection dies with the arm, so
// §28.11's store rule admits it. (The closure twin, `gs.Add(lambda() =>
// b.v)`, is rejected by §28.3.8 *Function-typed holders*, "any collection
// slot"; that gap is open issue #9358, so it is not pinned here.)
// per §28.11 (v0.360) borrowing-collection store rule, §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, arm_local_collection_borrow_store_accepted) {
    std::string src =
    "module M;\n"
    "import System;\n"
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
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do\n"
    "          var gs := new Array<Box>();\n"
    "          gs.Add(b);\n"
    "          for var g in gs do total := total + g.v; end;\n"
    "        end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
}

// An `Object`-typed copy of the binding is a borrow of it, not a value copy:
// `Object` is a class (§4), so §28.3.8 clause 1's "carries no borrow"
// exemption does not reach it. The capture of `x` is a capture of `b`.
// Rejected on the base; the first #9723 commit (e14e4e47c) accepted it, and
// the review MEASURED a heap-use-after-free in `lam$1` on 50 of 50 ASan runs.
// per §28.3.8 (v0.360) provenance clause 1, §35.5, K8.4
BEZEL_TEST(owning_match_arm_collection_store_9723, object_copy_capture_assigned_to_outer_local) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var f: () -> int := lambda() => 0;\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      var o := OSlot.Has(new Box(i));\n"
    "      case move o of\n"
    "        Has(b) => do var x: Object := b; f := lambda() => x.ToString().Length; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    total := total + f();\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this assignment's closure captures owning-match payload binding `b`"));
}

// The collection spelling of the same `Object` copy. Accepted, and a
// heap-use-after-free, on the base AND on e14e4e47c.
// per §28.3.8 (v0.360) provenance clause 1 and sink rule, §35.5
BEZEL_TEST(owning_match_arm_collection_store_9723, object_copy_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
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
    "        Has(b) => do var x: Object := b; fs.Add(lambda() => x.ToString().Length); end,\n"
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
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "this `.Add(...)` stores a closure that captures owning-match payload binding `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kOwnedLocalClause));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkClause));
}
