// narrow #8193 (§28.3.5 *The announcement table* row 4, §28.6, v0.368): an
// INSTANCE method with an unmarked class-typed return may not return a fresh
// owned value, at a built-in class as at a user class.
//
// §28.3.5 row 4, "a trivial-dispose class such as `Array<T>` included":
// "Instance/extension: return only a receiver-(parameter-)sourced borrow; a
// fresh owned value is rejected (§28.6) — declare `owned`."
//
// On the base only a `new` or an owned local of a USER class was rejected; the
// other shapes compiled, and `var c := u.F();` leaked the value (MEASURED on
// r30-c1 @ 340575875: 184 bytes in 2 allocations per call). Every row is red
// there.
//
// The STATIC cell of the row is "rejected" at the declaration. The check knew
// the built-in collections only; every built-in class is one now.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;

namespace {

void expectFreshReturnRejected(const std::string& members) {
    const JitResult r = bezel::test::runAot(
        "module M;\n"
        "import System.Text;\n"
        "import System.Threading;\n"
        "import System.Runtime.InteropServices;\n"
        "public class W\nend W;\n"
        "public class U\n"
        "  private owned _a: Array<int> := [1, 2];\n" +
        members +
        "end U;\n"
        "public class Program\n"
        "  public static method Main(): int => 0;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "may return only a receiver-sourced borrow"));
}

}  // namespace

BEZEL_TEST(instance_fresh_builtin_return_8193, new_array_28_3_5) {
    expectFreshReturnRejected(
        "  public method F(): Array<int> => new Array<int>();\n");
}

BEZEL_TEST(instance_fresh_builtin_return_8193, collection_literal_28_3_5) {
    expectFreshReturnRejected(
        "  public method F(): Dictionary<string, int> => [\"a\": 1];\n");
}

BEZEL_TEST(instance_fresh_builtin_return_8193, literal_local_28_3_5) {
    expectFreshReturnRejected(
        "  public method F(): Array<int>\n    var t: Array<int> := [1];\n"
        "    return t;\n  end F;\n");
}

BEZEL_TEST(instance_fresh_builtin_return_8193, moved_local_28_3_5) {
    expectFreshReturnRejected(
        "  public method F(): W\n    var t := new W();\n"
        "    return move t;\n  end F;\n");
}

BEZEL_TEST(instance_fresh_builtin_return_8193, owned_call_relay_28_3_5) {
    expectFreshReturnRejected(
        "  public method G(): owned W => new W();\n"
        "  public method F(): W => this.G();\n");
}

BEZEL_TEST(instance_fresh_builtin_return_8193, builtin_materializer_28_3_5) {
    expectFreshReturnRejected(
        "  public method F(): Array<int> => _a.ToArray();\n");
}

BEZEL_TEST(instance_fresh_builtin_return_8193, moved_builtin_parameter_28_3_5) {
    expectFreshReturnRejected(
        "  public method F(owned x: Exception): Exception\n"
        "    return move x;\n  end F;\n");
}

BEZEL_TEST(instance_fresh_builtin_return_8193, to_char_array_stdlib_9_6) {
    expectFreshReturnRejected(
        "  public method F(): Array<char> => \"abc\".ToCharArray();\n");
}

// §28.3.6 clause 2: `IOrderedEnumerable<T>` is outside the minting head set, so
// row 4 decides it (#9809's instance half).
BEZEL_TEST(instance_fresh_builtin_return_8193, ordered_query_28_3_6) {
    expectFreshReturnRejected(
        "  public method F(xs: Array<int>): IOrderedEnumerable<int>\n"
        "    return xs.OrderBy(lambda(x) => x);\n  end F;\n");
}

// The stdlib declares each member `owned`: the call hands over a new handle,
// buffer or element (§36.5 row 1), and a `throw` arm has no value (§36.4 K7.5).
BEZEL_TEST(instance_fresh_builtin_return_8193, owned_stdlib_member_36_5) {
    for (const char* method :
         {"FF(m: Mutex): Lock => m.Acquire()",
          "FF(m: Semaphore): SemaphoreToken => m.Acquire()",
          "FF(e: EventSource<int>): Subscription => "
          "e.Subscribe(lambda(q) => Console.Write(q))",
          "FF(q: OwningArray<StringBuilder>): StringBuilder => q.PopLast()",
          "FF(): CString => CString.From(\"a\")"})
        expectFreshReturnRejected(std::string("  public method ") + method +
                                  ";\n");
}

BEZEL_TEST(instance_fresh_builtin_return_8193, throw_arm_absorbs_36_4) {
    expectFreshReturnRejected(
        "  public method G(): owned W? => new W();\n"
        "  public method F(): W => this.G() ?? throw new Exception(\"none\");\n");
}

// §36.3: the local holds at the return what was assigned last, on every path.
BEZEL_TEST(instance_fresh_builtin_return_8193, assigned_local_36_3) {
    for (const char* body :
         {"var y: Array<int> := _a; y := [3]; return y;",
          "var y: Array<int> := _a; if _a.Count > 2 then y := [3]; end if; "
          "return y;",
          "var y: Array<int>; if _a.Count > 2 then y := [3]; else y := [4]; "
          "end if; return y;"}) {
        expectFreshReturnRejected("  public method F(): Array<int>\n    " +
                                  std::string(body) + "\n  end F;\n");
    }
}

// stdlib §3.1: `Append` returns the builder it is called on, here a fresh one.
BEZEL_TEST(instance_fresh_builtin_return_8193, builder_chain_36_5) {
    expectFreshReturnRejected(
        "  public method F(): StringBuilder =>\n"
        "      new StringBuilder(\"q\").Append(\"z\");\n");
}

// §37.3: a getter may not return a fresh owned value, and the built-in members
// that return `owned` are producers as a user method is.
BEZEL_TEST(instance_fresh_builtin_return_8193, getter_builtin_producer_37_3) {
    for (const char* body : {"_a.ToArray()", "_a.Sorted()", "_a[0..1]"}) {
        const JitResult r = bezel::test::runAot(
            "module M;\n"
            "public class C\n"
            "  private owned _a: Array<int> := [2, 1];\n"
            "  public property P: Array<int> => " + std::string(body) + ";\n"
            "end C;\n"
            "public class Program\n"
            "  public static method Main(): int => 0;\n"
            "end Program;\n");
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
            r, "getter may not return a freshly-produced owned value"));
    }
}

