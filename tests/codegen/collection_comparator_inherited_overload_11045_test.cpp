// Codegen — #11045 / §11.1 *Generic interfaces*, §14.2 *Interface
// conformance* rules 1 and 3, §22.6 (v0.368); stdlib §4.4, §4.18.
//
// THE DEFECT. A collection orders a class element by its witness of
// `IComparable<element>`. Where the `CompareTo` overloads (§22.6) are declared
// by a BASE class, `Array.Min` / `Max` looked for the overload that takes the
// element among the element class's own members only, and then took the first
// member named `CompareTo`. With `B: IComparable<X>, IComparable<D>`, `D: B`
// that is `CompareTo(other: X)`, called with a D. The comparator of an
// INTERFACE element that extends `IComparable` at two types read the shared
// table, which holds the first instantiation's member; a generic element
// interface (`J<T>`) did so at every instantiation.
//
// The issue's own repro (a `SortedSet`) and `Array.Sort` were set right by
// #10906's fix; these rows pin what was left.
//
// ORACLE. `runAot`; 200 iterations, exact stdout, exit code 0, no sanitizer
// report and no leak. Every row is red without the fix; the measured result
// is in the comment of each row.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void ranClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// `Array<D>` ordered by the `CompareTo(other: D)` that the base class
// declares after `CompareTo(other: X)`. MEASURED without the fix:
// heap-buffer-overflow (`Min` called `CompareTo(other: X)` on a D).
BEZEL_TEST(collection_comparator_inherited_overload_11045, array_min_max_base_class_overloads_spec_14_2_rule_1) {
    JitResult r = runAot(R"BZL(module M11045;
import System;
import System.Collections;
class X
  public Pad: long := 0;
  public Pad2: long := 0;
  public P8: int := 7;
end X;
class B: IComparable<X>, IComparable<D>
  public N: int := 0;
  public constructor(n: int) this.N := n; end constructor;
  public method CompareTo(other: X): int => other.P8 * 0 + 100;
  public method CompareTo(other: D): int => this.N - other.N;
end B;
class D: B
  public constructor(n: int) base(n); end constructor;
end D;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      using var a := new D(3);
      using var b := new D(1);
      using var c := new D(2);
      var s: Array<D> := [a, b, c];
      var mn := s.Min();
      var mx := s.Max();
      var t := s.Sorted();
      s.Sort();
      if i = 199 then
        if mn is not null then Console.Write(mn.N); end;
        if mx is not null then Console.Write(mx.N); end;
        for var e in t do Console.Write(e.N); end for;
        for var e in s do Console.Write(e.N); end for;
        Console.WriteLine("");
      end if;
    end for;
    return 0;
  end Main;
end Program;
)BZL");
    ranClean(r, "13123123\n");
}

// The same with `CompareTo(other: int)` first. MEASURED without the fix: the
// compiler aborts, "IR verification failed" (the element pointer passed as an
// `i32`).
BEZEL_TEST(collection_comparator_inherited_overload_11045, array_min_max_base_class_int_overload_first_spec_22_6) {
    JitResult r = runAot(R"BZL(module M11045;
import System;
import System.Collections;
class B: IComparable<int>, IComparable<D>
  public N: int := 0;
  public constructor(n: int) this.N := n; end constructor;
  public method CompareTo(other: int): int => 100;
  public method CompareTo(other: D): int => this.N - other.N;
end B;
class D: B
  public constructor(n: int) base(n); end constructor;
end D;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      using var a := new D(3);
      using var b := new D(1);
      using var c := new D(2);
      var s: Array<D> := [a, b, c];
      var mn := s.Min();
      var mx := s.Max();
      var t := s.Sorted();
      s.Sort();
      if i = 199 then
        if mn is not null then Console.Write(mn.N); end;
        if mx is not null then Console.Write(mx.N); end;
        for var e in t do Console.Write(e.N); end for;
        for var e in s do Console.Write(e.N); end for;
        Console.WriteLine("");
      end if;
    end for;
    return 0;
  end Main;
end Program;
)BZL");
    ranClean(r, "13123123\n");
}

