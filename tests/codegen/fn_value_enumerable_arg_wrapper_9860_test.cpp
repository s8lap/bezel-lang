// Codegen -- spec section 29.11 (a value whose static type is a user class
// implementing `IEnumerable<T>`, an `Array<T>`, a collection or a lazy query,
// passed at a pure `IEnumerable<T>` formal, reaches the callee as the
// vtable-backed enumerable) and section 27.7 (a call through a function value
// -- a lambda, a method group, a field of function type -- binds its
// arguments to the function type's formals as a direct call does), with
// section 28.3 *Unbound owned temporaries* and section 28.2 (exactly once),
// v0.360; issue 9860.
//
// The direct-call argument paths (`buildOrderedArgs` and the imported-callee
// arm) wrap such an argument in the section 29.11 wrapper. The FUNCTION-VALUE
// invoke path builds its own argument list and passed the raw class instance
// / collection pointer, so the callee body -- which reads its parameter
// through the wrapper's vtable -- dispatched through garbage: a
// stack-buffer-underflow / global-buffer-overflow in `lam$0` (or in the method
// a method group binds), and a wild jump for an `owned` formal.
//
// Every row goes through runAotChecked (ASan + LSan) and loops 200 times.
// `TSource` yields 1, 2, 3, 4, so `Count()` is 4 and the sum is 10. Each row
// prints the total, then how many `TSource`s were destroyed (each exactly
// once, section 28.2; LSan covers the wrappers and enumerators).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const std::string text = diagnosticText(r);
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("internal:") == std::string::npos);
}

// `members` are extra module-level classes (may be empty) and `go` defines
// `Go(i: int): int` inside Program; the 200-iteration loop adds `Go(i)`.
std::string program(const std::string& classes, const std::string& go) {
    return R"BZL(
module Conf;
public class Cnt
  public static D: int := 0;
end Cnt;
public class TEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public property Current: int => _i;
end TEnum;
public class TSource: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new TEnum();
  end GetEnumerator;
  destructor
    Cnt.D := Cnt.D + 1;
  end destructor;
end TSource;
)BZL" + classes + R"BZL(
public class Program
  public static method Boom(i: int): int
    if i >= 0 then throw new InvalidOperationException("x"); end;
    return i;
  end Boom;
  public static method RB(v: IEnumerable<int>): int return v.Count(); end RB;
  public static method Read(owned v: IEnumerable<int>): int
    return v.Count();
  end Read;
)BZL" + go + R"BZL(
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      total := total + Go(i);
    end for;
    Console.WriteLine(total);
    Console.WriteLine(Cnt.D);
  end Main;
end Program;
)BZL";
}

}  // namespace

// The issue's repro: a lambda with a borrowed `IEnumerable<int>` formal, called
// with a fresh `new TSource()` and with a named local. Red on the base:
// stack-buffer-underflow in `lam$0`.
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           issue_repro_lambda_borrowed_formal_new_and_named_29_11) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f := lambda(v: IEnumerable<int>): int => v.Count();\n"
        "    var q := new TSource();\n"
        "    return f(new TSource()) + f(q);\n"
        "  end Go;\n")), "1600\n400\n");
}

// The issue's `owned` spelling: the wrapper (owning the fresh source) is
// transferred to the lambda, which disposes it (section 28.3). Red on the
// base: global-buffer-overflow in `lam$0`.
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           lambda_owned_formal_new_28_3_transferred_temporary) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f := lambda(owned v: IEnumerable<int>): int => v.Count();\n"
        "    return f(new TSource());\n"
        "  end Go;\n")), "800\n200\n");
}

// `move q` at the lambda's `owned` formal (section 28.8.1). Red on the base:
// a wild jump (SEGV, PC in a non-executable region).
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           lambda_owned_formal_move_local_28_8_1_transfer) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f := lambda(owned v: IEnumerable<int>): int => v.Count();\n"
        "    var q := new TSource();\n"
        "    return f(move q);\n"
        "  end Go;\n")), "800\n200\n");
}

// A static METHOD GROUP bound to a borrowed `(IEnumerable<int>) -> int` slot
// (the review's f02 probe): the bound method reads its parameter through the
// wrapper exactly as a direct call's callee does.
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           static_method_group_borrowed_formal_27_7) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f: (IEnumerable<int>) -> int := RB;\n"
        "    return f(new TSource());\n"
        "  end Go;\n")), "800\n200\n");
}

// A static method group at an `owned` formal (the review's f01 probe): the
// bound method owns and disposes the wrapper.
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           static_method_group_owned_formal_28_3_transferred_temporary) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f: (owned IEnumerable<int>) -> int := Read;\n"
        "    return f(new TSource());\n"
        "  end Go;\n")), "800\n200\n");
}

