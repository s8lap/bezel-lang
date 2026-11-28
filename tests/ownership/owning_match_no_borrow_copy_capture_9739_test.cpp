// Spec-derived tests for issue #9739 — the #9723 owning-match sink rule
// over-rejected a captured COPY of a payload field whose type carries no
// borrow but is not a primitive: an enum, a value-like choice, a record of
// scalar fields.
//
// §28.3.8 provenance clause 1 (v0.360): "a captured value that carries no
// borrow — a value type that holds none, a null-source value, a `string` —
// contributes nothing". An enum, a value-like choice (§35.4 rule 3: a
// value-like choice never holds a borrow) and a record whose storage fields
// all carry no borrow are value types that hold none, exactly as an `int`
// copy is. The copy-then-capture remedy the #9723 diagnostic names ("Copy
// the data the closure needs into a local and capture that") is what each
// program does. MEASURED on the base (r30-c1 @ 73c9111e9): rejected, though
// the program runs clean under ASan; the same programs on the pre-#9723 tree
// ran 0/200 bad.
//
// Each row runs 200 iterations under ASan (runAotChecked) and reads the
// captured data back, so a fix that admitted a dangling capture would show a
// wrong value or a sanitizer report. The borrow-carrying twins (`Object`,
// `Object?`, `Array<int>`, a function value, a generic `T`) stay rejected;
// they are green on the base and live in the conformance corpus candidates.
//
// per §28.3.8 (v0.360) provenance clause 1, §35.4 rule 3, §35.5

#include <string>

#include "support/aot_support.hpp"          // runAotChecked
#include "test_harness.hpp"

using bezel::test::runAotChecked;

// A copy of the payload's enum field (`var x: Color := b.c;`) captured by a closure stored into an outer collection. An enum carries no borrow.
// per §28.3.8 (v0.360) provenance clause 1, §35.5
BEZEL_TEST(owning_match_no_borrow_copy_capture_9739, enum_copy_captured_and_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public enum Color\n"
    "  Red, Green, Blue;\n"
    "end Color;\n"
    "public choice Tag A, B(s: string);\n"
    "end Tag;\n"
    "public record P(X: int, Y: int);\n"
    "public record R(Bx: Box);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public c: Color;\n"
    "  public t: Tag;\n"
    "  public owned arr: Array<int>;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
    "    c := Color.Green;\n"
    "    t := Tag.B(\"ab\");\n"
    "    arr := new Array<int>();\n"
    "    arr.Add(x);\n"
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
    "        Has(b) => do var x: Color := b.c; fs.Add(lambda() => int(x)); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// The assignment-sink twin of the enum copy; the same over-rejection on the base.
// per §28.3.8 (v0.360) provenance clause 1, §35.5
BEZEL_TEST(owning_match_no_borrow_copy_capture_9739, enum_copy_captured_and_assigned_to_outer_local) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public enum Color\n"
    "  Red, Green, Blue;\n"
    "end Color;\n"
    "public choice Tag A, B(s: string);\n"
    "end Tag;\n"
    "public record P(X: int, Y: int);\n"
    "public record R(Bx: Box);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public c: Color;\n"
    "  public t: Tag;\n"
    "  public owned arr: Array<int>;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
    "    c := Color.Green;\n"
    "    t := Tag.B(\"ab\");\n"
    "    arr := new Array<int>();\n"
    "    arr.Add(x);\n"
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
    "        Has(b) => do var x: Color := b.c; f := lambda() => int(x); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    total := total + f();\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}

// A copy of the payload's value-like choice field (`Tag A, B(s: string)`, §35.4 rule 3: never holds a borrow).
// per §28.3.8 (v0.360) provenance clause 1, §35.5
BEZEL_TEST(owning_match_no_borrow_copy_capture_9739, value_choice_copy_captured_and_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public enum Color\n"
    "  Red, Green, Blue;\n"
    "end Color;\n"
    "public choice Tag A, B(s: string);\n"
    "end Tag;\n"
    "public record P(X: int, Y: int);\n"
    "public record R(Bx: Box);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public c: Color;\n"
    "  public t: Tag;\n"
    "  public owned arr: Array<int>;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
    "    c := Color.Green;\n"
    "    t := Tag.B(\"ab\");\n"
    "    arr := new Array<int>();\n"
    "    arr.Add(x);\n"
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
    "        Has(b) => do var x: Tag := b.t; fs.Add(lambda() => x.ToString().Length); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2400\n"));
}