// The overloads declared by a GENERIC base at its own parameter.
// MEASURED without the fix: heap-buffer-overflow.
BEZEL_TEST(collection_comparator_inherited_overload_11045, array_min_max_generic_base_overloads_spec_11_1) {
    JitResult r = runAot(R"BZL(module M11045;
import System;
import System.Collections;
class X
  public Pad: long := 0;
  public Pad2: long := 0;
  public P8: int := 7;
end X;
class B<S> where S: B<S>
  public N: int := 0;
  public constructor(n: int) this.N := n; end constructor;
  public method CompareTo(other: X): int => other.P8 * 0 + 100;
  public method CompareTo(other: S): int => this.N - other.N;
end B;
class D: B<D>, IComparable<X>, IComparable<D>
  public constructor(n: int) base(n); end constructor;
end D;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      using var a := new D(3);
      using var b := new D(1);
      using var c := new D(2);
      var s: Array<D> := [a, b, c];
      var mn := s.Min();
      var mx := s.Max();
      var t := s.Sorted();
      s.Sort();
      if i = 199 then
        if mn is not null then Console.Write(mn.N); end;
        if mx is not null then Console.Write(mx.N); end;
        for var e in t do Console.Write(e.N); end for;
        for var e in s do Console.Write(e.N); end for;
        Console.WriteLine("");
      end if;
    end for;
    return 0;
  end Main;
end Program;
)BZL");
    ranClean(r, "13123123\n");
}

// An interface element that extends `IComparable<J>` and `IComparable<X>`
// (§14.2 rule 3): the set is ordered by the witness of `IComparable<J>`.
// MEASURED without the fix: 213 (ordered by `CompareTo(other: X)`).
BEZEL_TEST(collection_comparator_inherited_overload_11045, sorted_set_interface_element_two_instantiations_spec_14_2_rule_3) {
    JitResult r = runAot(R"BZL(module M11045;
import System;
import System.Collections;
import System.Collections.Generic;
class X
  public Pad: long := 0;
  public Pad2: long := 0;
  public P8: int := 7;
end X;
interface J: IComparable<J>, IComparable<X>
  method N(): int;
end J;
class D: J
  private F: int;
  public constructor(n: int) this.F := n; end constructor;
  public method N(): int => this.F;
  public method CompareTo(other: X): int => other.P8 * 0 + 100;
  public method CompareTo(other: J): int => this.F - other.N();
end D;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      using var a := new D(3);
      using var b := new D(1);
      using var c := new D(2);
      using var s := new SortedSet<J>();
      s.Add(a); s.Add(b); s.Add(c);
      if i = 199 then
        for var e in s do Console.Write(e.N()); end for;
        Console.WriteLine("");
      end if;
    end for;
    return 0;
  end Main;
end Program;
)BZL");
    ranClean(r, "123\n");
}

// A GENERIC element interface (§11.1): `J<T>: IComparable<J<T>>,
// IComparable<X>`, with `J<int>` and `J<string>` ordered in ONE program. Each
// instantiation has its own comparator, which reads the witness of
// `IComparable<J<int>>` and of `IComparable<J<string>>`. `R` orders
// descending, so one comparator shared by the two would show.
// MEASURED without the fix: 213213 (both ordered by `CompareTo(other: X)`).
BEZEL_TEST(collection_comparator_inherited_overload_11045, sorted_set_generic_interface_element_two_instantiations_one_program_spec_11_1) {
    JitResult r = runAot(R"BZL(module M11045;
import System;
import System.Collections.Generic;
class X
  public Pad: long := 0;
  public Pad2: long := 0;
  public P8: int := 7;
end X;
interface J<T>: IComparable<J<T>>, IComparable<X>
  method Key(): int;
end J;
class C<T>: J<T>
  public K: int;
  public constructor(k: int) K := k; end constructor;
  public method Key(): int => K;
  public method CompareTo(other: X): int => other.P8 * 0 + 100;
  public method CompareTo(other: J<T>): int => K - other.Key();
end C;
class R: J<string>
  public K: int;
  public constructor(k: int) K := k; end constructor;
  public method Key(): int => K;
  public method CompareTo(other: X): int => other.P8 * 0 + 100;
  public method CompareTo(other: J<string>): int => other.Key() - K;
end R;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      using var c3 := new C<int>(3);
      using var c1 := new C<int>(1);
      using var c2 := new C<int>(2);
      using var s := new SortedSet<J<int>>();
      var j3: J<int> := c3;
      var j1: J<int> := c1;
      var j2: J<int> := c2;
      s.Add(j3); s.Add(j1); s.Add(j2);
      using var r3 := new R(3);
      using var r1 := new R(1);
      using var r2 := new R(2);
      using var t := new SortedSet<J<string>>();
      var k3: J<string> := r3;
      var k1: J<string> := r1;
      var k2: J<string> := r2;
      t.Add(k3); t.Add(k1); t.Add(k2);
      if i = 199 then
        for var e in s do Console.Write(e.Key()); end for;
        for var e in t do Console.Write(e.Key()); end for;
        Console.WriteLine("");
      end if;
    end for;
    return 0;
  end Main;
end Program;
)BZL");
    ranClean(r, "123321\n");
}

