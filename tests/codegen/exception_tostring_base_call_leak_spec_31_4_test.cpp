// Regression tests for the fix-forward of #3302: `base.ToString()` inside a
// user exception's `ToString` override leaked one fresh string per call.
//
// Spec (v0.360):
//  - §31.4: `Exception` overrides §8.1's virtual `Object.ToString`, replacing
//    §8.5's class default "for `Exception` and for every type deriving from
//    it"; its result is the rendering of the receiver's qualified type name,
//    its `Message` and its chains, and "a derived class may override further,
//    as any class may" — so an override composes with `base.ToString()`.
//  - §28.9: a `string` the runtime minted is owned by whoever receives it and
//    discharged exactly once. (§28.3: a call's `string` result is owned.)
//
// The `base.ToString()` arm of the call lowering (§12.3) routes to the
// runtime rendering `bz_exc_tostring`, which returns a FRESH +1 string, but
// the ownership classification (`isPlusOneStringProducer`) still knew only
// the old §8.5 literal result (a static, never discharged): the consumer
// retained it on top of the producer's +1 and the producer's reference was
// never dropped. MEASURED on a1ed8a191 under forced ASan, 200 iterations of
// each program below: "SUMMARY: 9200 byte(s) leaked in 400 allocation(s)".
//
// Rows run under runAotChecked (checked disposal + generated-code ASan +
// leak check) and loop 200 times so the leak cannot hide in sanitizer noise.
//
// per §31.4, §28.9, §12.3 (v0.360)

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {
std::string stdoutChecked(const std::string& program) {
    auto r = runAotChecked(program);
    return (r.ran && r.exitCode == 0) ? r.stdoutText
                                      : std::string("<did-not-run>");
}

// The shared harness: 200 throw/catch/ToString rounds on `Ex`.
std::string program(const std::string& classBody, const std::string& exName) {
    return std::string("module TS5; ") + classBody +
        "public class Program "
        "  public static method Main() "
        "    var total := 0; "
        "    var last := \"\"; "
        "    var i := 0; "
        "    while i < 200 do "
        "      try "
        "        throw new " + exName + "(\"a\"); "
        "      catch "
        "        var o: Exception => do "
        "          var s := o.ToString(); total += s.Length; last := s; "
        "        end "
        "      end try; "
        "      i++; "
        "    end while; "
        "    Console.WriteLine($\"total={total} last={last}\"); "
        "  end Main; "
        "end Program;";
}
}  // namespace

// `=> base.ToString()`: the expression-bodied override returns the call.
BEZEL_TEST(exception_tostring_base_call_leak,
           override_returns_base_tostring_200x_spec_31_4) {
    BEZEL_EXPECT_EQ(stdoutChecked(program(
        "public class OvB: Exception "
        "  public constructor(m: string) base(m); end constructor; "
        "  public override method ToString(): string => base.ToString(); "
        "end OvB; ", "OvB")),
        "total=2000 last=TS5.OvB: a\n");
}

// `var b := base.ToString(); return b;`: the call bound to a local.
BEZEL_TEST(exception_tostring_base_call_leak,
           override_binds_base_tostring_to_local_200x_spec_31_4) {
    BEZEL_EXPECT_EQ(stdoutChecked(program(
        "public class OvC: Exception "
        "  public constructor(m: string) base(m); end constructor; "
        "  public override method ToString(): string "
        "    var b := base.ToString(); "
        "    return b; "
        "  end ToString; "
        "end OvC; ", "OvC")),
        "total=2000 last=TS5.OvC: a\n");
}

// The F2 row's own shape: the base rendering is an interpolation hole.
BEZEL_TEST(exception_tostring_base_call_leak,
           override_interpolates_base_tostring_200x_spec_31_4) {
    BEZEL_EXPECT_EQ(stdoutChecked(program(
        "public class Wrapped: Exception "
        "  public constructor(m: string) base(m); end constructor; "
        "  public override method ToString(): string => "
        "    $\"[{base.ToString()}]\"; "
        "end Wrapped; ", "Wrapped")),
        "total=3200 last=[TS5.Wrapped: a]\n");
}

// Control (both arms): an exception WITHOUT an override, rendered by a plain
// call and by an interpolation hole, 200 times, is neither leaked nor
// released twice (the fix must not turn the plain path into a double release).
BEZEL_TEST(exception_tostring_base_call_leak,
           control_plain_exception_tostring_and_interpolation_200x_spec_31_4) {
    BEZEL_EXPECT_EQ(stdoutChecked(
        "module TS5; "
        "public class Plain: Exception "
        "  public constructor(m: string) base(m); end constructor; "
        "end Plain; "
        "public class Program "
        "  public static method Main() "
        "    var total := 0; "
        "    var i := 0; "
        "    while i < 200 do "
        "      try "
        "        throw new Plain(\"a\"); "
        "      catch "
        "        var o: Exception => do "
        "          var s := o.ToString(); "
        "          var t := $\"<{o}>\"; "
        "          total += s.Length + t.Length; "
        "        end "
        "      end try; "
        "      i++; "
        "    end while; "
        "    Console.WriteLine($\"total={total}\"); "
        "  end Main; "
        "end Program;"),
        "total=5200\n");
}
