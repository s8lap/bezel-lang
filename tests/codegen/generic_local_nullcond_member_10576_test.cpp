// Codegen — #10576 / §14.1 *Generic declarations*, §7.5 *Null-conditional
// member access*, §26.4 *Type-parameter binding* (v0.361).
//
// THE DEFECT. A `?.` MEMBER read on a LOCAL receiver of a GENERIC class type
// (`q?.a` where `q: Pair<string, int>?`, `class Pair<K, V>`) read the member
// at the TEMPLATE layout instead of the RECEIVER's instantiation: the
// reference member was read as an `i32`, the interpolation hole then rendered
// the tagged carrier as a string, and the compiler ABORTED with an
// IR-verification failure ("GEP base pointer is not a vector or a vector of
// pointers" / "Load operand must be a pointer") — the program never ran.
//
// THE CAUSE. The `?.` spelling's storage-member path
// (`src/codegen/LlvmBackend_Exprs.cpp`, the `storageMemberOf` arm) computed
// the member's LAYOUT under the AMBIENT substitution. For a LOCAL receiver of
// a generic class type there is no enclosing generic declaration, so the
// ambient substitution is EMPTY and the owner is laid out at its TEMPLATE
// layout (`T -> i32`): a different byte offset and a different member type.
//
// THE FIX. The receiver's INSTANTIATION is recovered the way the `.` spelling
// recovers it (`Emitter::fieldAddr`) — the extension-block walk, then the
// receiver's OWN STATIC TYPE — and the owner's parameters bind to the
// receiver's ARGUMENTS through the ONE routine both spellings use
// (`Emitter::receiverInstantiationSubst`, src/codegen/LlvmBackend_Layout.cpp):
// positionally for the receiver's own class (§26.4), through the inheritance
// clause for an ancestor (§12 / §14.1). §7.5 rule 2: "`x?.M` resolves `M` as
// `x.M` does".
//
// The receiver's TYPE is recovered by the ONE routine BOTH spellings use
// (`Emitter::memberReadReceiverType`), so the local-receiver spelling takes
// the SAME path as the `.` spelling and the two cannot drift apart again.
//
// ORACLE. `runAot`; 200 iterations, exact stdout, no leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The issue's literal repro — a `?.` member read on a LOCAL receiver of a
// GENERIC class type.
// MEASURED pre-fix (r30-c1): the compiler ABORTED with an IR-verification
// failure ("GEP base pointer is not a vector or a vector of pointers",
// "Load operand must be a pointer") and the program never ran.
BEZEL_TEST(generic_local_nullcond_member_10576,
           issue_10576_literal_repro_local_generic_receiver_spec_14_1) {
    JitResult r = runAot(R"BZL(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
class C
  public static method Main(): int
    for var i in 0..<200 do
      using var p := new Pair<string, int>("hello", 4);
      var q: Pair<string, int>? := p;
      if i = 199 then
        Console.WriteLine($"{q?.a}");
        Console.WriteLine($"{q?.b}");
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "hello\n4\n");
    assertNoLeak(r);
}

// The same shape at EVERY type argument the generic class is instantiated
// with: `int`, `long`, `double`, `string`, and a CLASS argument (read through
// its own `?.` member). §26.4 binds the owner's parameters to the receiver's
// ARGUMENTS, so the member's layout — and its member type — follow the
// argument.
// MEASURED pre-fix (r30-c1): the compiler ABORTED with an IR-verification
// failure.
BEZEL_TEST(generic_local_nullcond_member_types_10576,
           issue_10576_local_generic_receiver_at_every_type_argument_spec_26_4) {
    JitResult r = runAot(R"BZL(module M;
class Leaf
  public tag: string;
  public constructor(t: string) tag := t; end;
end Leaf;
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
end Box;
class C
  public static method Main(): int
    for var i in 0..<200 do
      using var bi := new Box<int>(7);
      using var bl := new Box<long>(8);
      using var bd := new Box<double>(1.5);
      using var bs := new Box<string>("hi");
      using var bc := new Box<Leaf>(new Leaf("cls"));
      var qi: Box<int>? := bi;
      var ql: Box<long>? := bl;
      var qd: Box<double>? := bd;
      var qs: Box<string>? := bs;
      var qc: Box<Leaf>? := bc;
      if i = 199 then
        Console.WriteLine($"{qi?.v}");
        Console.WriteLine($"{ql?.v}");
        Console.WriteLine($"{qd?.v}");
        Console.WriteLine($"{qs?.v}");
        Console.WriteLine($"{qc?.v?.tag}");
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "7\n8\n1.5\nhi\ncls\n");
    assertNoLeak(r);
}

