// Codegen — #10079 / #10427 / #10429: §14.2 *Interface conformance*, §11.2
// *Generic members*, §14.1, §7.5 (v0.361).
//
// THE DEFECT. A bound call `e.Get(x)` / `e?.Get(x)` on a bare type-parameter
// receiver `E` under `where E: IGet<X>` reaches a concrete class or record
// whose `Get` is the witness of `IGet<X>.Get`. The interface's own parameter
// `T` was never bound for the call: no receiver arm matched a bare type
// parameter, so the call was typed at the erased `T` (i32) while the witness
// returns `X` — IR verification failed (`ret i32` / `ret { i8, i32 }` into a
// `ptr` function), or, for an `int?` instantiation, a garbage value was
// printed. Where the caller's own parameter happened to be named `T` the
// name-keyed lookup aliased it to the interface's `T`; a caller whose bound
// argument is spelled `A`, or whose RECEIVER parameter is named `T`, broke.
//
// THE FIX binds the interface's parameters from the instantiation the
// RECEIVER's substituted type implements
// (`TypeInstantiator::interfaceInstantiations`), never by matching names
// against the caller's map.
//
// Spellings: `a_spelled` = `where E: IGet<A>` with `A` a method type
// parameter; `t_spelled_receiver` = `BT<T>(e: T, ...) where T: IGet<X>`;
// `concrete_bound` = `where E: IGet<X>`. Every row below is red on r30-c1
// (the commit body names the measured pre-fix result per row); the
// base-green twins (e.g. `where E: IGet<T>`) are corpus candidates.
//
// ORACLE. `runAot`; 200 iterations, exact stdout, no leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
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

// #10079 literal repro. MEASURED pre-fix (r30-c1): "Function return type does not match operand type of return inst! ret i32".
BEZEL_TEST(generic_iface_bound_receiver_10079, issue_10079_literal_repro_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class R: IGet<string>
  public tag: string;
  public constructor(t: string) tag := t; end constructor;
  public method Get(x: string): string
    return x + tag;
  end Get;
end R;
public class Prog
  static method DS<E>(e: E): string where E: IGet<string>
    return e.Get("x");
  end DS;
  public static method Main()
    for var i in 0..<200 do
      var r := new R("!");
      var s := DS<R>(r);
      if i = 199 then Console.WriteLine(s); end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}

// #10427 literal repro. MEASURED pre-fix (r30-c1): "Function return type does not match operand type of return inst! ret { i8, i32 }".
BEZEL_TEST(generic_iface_bound_receiver_10079, issue_10427_literal_repro_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class C: IGet<string>
  public method Get(x: string): string
    return x + "!";
  end Get;
end C;
public class Prog
  static method DN<E>(e: E?): string? where E: IGet<string>
    return e?.Get("q");
  end DN;
  public static method Main()
    for var i in 0..<200 do
      var c := new C();
      var n: C? := null;
      if i = 199 then
        var a := DN<C>(c);
        var b := DN<C>(n);
        Console.WriteLine(a!);
        Console.WriteLine(b = null);
      end if;
    end for;
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "q!\nTrue\n");
    assertNoLeak(r);
}

// #10429 literal repro. MEASURED pre-fix (r30-c1): printed a garbage integer (2467073), not 100.
BEZEL_TEST(generic_iface_bound_receiver_10079, issue_10429_literal_repro_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class CI: IGet<int?>
  public method Get(x: int?): int?
    return 100;
  end Get;
end CI;
public class Prog
  static method GI<E>(e: E, x: int?): int? where E: IGet<int?>
    return e.Get(x);
  end GI;
  public static method Main()
    var a := GI<CI>(new CI(), null);
    Console.WriteLine(a!);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "100\n");
    assertNoLeak(r);
}