// The assignment-sink twin of the value-like choice copy.
// per §28.3.8 (v0.360) provenance clause 1, §35.5
BEZEL_TEST(owning_match_no_borrow_copy_capture_9739, value_choice_copy_captured_and_assigned_to_outer_local) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public enum Color\n"
    "  Red, Green, Blue;\n"
    "end Color;\n"
    "public choice Tag A, B(s: string);\n"
    "end Tag;\n"
    "public record P(X: int, Y: int);\n"
    "public record R(Bx: Box);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public c: Color;\n"
    "  public t: Tag;\n"
    "  public owned arr: Array<int>;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
    "    c := Color.Green;\n"
    "    t := Tag.B(\"ab\");\n"
    "    arr := new Array<int>();\n"
    "    arr.Add(x);\n"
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
    "        Has(b) => do var x: Tag := b.t; f := lambda() => x.ToString().Length; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    total := total + f();\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("12\n"));
}

// A copy of the payload's scalar-record field (`record P(X: int, Y: int)`): a value type that holds no borrow.
// per §28.3.8 (v0.360) provenance clause 1, §35.5
BEZEL_TEST(owning_match_no_borrow_copy_capture_9739, scalar_record_field_copy_captured_and_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public enum Color\n"
    "  Red, Green, Blue;\n"
    "end Color;\n"
    "public choice Tag A, B(s: string);\n"
    "end Tag;\n"
    "public record P(X: int, Y: int);\n"
    "public record R(Bx: Box);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public c: Color;\n"
    "  public t: Tag;\n"
    "  public owned arr: Array<int>;\n"
    "  public pp: P;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
    "    c := Color.Green;\n"
    "    t := Tag.B(\"ab\");\n"
    "    arr := new Array<int>();\n"
    "    arr.Add(x);\n"
    "    pp := new P(x, 1);\n"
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
    "        Has(b) => do var x: P := b.pp; fs.Add(lambda() => x.X); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
}

// The assignment-sink twin of the scalar-record field copy.
// per §28.3.8 (v0.360) provenance clause 1, §35.5
BEZEL_TEST(owning_match_no_borrow_copy_capture_9739, scalar_record_field_copy_captured_and_assigned_to_outer_local) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public enum Color\n"
    "  Red, Green, Blue;\n"
    "end Color;\n"
    "public choice Tag A, B(s: string);\n"
    "end Tag;\n"
    "public record P(X: int, Y: int);\n"
    "public record R(Bx: Box);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public c: Color;\n"
    "  public t: Tag;\n"
    "  public owned arr: Array<int>;\n"
    "  public pp: P;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
    "    c := Color.Green;\n"
    "    t := Tag.B(\"ab\");\n"
    "    arr := new Array<int>();\n"
    "    arr.Add(x);\n"
    "    pp := new P(x, 1);\n"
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
    "        Has(b) => do var x: P := b.pp; f := lambda() => x.X; end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    total := total + f();\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("199\n"));
}

// A record whose fields are a scalar record, a value-like choice and an enum: every storage field carries no borrow, so the copy does not.
// per §28.3.8 (v0.360) provenance clause 1, §35.5
BEZEL_TEST(owning_match_no_borrow_copy_capture_9739, nested_scalar_record_copy_captured_and_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public enum Color\n"
    "  Red, Green, Blue;\n"
    "end Color;\n"
    "public choice Tag A, B(s: string);\n"
    "end Tag;\n"
    "public record P(X: int, Y: int);\n"
    "public record R(Bx: Box);\n"
    "public record F(G: () -> int);\n"
    "public record N(Inner: P, T2: Tag, C2: Color);\n"
    "public record H(Inner: R);\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public name: string;\n"
    "  public c: Color;\n"
    "  public t: Tag;\n"
    "  public owned arr: Array<int>;\n"
    "  public nn: N;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "    name := \"n\";\n"
    "    c := Color.Green;\n"
    "    t := Tag.B(\"ab\");\n"
    "    arr := new Array<int>();\n"
    "    arr.Add(x);\n"
    "    nn := new N(new P(x,2), Tag.A, Color.Blue);\n"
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
    "        Has(b) => do var x: N := b.nn; fs.Add(lambda() => x.Inner.X + int(x.C2)); end,\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var g in fs do total := total + g(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("20300\n"));
}