// The AUTO-PROPERTY spelling of the same read (§23.1): the property's storage
// is a field of the owner, so the read is the §7.5 read of a storage member
// at the receiver's instantiation — and an EXPRESSION-bodied property (§23.2)
// over it reads the same storage.
// MEASURED pre-fix (r30-c1): the compiler ABORTED with an IR-verification
// failure.
BEZEL_TEST(generic_local_nullcond_autoproperty_10576,
           issue_10576_local_generic_receiver_auto_property_spec_23_1) {
    JitResult r = runAot(R"BZL(module M;
class Box<T>
  public property V: T;
  public constructor(x: T) V := x; end;
  public property W: T => this.V;
end Box;
class C
  public static method Main(): int
    for var i in 0..<200 do
      using var bi := new Box<int>(7);
      using var bl := new Box<long>(9);
      using var bs := new Box<string>("hi");
      var qi: Box<int>? := bi;
      var ql: Box<long>? := bl;
      var qs: Box<string>? := bs;
      if i = 199 then
        Console.WriteLine($"{qi?.V}");
        Console.WriteLine($"{ql?.V}");
        Console.WriteLine($"{qs?.V}");
        Console.WriteLine($"{qi?.W}");
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "7\n9\nhi\n7\n");
    assertNoLeak(r);
}

// A NESTED GENERIC — the receiver's own type argument is itself a generic
// instantiation (`Box<Box<string>>`), so the owner's parameter binds to
// `Box<string>` and the member's layout is the inner instantiation's.
// MEASURED pre-fix (r30-c1): the read returned the TEMPLATE's carrier (the
// program printed "null" where the value is "deep").
BEZEL_TEST(generic_local_nullcond_nested_generic_10576,
           issue_10576_local_generic_receiver_nested_generic_spec_26_4) {
    JitResult r = runAot(R"BZL(module M;
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
end Box;
class C
  public static method Main(): int
    for var i in 0..<200 do
      using var inner := new Box<string>("deep");
      using var outer := new Box<Box<string>>(inner);
      var q: Box<Box<string>>? := outer;
      if i = 199 then
        Console.WriteLine($"{q?.v?.v}");
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "deep\n");
    assertNoLeak(r);
}

// An INHERITED member of a generic base (§12 / §14.1): the owner is the base,
// not the receiver's own class, so the base's parameters bind through the
// inheritance clause's base type arguments — never by position.
// MEASURED pre-fix (r30-c1): the compiler ABORTED with an IR-verification
// failure.
BEZEL_TEST(generic_local_nullcond_inherited_member_10576,
           issue_10576_local_generic_receiver_inherited_member_spec_12) {
    JitResult r = runAot(R"BZL(module M;
class Base<T>
  public t: T;
  public constructor(x: T) t := x; end;
end Base;
class Derived<U> : Base<U>
  public constructor(x: U) base(x); end;
end Derived;
class C
  public static method Main(): int
    for var i in 0..<200 do
      using var d := new Derived<string>("inh");
      var q: Derived<string>? := d;
      if i = 199 then
        Console.WriteLine($"{q?.t}");
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "inh\n");
    assertNoLeak(r);
}

// The same LOCAL receiver inside a GENERIC METHOD: the receiver's type
// argument is the method's own type parameter (`Box<U>`), so the owner's
// parameter binds to a type parameter that the monomorphized body resolves.
// MEASURED pre-fix (r30-c1): the read returned the TEMPLATE's carrier (the
// program printed an empty line where the value is "gm").
BEZEL_TEST(generic_local_nullcond_generic_method_10576,
           issue_10576_local_generic_receiver_in_generic_method_spec_14_1) {
    JitResult r = runAot(R"BZL(module M;
class Box<T>
  public v: T;
  public constructor(x: T) v := x; end;
end Box;
class C
  public static method Run<U>(b: Box<U>): string
    var q: Box<U>? := b;
    return $"{q?.v}";
  end Run;
  public static method Main(): int
    for var i in 0..<200 do
      using var b := new Box<string>("gm");
      if i = 199 then
        Console.WriteLine(Run<string>(b));
      end if;
    end for;
    return 0;
  end Main;
end C;
)BZL");
    didNotCrash(r, 0, "gm\n");
    assertNoLeak(r);
}
