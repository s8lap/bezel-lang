// Issue #11202 — `return k.Get();` from a method declared `owned I` was accepted
// although `Get(): I` lends the value: the caller and `k` both freed it. The
// same return took a cast (#10954) and a `?.` read (#8504), and so did a store
// of either form into an `owned` field under an `if`.
//
// §36.4 / §36.5 row 4: a call whose declared return is a plain class type is a
// borrow, `x as T` is "Borrowed", and a field read is "Borrowed (source: `obj`)".
// §38.2: an `owned` return hands the value over.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

// The body of `Rt`, or of a lambda at the type `() -> owned I?`.
std::string method(const std::string& body) {
    return R"(module M;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class J: I
end J;
public record R(V: Object);
public class K
  public owned F: J := new J();
  public method Get(): J => this.F;
end K;
public class Program
  static method Rt(k: K, q: K?, s: J, c: bool): owned I? )" + body + R"(
  public static method Main(): int
    using var k := new K();
    using var s := new J();
    using var x := Program.Rt(k, k, s, true);
    return 0;
  end Main;
end Program;
)";
}

std::string lambda(const std::string& value) {
    return R"(module M;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class J: I
end J;
public record R(V: Object);
public class K
  public owned F: J := new J();
  public method Get(): J => this.F;
end K;
public class Program
  public static method Main(): int
    using var k := new K();
    using var s := new J();
    var q: K? := new K();
    var c := k.F.N = 7;
    var f: () -> owned I? := lambda() => )" + value + R"(;
    using var x := f();
    return 0;
  end Main;
end Program;
)";
}

std::string store(const std::string& value) {
    return R"(module M;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class J: I
end J;
public record R(V: Object);
public class K
  public owned F: J := new J();
  public method Get(): J => this.F;
end K;
public class S
  public owned H: I? := null;
  public method Keep(k: K, r: R, c: bool)
    H := )" + value + R"(;
  end Keep;
end S;
public class Program
  public static method Main(): int
    using var k := new K();
    using var t := new J();
    using var s := new S();
    s.Keep(k, new R(t), true);
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(owned_return_proven_borrow_11202,
           proven_borrow_is_refused_at_an_owned_return_spec_36_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"call", method("return k.Get(); end Rt;")},
             {"call, `=>` body", method("=> k.Get();")},
             {"`?.` call", method("return q?.Get(); end Rt;")},
             {"`?.` read", method("return q?.F; end Rt;")},
             {"cast", method("return s as I; end Rt;")},
             {"cast, `=>` body", method("=> s as I;")},
             {"cast in an arm",
              method("return (if c then (k.F as I) else (s as I)); end Rt;")},
             {"lambda, call", lambda("k.Get()")},
             {"lambda, `?.` read", lambda("q?.F")},
             {"lambda, cast", lambda("s as I")},
             {"lambda, `if` over calls",
              lambda("(if c then k.Get() else k.Get())")}},
            "a borrow cannot be returned as an `owned` value"),
        std::string());
}

BEZEL_TEST(owned_return_proven_borrow_11202,
           proven_borrow_is_refused_at_an_owned_field_spec_37_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"cast of an `Object` component", store("(r.V as I)")},
             {"cast in an arm",
              store("(if c then (k.F as I) else (r.V as I))")},
             {"`case` with a borrow as an arm",
              store("(case c of true => k.F, _ => null)")}},
            "a borrow cannot be stored into an `owned` field"),
        std::string());
}

// §29.1 declares `TakeCurrent(): owned T`, so the local owns the collection and
// may give it to the caller. The compiler took it for a borrow.
BEZEL_TEST(owned_return_proven_borrow_11202,
           a_collection_taken_from_an_owning_iterator_is_owned_spec_29_1) {
    std::string wrong;
    for (const std::string type :
         {"Array<int>", "Set<int>", "Dictionary<int, int>", "Stack<int>"}) {
        const auto r = runAotChecked(R"(module M;
class C
  static method Gen(): IOwningEnumerable<)" + type + R"(>
    yield return new )" + type + R"(();
  end Gen;
  static method Take(): owned )" + type + R"(
    using var s := C.Gen();
    using var e := s.GetOwningEnumerator();
    e.MoveNext();
    var taken := e.TakeCurrent();
    return taken;
  end Take;
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do using var a := C.Take(); n := n + a.Count; end;
    Console.WriteLine(n);
    return 0;
  end Main;
end C;
)");
        if (!r.ran || r.exitCode != 0 || r.stdoutText != "0\n")
            wrong += type + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}