// The same element interface through `Array.Min`, `Max`, `Sort`, `Sorted`
// and `Math.Min` / `Max` (stdlib §4.4): every one of them orders by
// `CompareTo(other: J<int>)`.
// MEASURED without the fix: heap-buffer-overflow (`CompareTo(other: X)` read
// a field of X from a C<int>).
BEZEL_TEST(collection_comparator_inherited_overload_11045, array_generic_interface_element_min_max_sort_spec_11_1) {
    JitResult r = runAot(R"BZL(module M11045;
import System;
import System.Collections.Generic;
class X
  public Pad: long := 0;
  public Pad2: long := 0;
  public P8: int := 7;
end X;
interface J<T>: IComparable<J<T>>, IComparable<X>
  method Key(): int;
end J;
class C<T>: J<T>
  public K: int;
  public constructor(k: int) K := k; end constructor;
  public method Key(): int => K;
  public method CompareTo(other: X): int => other.P8 * 0 + 100;
  public method CompareTo(other: J<T>): int => K - other.Key();
end C;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      using var c3 := new C<int>(3);
      using var c1 := new C<int>(1);
      using var c2 := new C<int>(2);
      var j3: J<int> := c3;
      var j1: J<int> := c1;
      var j2: J<int> := c2;
      var a: Array<J<int>> := [j3, j1, j2];
      var lo := a.Min().Key();
      var hi := a.Max().Key();
      a.Sort();
      var b: Array<J<int>> := [j3, j1, j2];
      var so := b.Sorted();
      var mn := Math.Min(j3, j1).Key();
      var mx := Math.Max(j3, j1).Key();
      if i = 199 then
        Console.Write(lo); Console.Write(hi);
        for var e in a do Console.Write(e.Key()); end for;
        for var e in so do Console.Write(e.Key()); end for;
        Console.Write(mn); Console.Write(mx);
        Console.WriteLine("");
      end if;
    end for;
    return 0;
  end Main;
end Program;
)BZL");
    ranClean(r, "1312312313\n");
}

// The element interface IMPORTED from another module (§2.5: an imported type
// is typed as a local one), implemented by classes of the importer.
// MEASURED without the fix: 213213.
BEZEL_TEST(collection_comparator_inherited_overload_11045, sorted_set_imported_generic_interface_element_spec_11_1) {
    JitResult r = runAotModules(
        {{"Lib11045", R"BZL(module Lib11045;
import System;
import System.Collections.Generic;
public class X
  public Pad: long := 0;
  public Pad2: long := 0;
  public P8: int := 7;
end X;
public interface J<T>: IComparable<J<T>>, IComparable<X>
  method Key(): int;
end J;
)BZL"},
         {"M11045", R"BZL(module M11045;
import System;
import System.Collections.Generic;
import Lib11045;
class C<T>: J<T>
  public K: int;
  public constructor(k: int) K := k; end constructor;
  public method Key(): int => K;
  public method CompareTo(other: X): int => other.P8 * 0 + 100;
  public method CompareTo(other: J<T>): int => K - other.Key();
end C;
class R: J<string>
  public K: int;
  public constructor(k: int) K := k; end constructor;
  public method Key(): int => K;
  public method CompareTo(other: X): int => other.P8 * 0 + 100;
  public method CompareTo(other: J<string>): int => other.Key() - K;
end R;
public class Program
  public static method Main(): int
    for var i in 0..<200 do
      using var c3 := new C<int>(3);
      using var c1 := new C<int>(1);
      using var c2 := new C<int>(2);
      using var s := new SortedSet<J<int>>();
      var j3: J<int> := c3;
      var j1: J<int> := c1;
      var j2: J<int> := c2;
      s.Add(j3); s.Add(j1); s.Add(j2);
      using var r3 := new R(3);
      using var r1 := new R(1);
      using var r2 := new R(2);
      using var t := new SortedSet<J<string>>();
      var k3: J<string> := r3;
      var k1: J<string> := r1;
      var k2: J<string> := r2;
      t.Add(k3); t.Add(k1); t.Add(k2);
      if i = 199 then
        for var e in s do Console.Write(e.Key()); end for;
        for var e in t do Console.Write(e.Key()); end for;
        Console.WriteLine("");
      end if;
    end for;
    return 0;
  end Main;
end Program;
)BZL"}},
        "M11045");
    ranClean(r, "123321\n");
}
