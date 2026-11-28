// Issue #9775 — `ToString()` on a concrete deserializer handle
// (`JsonDeserializer`, `BinaryDeserializer`; stdlib §2.15) compiled and was
// lowered to NOTHING: bound to a local it segfaulted (rc 139, the degraded
// `string` is null and `.Length` reads address 0x8), and passed to
// `Console.WriteLine` it printed nothing behind a #3079 warning.
//
// SPEC.  Language spec §8.1 (v0.360): "`Object` is the universal root. Every
// type derives from it", declaring `public virtual method ToString(): string`.
// §8.5: "The compiler-generated default returns: For classes: the type's
// **qualified name**", "The default and `FullName` are one rendering contract,
// not two".  Stdlib §2.15 declares `JsonDeserializer` / `BinaryDeserializer` /
// `BinarySerializer` as ordinary classes with no `ToString`, `Equals` or
// `GetHashCode` of their own (only `JsonSerializer` declares `ToString`), so
// the §8.5 / §8.3 defaults apply: the qualified name, reference identity and
// identity hash.  Stdlib §2.15 says these handles "are ordinary classes
// implementing `ISerializer`/`IDeserializer`".
//
// MECHANISM.  The serialization instance-method handler
// (`tryLowerSerializationCall`) claimed EVERY member of these receivers and
// lowered only the documented ones, so a universal Object member came back as
// "nothing lowered".  The `Object`-carrier spelling of the same value
// (`var o: Object := d; o.ToString()`) and the interpolation hole
// (`$"{d}"`) dispatch through the runtime vtable / the §8.5 literal and
// already answered; the direct spelling must agree with them.
//
// The rows compare the direct spelling with the carrier / interpolation
// spelling rather than against a literal module path: the text of the
// qualified name (the module a built-in handle is reported under) is
// `common::builtinClassModulePathOf`'s, a separate question from the lowering.

#include "support/aot_support.hpp"  // runAotChecked
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

std::string prog(const std::string& body) {
    return "module P; import System.Serialization; public class Program "
           "public static method Main(): int " + body +
           " return 0; end Main; end Program;";
}

}  // namespace

// The issue's own repro: the result is bound to a local and read.
BEZEL_TEST(serializer_handle_object_contract_9775, json_deserializer_tostring_bound_9775) {
    auto r = runAotChecked(prog(
        "  using var d := new JsonDeserializer(\"1\"); "
        "  var s := d.ToString(); "
        "  Console.WriteLine(s.Length > 0); "
        "  Console.WriteLine(s.EndsWith(\"JsonDeserializer\")); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\nTrue\n");
}

// The direct spelling agrees with the interpolation hole and the Object
// carrier for all three no-override handles, and prints (the second spelling
// of the issue: `Console.WriteLine(d.ToString())` printed nothing).
BEZEL_TEST(serializer_handle_object_contract_9775, all_three_handles_match_hole_and_carrier_9775) {
    auto r = runAotChecked(prog(
        "  using var jd := new JsonDeserializer(\"1\"); "
        "  using var bs := new BinarySerializer(); "
        "  using var bytes := bs.ToBytes(); "
        "  using var bd := new BinaryDeserializer(bytes.AsReadOnlySpan()); "
        "  var oj: Object := jd; "
        "  var ob: Object := bs; "
        "  var od: Object := bd; "
        "  Console.WriteLine(jd.ToString() = $\"{jd}\" and jd.ToString() = oj.ToString()); "
        "  Console.WriteLine(bs.ToString() = $\"{bs}\" and bs.ToString() = ob.ToString()); "
        "  Console.WriteLine(bd.ToString() = $\"{bd}\" and bd.ToString() = od.ToString()); "
        "  Console.WriteLine(jd.ToString() <> bd.ToString()); "
        "  Console.WriteLine(jd.ToString()); "
        "  Console.WriteLine(bs.ToString()); "
        "  Console.WriteLine(bd.ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The three printed names end in the type's own name, one per line.
    const std::string& out = r.stdoutText;
    BEZEL_EXPECT_TRUE(out.rfind("True\nTrue\nTrue\nTrue\n", 0) == 0);
    BEZEL_EXPECT_TRUE(out.find("JsonDeserializer\n") != std::string::npos);
    BEZEL_EXPECT_TRUE(out.find("BinarySerializer\n") != std::string::npos);
    BEZEL_EXPECT_TRUE(out.find("BinaryDeserializer\n") != std::string::npos);
}

// The interface heads `ISerializer` / `IDeserializer` (stdlib §2.14) hold the
// same handles; `ToString()` on them is `Object`'s virtual member, so the call
// answers what the concrete handle answers (JsonSerializer's declared
// override included).
BEZEL_TEST(serializer_handle_object_contract_9775, interface_head_tostring_dispatches_dynamically_9775) {
    auto r = runAotChecked(prog(
        "  using var js := new JsonSerializer(); "
        "  using var bs := new BinarySerializer(); "
        "  using var jd := new JsonDeserializer(\"1\"); "
        "  js.WriteInt(7); "
        "  var si: ISerializer := js; "
        "  var sb: ISerializer := bs; "
        "  var di: IDeserializer := jd; "
        "  Console.WriteLine(si.ToString() = js.ToString()); "
        "  Console.WriteLine(si.ToString()); "
        "  Console.WriteLine(sb.ToString() = bs.ToString()); "
        "  Console.WriteLine(di.ToString() = jd.ToString()); "
        "  Console.WriteLine(di.ToString().EndsWith(\"JsonDeserializer\")); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\n7\nTrue\nTrue\nTrue\n");
}

// §8.3: the default `Equals` is reference identity and `GetHashCode` the
// identity hash, so a handle equals itself and not another instance, and the
// direct hash agrees with the Object carrier's.  Both read the values the
// lowering produces.
BEZEL_TEST(serializer_handle_object_contract_9775, equals_and_gethashcode_default_to_identity_9775) {
    auto r = runAotChecked(prog(
        "  using var d1 := new JsonDeserializer(\"1\"); "
        "  using var d2 := new JsonDeserializer(\"1\"); "
        "  var o1: Object := d1; "
        "  Console.WriteLine(d1.Equals(d1)); "
        "  Console.WriteLine(d1.Equals(d2)); "
        "  Console.WriteLine(d1.GetHashCode() = o1.GetHashCode()); "
        "  Console.WriteLine(d1.GetHashCode() <> d2.GetHashCode()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\nFalse\nTrue\nTrue\n");
}

// The handle owns a heap block: loop it 200x under the checked oracle (ASan +
// LSan + dispose-exactly-once).  The row reads the rendered string, so a
// wrong lowering fails it, and a leak or double free fails the oracle.
BEZEL_TEST(serializer_handle_object_contract_9775, tostring_loop_200_owned_handle_9775) {
    auto r = runAotChecked(prog(
        "  var n := 0; "
        "  var i := 0; "
        "  while i < 200 do "
        "    using var d := new JsonDeserializer(\"1\"); "
        "    var s := d.ToString(); "
        "    if s.Length > 0 and s = $\"{d}\" then "
        "      n := n + 1; "
        "    end; "
        "    i := i + 1; "
        "  end; "
        "  Console.WriteLine(n); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}