// A GENERIC interface member `Pick<U>` called with the caller's own `T` (`e.Pick<T>(...)`, `where E: IMap<string>`): the member's `U` resolves in the CALLER's scope (`T := string` here is the caller's), not the interface environment's `T`. MEASURED pre-fix (r30-c1): IR verification failed: "Call parameter type does not match function signature! i32 0".
BEZEL_TEST(generic_iface_bound_receiver_10079, t_spelled_caller_generic_member_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public interface IMap<T>
  method Pick<U>(x: T, u: U): U;
  method Get(x: T): T;
end IMap;
public class C: IMap<string>
  public method Pick<U>(x: string, u: U): U
    return u;
  end Pick;
  public method Get(x: string): string
    return x + "!";
  end Get;
end C;
public class Prog
  static method P<E, T>(e: E, a: T, x: string): T where E: IMap<string>
    return e.Pick<T>(e.Get(x), a);
  end P;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var c := new C();
      var b := P<C, string>(c, "w", "q");
      r := b;
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "w\n");
    assertNoLeak(r);
}

// The `?.` twin (`e?.Pick<T>(...)`, caller `T := int`). MEASURED pre-fix (r30-c1): IR verification failed: "Call parameter type does not match function signature! %nv.val = extractvalue { i8, i32 }". A fix that resolved `Pick<T>` under the interface environment (`T := string`) fails IR verification ("ret i32" in a `ptr` function).
BEZEL_TEST(generic_iface_bound_receiver_10079, t_spelled_caller_generic_member_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public interface IMap<T>
  method Pick<U>(x: T, u: U): U;
  method Get(x: T): T;
end IMap;
public class C: IMap<string>
  public method Pick<U>(x: string, u: U): U
    return u;
  end Pick;
  public method Get(x: string): string
    return x + "!";
  end Get;
end C;
public class Prog
  static method D<E, T>(e: E?, a: T, x: string): T? where E: IMap<string>
    return e?.Pick<T>(e?.Get(x)!, a);
  end D;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var c := new C();
      var a := D<C, int>(c, 7, "q");
      r := $"{a!}";
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "7\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret ptr %11 i32".
BEZEL_TEST(generic_iface_bound_receiver_10079, int_t_spelled_receiver_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<int>
  public method Get(x: int): int
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: int?): string
    if v = null then return "null"; end if;
    return $"{v!}";
  end S;
  static method BT<T>(e: T, x: int): int where T: IGet<int>
    return e.Get(x);
  end BT;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: int := 5;
      
      var e := new Impl();
      r := S(BT<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "5\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret ptr %15 { i8, i32 }".
BEZEL_TEST(generic_iface_bound_receiver_10079, int_t_spelled_receiver_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<int>
  public method Get(x: int): int
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: int?): string
    if v = null then return "null"; end if;
    return $"{v!}";
  end S;
  static method BCT<T>(e: T?, x: int): int? where T: IGet<int>
    return e?.Get(x);
  end BCT;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: int := 5;
      
      var e: Impl? := new Impl();
      r := S(BCT<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "5\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret ptr %11 { i8, i32 }".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_int_t_spelled_receiver_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<int?>
  public method Get(x: int?): int?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: int?): string
    if v = null then return "null"; end if;
    return $"{v!}";
  end S;
  static method BT<T>(e: T, x: int?): int? where T: IGet<int?>
    return e.Get(x);
  end BT;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: int? := 5;
      var nl: int? := null;
      var e := new Impl();
      r := S(BT<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "5\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret ptr %15 { i8, i32 }".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_int_t_spelled_receiver_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<int?>
  public method Get(x: int?): int?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: int?): string
    if v = null then return "null"; end if;
    return $"{v!}";
  end S;
  static method BCT<T>(e: T?, x: int?): int? where T: IGet<int?>
    return e?.Get(x);
  end BCT;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: int? := 5;
      var nl: int? := null;
      var e: Impl? := new Impl();
      r := S(BCT<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "5\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): printed "0".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_int_concrete_bound_dot_null_argument_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<int?>
  public method Get(x: int?): int?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: int?): string
    if v = null then return "null"; end if;
    return $"{v!}";
  end S;
  static method BR<E>(e: E, x: int?): int? where E: IGet<int?>
    return e.Get(x);
  end BR;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: int? := 5;
      var nl: int? := null;
      var e := new Impl();
      r := S(BR<Impl>(e, nl));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "null\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_a_spelled_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BA<E, A>(e: E, x: A): A where E: IGet<A>
    return e.Get(x);
  end BA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e := new Impl();
      r := S(BA<Impl, string>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_a_spelled_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BCA<E, A>(e: E?, x: A): A? where E: IGet<A>
    return e?.Get(x);
  end BCA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e: Impl? := new Impl();
      r := S(BCA<Impl, string>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_a_spelled_null_conditional_null_receiver_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BCA<E, A>(e: E?, x: A): A? where E: IGet<A>
    return e?.Get(x);
  end BCA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e: Impl? := new Impl(); var n: Impl? := null;
      r := S(BCA<Impl, string>(n, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "null\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Call parameter type does not match function signature! i32 0 ptr %6 = call ptr @'bz$M.Prog$S'(i32 0)".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_concrete_bound_dot_as_argument_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BP<E>(e: E, x: string): string where E: IGet<string>
    return S(e.Get(x));
  end BP;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e := new Impl();
      r := BP<Impl>(e, x);
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_concrete_bound_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BC<E>(e: E?, x: string): string? where E: IGet<string>
    return e?.Get(x);
  end BC;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e: Impl? := new Impl();
      r := S(BC<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_concrete_bound_null_conditional_null_receiver_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BC<E>(e: E?, x: string): string? where E: IGet<string>
    return e?.Get(x);
  end BC;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e: Impl? := new Impl(); var n: Impl? := null;
      r := S(BC<Impl>(n, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "null\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_generic_class_receiver_a_spelled_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BA<E, A>(e: E, x: A): A where E: IGet<A>
    return e.Get(x);
  end BA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e := new GImpl<string>();
      r := S(BA<GImpl<string>, string>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_generic_class_receiver_concrete_bound_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BC<E>(e: E?, x: string): string? where E: IGet<string>
    return e?.Get(x);
  end BC;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e: GImpl<string>? := new GImpl<string>();
      r := S(BC<GImpl<string>>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_derived_interface_receiver_concrete_bound_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IDer<U>: IGet<U>
end IDer;
public class DImpl: IDer<string>
  public method Get(x: string): string
    return x;
  end Get;
end DImpl;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BR<E>(e: E, x: string): string where E: IDer<string>
    return e.Get(x);
  end BR;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e := new DImpl();
      r := S(BR<DImpl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, string_derived_interface_receiver_concrete_bound_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public interface IDer<U>: IGet<U>
end IDer;
public class DImpl: IDer<string>
  public method Get(x: string): string
    return x;
  end Get;
end DImpl;
public class Impl: IGet<string>
  public method Get(x: string): string
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BC<E>(e: E?, x: string): string? where E: IDer<string>
    return e?.Get(x);
  end BC;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string := "s";
      
      var e: DImpl? := new DImpl();
      r := S(BC<DImpl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_string_a_spelled_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string?>
  public method Get(x: string?): string?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BA<E, A>(e: E, x: A): A where E: IGet<A>
    return e.Get(x);
  end BA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string? := "s";
      var nl: string? := null;
      var e := new Impl();
      r := S(BA<Impl, string?>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_string_a_spelled_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string?>
  public method Get(x: string?): string?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BCA<E, A>(e: E?, x: A): A? where E: IGet<A>
    return e?.Get(x);
  end BCA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string? := "s";
      var nl: string? := null;
      var e: Impl? := new Impl();
      r := S(BCA<Impl, string?>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "s\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_string_concrete_bound_dot_null_argument_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<string?>
  public method Get(x: string?): string?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: string?): string
    if v = null then return "null"; end if;
    return v!;
  end S;
  static method BR<E>(e: E, x: string?): string? where E: IGet<string?>
    return e.Get(x);
  end BR;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: string? := "s";
      var nl: string? := null;
      var e := new Impl();
      r := S(BR<Impl>(e, nl));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "null\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, class_a_spelled_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Item>
  public method Get(x: Item): Item
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Item?): string
    if v = null then return "null"; end if;
    return $"{v!.n}";
  end S;
  static method BA<E, A>(e: E, x: A): A where E: IGet<A>
    return e.Get(x);
  end BA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Item := new Item(3);
      
      var e := new Impl();
      r := S(BA<Impl, Item>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, class_a_spelled_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Item>
  public method Get(x: Item): Item
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Item?): string
    if v = null then return "null"; end if;
    return $"{v!.n}";
  end S;
  static method BCA<E, A>(e: E?, x: A): A? where E: IGet<A>
    return e?.Get(x);
  end BCA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Item := new Item(3);
      
      var e: Impl? := new Impl();
      r := S(BCA<Impl, Item>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): rejected: "28:15: internal: codegen cannot read member 'n' on receiver of type 'Item': permissive acceptance (s".
BEZEL_TEST(generic_iface_bound_receiver_10079, class_concrete_bound_dot_as_argument_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Item>
  public method Get(x: Item): Item
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Item?): string
    if v = null then return "null"; end if;
    return $"{v!.n}";
  end S;
  static method BP<E>(e: E, x: Item): string where E: IGet<Item>
    return S(e.Get(x));
  end BP;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Item := new Item(3);
      
      var e := new Impl();
      r := BP<Impl>(e, x);
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
// The result is read where the call is: `Get` returns a borrow, which an
// `owned Item?` result of the generic method may not carry (§36.4, #11202).
BEZEL_TEST(generic_iface_bound_receiver_10079, class_concrete_bound_null_conditional_null_receiver_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Item>
  public method Get(x: Item): Item
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Item?): string
    if v = null then return "null"; end if;
    return $"{v!.n}";
  end S;
  static method BC<E>(e: E?, x: Item): string where E: IGet<Item>
    return S(e?.Get(x));
  end BC;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Item := new Item(3);
      
      var e: Impl? := new Impl(); var n: Impl? := null;
      r := BC<Impl>(n, x);
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "null\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_class_a_spelled_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Item?>
  public method Get(x: Item?): Item?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Item?): string
    if v = null then return "null"; end if;
    return $"{v!.n}";
  end S;
  static method BA<E, A>(e: E, x: A): A where E: IGet<A>
    return e.Get(x);
  end BA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Item? := new Item(3);
      var nl: Item? := null;
      var e := new Impl();
      r := S(BA<Impl, Item?>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret { i8, i32 } %15 ptr".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_class_a_spelled_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Item?>
  public method Get(x: Item?): Item?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Item?): string
    if v = null then return "null"; end if;
    return $"{v!.n}";
  end S;
  static method BCA<E, A>(e: E?, x: A): A? where E: IGet<A>
    return e?.Get(x);
  end BCA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Item? := new Item(3);
      var nl: Item? := null;
      var e: Impl? := new Impl();
      r := S(BCA<Impl, Item?>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 ptr".
// The result is read where the call is: `Get` returns a borrow, which an
// `owned Item?` result of the generic method may not carry (§36.4, #11202).
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_class_concrete_bound_dot_null_argument_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Item?>
  public method Get(x: Item?): Item?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Item?): string
    if v = null then return "null"; end if;
    return $"{v!.n}";
  end S;
  static method BR<E>(e: E, x: Item?): string where E: IGet<Item?>
    return S(e.Get(x));
  end BR;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Item? := new Item(3);
      var nl: Item? := null;
      var e := new Impl();
      r := BR<Impl>(e, nl);
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "null\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 %record.Pt = type { i32".
BEZEL_TEST(generic_iface_bound_receiver_10079, record_a_spelled_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt>
  public method Get(x: Pt): Pt
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BA<E, A>(e: E, x: A): A where E: IGet<A>
    return e.Get(x);
  end BA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt := new Pt(1, 2);
      
      var e := new Impl();
      r := S(BA<Impl, Pt>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Invalid InsertValueInst operands! %17 = insertvalue { i8, %record.Pt } %16, i32 %lift.payload, 1".
BEZEL_TEST(generic_iface_bound_receiver_10079, record_a_spelled_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt>
  public method Get(x: Pt): Pt
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BCA<E, A>(e: E?, x: A): A? where E: IGet<A>
    return e?.Get(x);
  end BCA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt := new Pt(1, 2);
      
      var e: Impl? := new Impl();
      r := S(BCA<Impl, Pt>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret ptr %11 %record.Pt = type { i32".
BEZEL_TEST(generic_iface_bound_receiver_10079, record_t_spelled_receiver_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt>
  public method Get(x: Pt): Pt
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BT<T>(e: T, x: Pt): Pt where T: IGet<Pt>
    return e.Get(x);
  end BT;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt := new Pt(1, 2);
      
      var e := new Impl();
      r := S(BT<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret ptr %15 { i8, %record.Pt }".
BEZEL_TEST(generic_iface_bound_receiver_10079, record_t_spelled_receiver_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt>
  public method Get(x: Pt): Pt
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BCT<T>(e: T?, x: Pt): Pt? where T: IGet<Pt>
    return e?.Get(x);
  end BCT;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt := new Pt(1, 2);
      
      var e: Impl? := new Impl();
      r := S(BCT<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): the compiler crashed (SIGSEGV).
BEZEL_TEST(generic_iface_bound_receiver_10079, record_generic_record_receiver_concrete_bound_dot_as_argument_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt>
  public method Get(x: Pt): Pt
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BP<E>(e: E, x: Pt): string where E: IGet<Pt>
    return S(e.Get(x));
  end BP;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt := new Pt(1, 2);
      
      var e := new RImpl<Pt>(x);
      r := BP<RImpl<Pt>>(e, x);
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 { i8, %record.Pt }".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_record_a_spelled_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt?>
  public method Get(x: Pt?): Pt?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BA<E, A>(e: E, x: A): A where E: IGet<A>
    return e.Get(x);
  end BA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt? := new Pt(1, 2);
      var nl: Pt? := null;
      var e := new Impl();
      r := S(BA<Impl, Pt?>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Invalid InsertValueInst operands! %17 = insertvalue { i8, %record.Pt } %16, i32 %lift.payload, 1".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_record_a_spelled_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt?>
  public method Get(x: Pt?): Pt?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BCA<E, A>(e: E?, x: A): A? where E: IGet<A>
    return e?.Get(x);
  end BCA;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt? := new Pt(1, 2);
      var nl: Pt? := null;
      var e: Impl? := new Impl();
      r := S(BCA<Impl, Pt?>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret ptr %11 { i8, %record.Pt }".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_record_t_spelled_receiver_dot_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt?>
  public method Get(x: Pt?): Pt?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BT<T>(e: T, x: Pt?): Pt? where T: IGet<Pt?>
    return e.Get(x);
  end BT;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt? := new Pt(1, 2);
      var nl: Pt? := null;
      var e := new Impl();
      r := S(BT<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret ptr %15 { i8, %record.Pt }".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_record_t_spelled_receiver_null_conditional_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt?>
  public method Get(x: Pt?): Pt?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BCT<T>(e: T?, x: Pt?): Pt? where T: IGet<Pt?>
    return e?.Get(x);
  end BCT;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt? := new Pt(1, 2);
      var nl: Pt? := null;
      var e: Impl? := new Impl();
      r := S(BCT<Impl>(e, x));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "1,2\n");
    assertNoLeak(r);
}

// MEASURED pre-fix (r30-c1): IR verification failed: "Function return type does not match operand type of return inst! ret i32 %11 { i8, %record.Pt }".
BEZEL_TEST(generic_iface_bound_receiver_10079, nullable_record_concrete_bound_dot_null_argument_spec_14_2) {
    JitResult r = runAot(R"BZL(module M;
public record Pt(X: int, Y: int);
public class Item
  public n: int;
  public constructor(k: int) n := k; end constructor;
end Item;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class Impl: IGet<Pt?>
  public method Get(x: Pt?): Pt?
    return x;
  end Get;
end Impl;
public class GImpl<T>: IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end GImpl;
public record RImpl<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end RImpl;
public class Prog
  static method S(v: Pt?): string
    if v = null then return "null"; end if;
    return $"{v!.X},{v!.Y}";
  end S;
  static method BR<E>(e: E, x: Pt?): Pt? where E: IGet<Pt?>
    return e.Get(x);
  end BR;
  public static method Main()
    var r: string := "";
    for var i in 0..<200 do
      var x: Pt? := new Pt(1, 2);
      var nl: Pt? := null;
      var e := new Impl();
      r := S(BR<Impl>(e, nl));
    end for;
    Console.WriteLine(r);
  end Main;
end Prog;
)BZL");
    didNotCrash(r, 0, "null\n");
    assertNoLeak(r);
}
