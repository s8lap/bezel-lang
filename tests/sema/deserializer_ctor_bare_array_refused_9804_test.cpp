// Issue #9804 (campaign builtin-call-admission): the built-in BinaryDeserializer
// and JsonDeserializer constructors silently ACCEPTED a bare `Array<byte>`
// argument, and every read through the result crashed.
//
// SPEC.  The serialization-formats section of the standard library (stdlib
// §2.15, v0.360) declares the inputs as a read-only byte span and a read-only
// array span (plus `string` for JSON): no constructor takes `Array<byte>`.  Spec §5.1 (v0.360) lists the implicit conversions (identity,
// widening, constant narrowing) and has no `Array<T>` -> `ReadOnlyArraySpan<T>`
// one; the same argument at a user method taking `ReadOnlyArraySpan<byte>` is
// rejected with "not implicitly convertible to the target type (§5.1)".  The
// spec-valid spelling is `a.AsReadOnlySpan()`.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

std::string prog(const std::string& members, const std::string& body) {
    return "module P; import System.Serialization; public class Program " +
           members + " public static method Main(): int " + body +
           " return 0; end Main; end Program;";
}

bool refused(const std::string& src, const char* ctor) {
    auto r = runAot(src);
    if (r.ran) return false;
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    return diagnosticMessageContains(r, ctor) &&
           diagnosticMessageContains(
               r, "has a type that is not implicitly convertible to the "
                  "target type (\xC2\xA7""5.1)");
}

}  // namespace

BEZEL_TEST(deserializer_ctor_bare_array_refused_9804, binary_fresh_array_refused) {
    BEZEL_EXPECT_TRUE(refused(
        prog("", "using var d := new BinaryDeserializer(new Array<byte>(8));"),
        "`BinaryDeserializer`"));
}

BEZEL_TEST(deserializer_ctor_bare_array_refused_9804, binary_bound_local_refused) {
    BEZEL_EXPECT_TRUE(refused(
        prog("", "var a := new Array<byte>(8); "
                 "using var d := new BinaryDeserializer(a);"),
        "`BinaryDeserializer`"));
}

BEZEL_TEST(deserializer_ctor_bare_array_refused_9804, json_fresh_array_refused) {
    BEZEL_EXPECT_TRUE(refused(
        prog("", "using var d := new JsonDeserializer(new Array<byte>(8));"),
        "`JsonDeserializer`"));
}

BEZEL_TEST(deserializer_ctor_bare_array_refused_9804, json_bound_local_refused) {
    BEZEL_EXPECT_TRUE(refused(
        prog("", "var a := new Array<byte>(8); "
                 "using var d := new JsonDeserializer(a);"),
        "`JsonDeserializer`"));
}

BEZEL_TEST(deserializer_ctor_bare_array_refused_9804, binary_named_input_refused) {
    BEZEL_EXPECT_TRUE(refused(
        prog("", "var a := new Array<byte>(8); "
                 "using var d := new BinaryDeserializer("
                 "ignoreUnknownFields := true, input := a);"),
        "`BinaryDeserializer`"));
}

BEZEL_TEST(deserializer_ctor_bare_array_refused_9804, json_with_options_refused) {
    BEZEL_EXPECT_TRUE(refused(
        prog("", "var a := new Array<byte>(8); "
                 "var o := new JsonOptions(false, 2, false, false, 64); "
                 "using var d := new JsonDeserializer(a, o);"),
        "`JsonDeserializer`"));
}

// A field of type Array<byte> read through `this`-less static access.
BEZEL_TEST(deserializer_ctor_bare_array_refused_9804, binary_static_field_refused) {
    BEZEL_EXPECT_TRUE(refused(
        prog("private static readonly buf: Array<byte> := new Array<byte>(8);",
             "using var d := new BinaryDeserializer(buf);"),
        "`BinaryDeserializer`"));
}

// Control (base-green): the spec-valid spelling stays admitted.
BEZEL_TEST(deserializer_ctor_bare_array_refused_9804, as_read_only_span_admitted_control) {
    auto r = runAot(prog("", "var a := new Array<byte>(8, 0); "
                             "using var d := new BinaryDeserializer(a.AsReadOnlySpan()); "
                             "using var j := new JsonDeserializer(a.AsReadOnlySpan()); "
                             "Console.WriteLine(\"ok\");"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}
