// Codegen: #9203 (§37.8, §36.1, v0.377). A record with string components that a
// method reads out of a built-in dictionary and returns. `d[k]` copies the record
// and borrows the slot's strings, so the copy named freed strings once the
// dictionary was gone. A local that such a call initializes now runs the
// method's owning face (src/codegen/OwningReturnFaces.hpp), whose `return` takes
// the references that the local gives back at its scope end.
//
// Every row loops 200 times and is red without the fix, on the leak or on the
// use-after-free that its comment names.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

namespace {

void expectClean(const std::string& program, const char* output,
                 const std::string& types = "") {
    JitResult r = runAotChecked(
        "module M; import System; import System.Collections; "
        "public record Entry(Name: string, N: int); " + types +
        "public class Program " + program + "end Program; ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(output) + "\n");
}

}  // namespace

// The issue's program. Without the fix: a use-after-free.
BEZEL_TEST(dict_record_return_9203, record_built_in_the_store_spec_37_8) {
    expectClean(
        "  public static method Get(d: Dictionary<string, Entry>, k: string): Entry => d[k]; "
        "  public static method Make(i: int): Entry "
        "    using var d := new Dictionary<string, Entry>(); "
        "    d[\"a\"] := new Entry(\"name\" + i.ToString(), i); "
        "    return Get(d, \"a\"); "
        "  end Make; "
        "  public static method Main() "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var e := Make(i); "
        "      t := t + e.Name.Length; "
        "    end; "
        "    Console.WriteLine(t); "
        "  end Main; ",
        "1290");
}

// The local gives its own reference back too, because the returned copy has one.
// Without the fix: one leaked string per call.
BEZEL_TEST(dict_record_return_9203, record_stored_from_a_local_spec_37_8) {
    expectClean(
        "  public static method Get(d: Dictionary<string, Entry>, k: string): Entry => d[k]; "
        "  public static method Make(i: int): Entry "
        "    using var d := new Dictionary<string, Entry>(); "
        "    var e := new Entry(\"name\" + i.ToString(), i); "
        "    d[\"a\"] := e; "
        "    return Get(d, \"a\"); "
        "  end Make; "
        "  public static method Main() "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var e := Make(i); "
        "      t := t + e.Name.Length; "
        "    end; "
        "    Console.WriteLine(t); "
        "  end Main; ",
        "1290");
}

// Each method on the way hands on the references that the innermost read took.
// Without the fix: a use-after-free.
BEZEL_TEST(dict_record_return_9203, through_two_helpers_and_a_forwarder_spec_37_8) {
    expectClean(
        "  public static method Get(d: Dictionary<string, Entry>, k: string): Entry => d[k]; "
        "  public static method Get2(d: Dictionary<string, Entry>, k: string): Entry => Get(d, k); "
        "  public static method Make(i: int): Entry "
        "    using var d := new Dictionary<string, Entry>(); "
        "    d[\"a\"] := new Entry(\"name\" + i.ToString(), i); "
        "    return Get2(d, \"a\"); "
        "  end Make; "
        "  public static method Outer(i: int): Entry => Make(i); "
        "  public static method Main() "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var e := Outer(i); "
        "      t := t + e.Name.Length; "
        "    end; "
        "    Console.WriteLine(t); "
        "  end Main; ",
        "1290");
}

// The string outlives the copy it was read from. Without the fix: a
// use-after-free.
BEZEL_TEST(dict_record_return_9203, string_kept_after_the_copy_spec_37_8) {
    expectClean(
        "  public static method Make(i: int): Entry "
        "    using var d := new Dictionary<string, Entry>(); "
        "    d[\"a\"] := new Entry(\"name\" + i.ToString(), i); "
        "    return d[\"a\"]; "
        "  end Make; "
        "  public static method Main() "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var s := \"\"; "
        "      if i >= 0 then "
        "        var e := Make(i); "
        "        s := e.Name; "
        "      end; "
        "      t := t + s.Length; "
        "    end; "
        "    Console.WriteLine(t); "
        "  end Main; ",
        "1290");
}

// The dictionary lives on, but the slot the copy came from does not. Without
// the fix: a use-after-free.
BEZEL_TEST(dict_record_return_9203, slot_overwritten_before_the_copy_is_read_spec_37_8) {
    expectClean(
        "  public static method Get(d: Dictionary<string, Entry>, k: string): Entry => d[k]; "
        "  public static method Main() "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      using var d := new Dictionary<string, Entry>(); "
        "      d[\"a\"] := new Entry(\"name\" + i.ToString(), i); "
        "      var e := Get(d, \"a\"); "
        "      d[\"a\"] := new Entry(\"other\", 0); "
        "      t := t + e.Name.Length; "
        "    end; "
        "    Console.WriteLine(t); "
        "  end Main; ",
        "1290");
}

// §12.3: `base.ToString()` in the face runs the base class's method, as it does
// in the method's function. Red on a face whose class the lowering cannot find:
// it ran the override.
BEZEL_TEST(dict_record_return_9203, base_call_in_the_face_spec_12_3) {
    expectClean(
        "  public static method Main() "
        "    using var s := new Sub(); "
        "    var e := s.Make(7); "
        "    Console.WriteLine(e.Name); "
        "  end Main; ",
        "base7",
        "public class Base "
        "  public override method ToString(): string => \"base\"; "
        "end Base; "
        "public class Sub: Base "
        "  public override method ToString(): string => \"sub\"; "
        "  public method Make(i: int): Entry "
        "    using var d := new Dictionary<string, Entry>(); "
        "    d[\"a\"] := new Entry(base.ToString() + i.ToString(), i); "
        "    return d[\"a\"]; "
        "  end Make; "
        "end Sub; ");
}

// §14.1: a setter that the class inherits from `Holder<string>` writes at that
// instantiation's layout. Red on such a face: it wrote into the string's slot.
BEZEL_TEST(dict_record_return_9203, inherited_generic_setter_in_the_face_spec_14_1) {
    expectClean(
        "  public static method Main() "
        "    using var s := new Sub(); "
        "    var e := s.Make(7); "
        "    Console.WriteLine(e.Name + s.Text()); "
        "  end Main; ",
        "name7gg9",
        "public class Holder<T> "
        "  protected _g: T; "
        "  protected _n: int := 4; "
        "  public constructor(g: T) _g := g; end constructor; "
        "  public property Count: int get => _n; set => _n := value; end Count; "
        "end Holder; "
        "public class Sub: Holder<string> "
        "  public constructor() base(\"gg\"); end constructor; "
        "  public method Text(): string => _g + _n.ToString(); "
        "  public method Make(i: int): Entry "
        "    using var d := new Dictionary<string, Entry>(); "
        "    d[\"a\"] := new Entry(\"name\" + i.ToString(), i); "
        "    Count := 9; "
        "    return d[\"a\"]; "
        "  end Make; "
        "end Sub; ");
}