// An INSTANCE method group bound to a borrowed formal.
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           instance_method_group_borrowed_formal_27_7) {
    expectClean(runAotChecked(program(
        "public class Reader\n"
        "  public constructor() end constructor;\n"
        "  public method R(v: IEnumerable<int>): int return v.Count(); end R;\n"
        "end Reader;\n",
        "  public static method Go(i: int): int\n"
        "    var r := new Reader();\n"
        "    var f: (IEnumerable<int>) -> int := r.R;\n"
        "    return f(new TSource());\n"
        "  end Go;\n")), "800\n200\n");
}

// An instance method group at an `owned` formal whose method STORES the
// parameter into an owned field: the wrapper outlives the call and is
// disposed once, with its holder (section 28.3, 28.8.1).
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           instance_method_group_owned_formal_stored_28_8_1_transfer) {
    expectClean(runAotChecked(program(
        "public class Holder\n"
        "  private owned _s: IEnumerable<int>? := null;\n"
        "  public constructor() end constructor;\n"
        "  public method Set(owned v: IEnumerable<int>) _s := v; end Set;\n"
        "  public method N(): int return _s!.Count(); end N;\n"
        "end Holder;\n",
        "  public static method Go(i: int): int\n"
        "    var h := new Holder();\n"
        "    var f: (owned IEnumerable<int>) -> () := h.Set;\n"
        "    f(new TSource());\n"
        "    return h.N();\n"
        "  end Go;\n")), "800\n200\n");
}

// A FIELD of function type holding a lambda whose body reads the parameter
// twice (`First()` and `Count()`).
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           function_typed_field_first_and_count_27_7) {
    expectClean(runAotChecked(program(
        "public class Holder\n"
        "  public F: (IEnumerable<int>) -> int;\n"
        "  public constructor()\n"
        "    F := lambda(v: IEnumerable<int>): int => v.First() + v.Count();\n"
        "  end constructor;\n"
        "end Holder;\n",
        "  public static method Go(i: int): int\n"
        "    var h := new Holder();\n"
        "    return h.F(new TSource());\n"
        "  end Go;\n")), "1000\n200\n");
}

// A block-bodied lambda that iterates its parameter with `for`-in.
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           lambda_for_in_over_parameter_29_11) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f := lambda(v: IEnumerable<int>): int => do\n"
        "      var s := 0;\n"
        "      for var x in v do s := s + x; end for;\n"
        "      return s;\n"
        "    end;\n"
        "    return f(new TSource());\n"
        "  end Go;\n")), "2000\n200\n");
}

// The null-conditional invoke `f?(...)` of a nullable function value: the
// same section 29.11 wrap on the non-null edge.
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           null_conditional_invoke_borrowed_formal_7_5_29_11) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f: ((IEnumerable<int>) -> int)? :=\n"
        "      lambda(v: IEnumerable<int>): int => v.Count();\n"
        "    return f?(new TSource()) ?? 0;\n"
        "  end Go;\n")), "800\n200\n");
}

// A LATER argument throws before the call runs: the wrapper minted for the
// `owned` formal never transferred, so the caller reclaims it (and the fresh
// source it owns) on the unwind edge (section 28.3 *Exception-path
// discharge*).
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           lambda_owned_formal_later_argument_throws_28_3_exception_path) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f := lambda(owned v: IEnumerable<int>, k: int): int => v.Count() + k;\n"
        "    var r := 0;\n"
        "    try\n"
        "      r := f(new TSource(), Boom(i));\n"
        "    catch\n"
        "      InvalidOperationException => do r := 1; end\n"
        "    end try;\n"
        "    return r;\n"
        "  end Go;\n")), "200\n200\n");
}

// The same wrap covers every section 29.11 family, not only a user class: a
// `LinkedList<int>` local at a lambda's borrowed formal, iterated with
// `for`-in.
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           lambda_borrowed_formal_linked_list_local_29_11) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f := lambda(v: IEnumerable<int>): int => do\n"
        "      var s := 0;\n"
        "      for var x in v do s := s + x; end for;\n"
        "      return s;\n"
        "    end;\n"
        "    var l := new LinkedList<int>();\n"
        "    l.AddLast(1); l.AddLast(2);\n"
        "    return f(l);\n"
        "  end Go;\n")), "600\n0\n");
}

// A lazy `Where` query at a lambda's borrowed formal (section 29.11 item 3:
// the frame stays deferred behind the argument wrapper).
BEZEL_TEST(fn_value_enumerable_arg_wrapper_9860,
           lambda_borrowed_formal_lazy_where_29_11) {
    expectClean(runAotChecked(program("",
        "  public static method Go(i: int): int\n"
        "    var f := lambda(v: IEnumerable<int>): int => v.Count();\n"
        "    var a: Array<int> := [1, 2, 3, 4];\n"
        "    return f(a.Where(lambda(x: int): bool => x > 1));\n"
        "  end Go;\n")), "600\n0\n");
}
