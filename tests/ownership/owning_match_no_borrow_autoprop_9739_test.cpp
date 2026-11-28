// Fix-forward tests for #9739 (reviewer finding F1 on 5ee101aba) — the
// "carries no borrow" decision of the owning-match sink rule must count a
// record's AUTO-PROPERTIES as storage.
//
// §3.6 (v0.360) *holds-borrows*: a type holds borrows when it holds "at least
// one borrow-carrying field, slot or payload"; §9.1 makes a positional
// component an auto-property and §9.2 makes a body record's storage its
// auto-properties, so a record with a class-typed auto-property holds a
// borrow. §28.3.8 provenance clause 1 therefore gives a captured copy of it
// the payload binding's scope, and the sink rule rejects storing the closure
// into a collection that outlives the arm. The first #9739 commit asked
// `sema::anyRecordStorageField`, which by contract skips auto-properties, so
// both programs below were ACCEPTED and ran into a heap-use-after-free under
// ASan (the base, which only skipped primitives, rejected them).
//
// per §28.3.8 (v0.360) provenance clause 1, §3.6, §9.1, §9.2, §35.5

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

// A copy (`var x: RW := b.rw;`) of a body record whose storage is a class-typed auto-property, captured by a closure stored into an outer collection. §9.2: a body record's storage IS its auto-properties, so `RW` holds a borrow. MEASURED on the first #9739 commit: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1, §3.6, §9.2, §35.5
BEZEL_TEST(owning_match_no_borrow_autoprop_9739, body_record_class_autoproperty_copy_captured) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Inner\n"
    "  public n: int;\n"
    "  public constructor(x: int) n := x; end constructor;\n"
    "end Inner;\n"
    "public record RW\n"
    "  public readonly property W: Inner;\n"
    "  public constructor(w: Inner)\n"
    "    W := w;\n"
    "  end constructor;\n"
    "end RW;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public owned inner: Inner;\n"
    "  public rw: RW;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    inner := new Inner(x);\n"
    "    rw := new RW(inner);\n"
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
    "        Has(b) => do var x: RW := b.rw; fs.Add(lambda() => x.W.n); end,\n"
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

// Same with a combined-form record `RC(K: int)` whose body adds an auto-property `W: Inner?`. §9.1 positional components and §9.2 body auto-properties are both storage. MEASURED on the first #9739 commit: accepted, ASan heap-use-after-free.
// per §28.3.8 (v0.360) provenance clause 1, §3.6, §9.2, §35.5
BEZEL_TEST(owning_match_no_borrow_autoprop_9739, combined_record_class_autoproperty_copy_captured) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Inner\n"
    "  public n: int;\n"
    "  public constructor(x: int) n := x; end constructor;\n"
    "end Inner;\n"
    "public record RC(K: int)\n"
    "  public property W: Inner? := null;\n"
    "end RC;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public owned inner: Inner;\n"
    "  public rc: RC;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    inner := new Inner(x);\n"
    "    rc := new RC(1);\n"
    "    rc.W := inner;\n"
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
    "        Has(b) => do var x: RC := b.rc; fs.Add(lambda() => x.W!.n); end,\n"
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

