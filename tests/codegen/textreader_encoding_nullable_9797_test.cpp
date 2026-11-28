// Regression rows for #9797 (stdlib §7.4 / §3.2, spec §7.4 / §6.6, v0.360): the
// nullable forms of the two built-in classes `TextReader` and `Encoding`.
//
// #9787 named `Stream` in the codegen-local predicate isBuiltinTypeRefName so
// that `Stream?` lowers as a nullable pointer. `TextReader` and `Encoding` are
// in neither registry table, so the declaration-less single-part names
// `TextReader?` / `Encoding?` read as a BARE nullable TYPE PARAMETER and took
// the `{i8, i32}` placeholder while their `null` arguments, returns and field
// stores were typed as pointers: every spelling below fails the IR verifier (or
// drops the store, with an `internal:` warning) on r30-c1.
//
// The fix gives each the nullable carrier of its value, which is already the
// i32 it is as a non-nullable type (the TextReader descriptor; the Encoding
// kind tag, fix #7001), exactly as `TextWriter?` does. The rows use `null`
// values: `Console.In` and `Encoding.UTF8` have no runtime value as a plain
// argument in this compiler (#8383), and a user `TextReader` subclass instance
// passed as a `TextReader` is still a separate defect (#9304).

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

// `TextReader?` as a parameter: a null reaches the callee and the narrowed
// compare inside it is taken; the non-null arm is reached with a local
// narrowed from null (the same carrier, tag 0).
BEZEL_TEST(textreader_nullable_9797_2_1, parameter_narrowed_compare) {
    const std::string program =
        std::string("module M; import System.IO; "
        "class C "
        "  static method Take(r: TextReader?): int "
        "    if r <> null then return 1; end; "
        "    return 0; "
        "  end Take; "
        "  public static method Main(): int "
        "    Console.WriteLine(Take(null)); "
        "    var r: TextReader? := null; "
        "    Console.WriteLine(Take(r)); "
        "    return 0; "
        "  end Main; "
        "end C; ");
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n0\n"));
}

// `TextReader?` as a return type, and as a field of a class (default null, a
// store of null that must land and then read back null).
BEZEL_TEST(textreader_nullable_9797_2_1, return_and_field_store_land) {
    const std::string program =
        std::string("module M; import System.IO; "
        "class Holder "
        "  public r: TextReader? := null; "
        "end Holder; "
        "class C "
        "  static method Give(r: TextReader?): TextReader? "
        "    return r; "
        "  end Give; "
        "  static method Put(h: Holder, r: TextReader?) "
        "    h.r := r; "
        "  end Put; "
        "  public static method Main(): int "
        "    var g: TextReader? := Give(null); "
        "    if g = null then Console.WriteLine(0); end; "
        "    var h := new Holder(); "
        "    if h.r = null then Console.WriteLine(1); end; "
        "    Put(h, null); "
        "    var cur: TextReader? := h.r; "
        "    if cur = null then Console.WriteLine(2); end; "
        "    return 0; "
        "  end Main; "
        "end C; ");
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n1\n2\n"));
}

// A `TextReader?` local narrowed in a 200-iteration loop: 200 iterations of a
// null-tagged carrier give 200 (the loop is the 200x leg of the rule).
BEZEL_TEST(textreader_nullable_9797_2_1, narrowed_loop_200) {
    const std::string program =
        std::string("module M; import System.IO; "
        "class C "
        "  static method Live(t: TextReader?): int "
        "    if t = null then return 1; end; "
        "    return 0; "
        "  end Live; "
        "  public static method Main(): int "
        "    var total: int := 0; "
        "    for var i in 0..<200 do "
        "      var t: TextReader? := null; "
        "      total += Live(t); "
        "    end; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end C; ");
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// `Encoding?` as a parameter, a return type and a field, with null values.
// `Encoding` is abstract and `Encoding.UTF8` has no runtime value as a plain
// argument, so the non-null arm is reached only through the direct-call control
// below (stdlib §3.2: the singleton's `GetByteCount`). "h" + e-acute + "llo" is
// 6 UTF-8 bytes.
BEZEL_TEST(encoding_nullable_9797_3_2, parameter_return_field_null_land) {
    const std::string program =
        std::string("module M; import System.Text; "
        "class Holder "
        "  public e: Encoding? := null; "
        "end Holder; "
        "class C "
        "  static method Use(e: Encoding?): int "
        "    if e <> null then return 1; end; "
        "    return 0; "
        "  end Use; "
        "  static method Give(): Encoding? "
        "    return null; "
        "  end Give; "
        "  static method Put(h: Holder, e: Encoding?) "
        "    h.e := e; "
        "  end Put; "
        "  public static method Main(): int "
        "    Console.WriteLine(Use(null)); "
        "    var g: Encoding? := Give(); "
        "    if g = null then Console.WriteLine(1); end; "
        "    var h := new Holder(); "
        "    Put(h, null); "
        "    if h.e = null then Console.WriteLine(2); end; "
        "    Console.WriteLine(Encoding.UTF8.GetByteCount(\"héllo\")); "
        "    return 0; "
        "  end Main; "
        "end C; ");
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n1\n2\n6\n"));
}