// §36.6 clause 2: a static method with a parameter to lend from passes the
// declaration check, and its body may still not supply a fresh value.
BEZEL_TEST(instance_fresh_builtin_return_8193, static_fresh_return_36_6) {
    const JitResult r = bezel::test::runAot(
        "module M;\n"
        "import System.Text;\n"
        "public class Program\n"
        "  public static method F(a: StringBuilder): StringBuilder =>\n"
        "      new StringBuilder(a.ToString());\n"
        "  public static method Main(): int => 0;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "a static method without `owned` lends its result"));
}

BEZEL_TEST(instance_fresh_builtin_return_8193, static_builtin_class_28_3_5) {
    for (const char* type :
         {"Exception", "StringBuilder", "Random", "Channel<int>",
          "TaskCompletionSource<int>", "IDisposable"}) {
        const std::string t = type;
        const JitResult r = bezel::test::runAot(
            "module M;\n"
            "import System.Text;\n"
            "public class W: IDisposable\n"
            "  destructor\n  end destructor;\n"
            "end W;\n"
            "public class Program\n"
            "  public static method F(): " + t + "\n    return new " +
            (t == "Exception" ? "Exception(\"x\")"
                              : t == "IDisposable" ? "W()" : t + "()") +
            ";\n  end F;\n"
            "  public static method Main(): int => 0;\n"
            "end Program;\n");
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        const std::string needle =
            "static method `F` returns class/interface type `" +
            t.substr(0, t.find('<')) + "` without `owned`";
        BEZEL_EXPECT_TRUE(
            bezel::test::diagnosticMessageContains(r, needle.c_str()));
    }
}

BEZEL_TEST(instance_fresh_builtin_return_8193, owned_meet_28_3_5) {
    expectFreshReturnRejected(
        "  public method F(b: bool): W =>\n"
        "      (if b then new W() else new W());\n");
}
