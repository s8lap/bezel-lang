// fix #9810 - a stdlib section 5 operator over a user GENERIC class that
// implements `IEnumerable<T>` (`Gen<T>: IEnumerable<T>`) read at T = string
// emitted malformed IR ("ret i32" in a function returning ptr); through the
// interface receiver `IG<string>` it printed an empty line instead of `ab`.
//
// WHAT THE DOCUMENTS REQUIRE. stdlib section 5 (v0.360): the operators take
// the receiver's element type; spec section 14.1: `Gen<string>` is the
// instantiation whose `T` is `string` throughout (`GetEnumerator`, the
// enumerator's `MoveNext` / `Current`). The element type is therefore the
// receiver's SUBSTITUTED T, for a class receiver and an interface receiver
// alike.
//
// THE MECHANISM. Generics are erased to one `T -> i32` template body; the
// section 29.11 adapter `wrapUserClassAsIEnumerable` (#9491) drove that
// ERASED `GetEnumerator` / `MoveNext` / `Current` / `Dispose` for every
// instantiation. The adapter now drives the per-instantiation
// specializations the receiver names.
//
// THE ORACLE is the RUN under ASan/LSan (200x loops where a heap is
// involved), stdout pinned. The `Gen<int>` / stdlib-collection controls are
// green on the base and live in the lane's corpus-candidates directory.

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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long allocs = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long bytes = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

const char* kDecls = R"BZL(
module P9810;
import System;
import System.Collections;
public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class Gen<T>: IEnumerable<T>
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    return new GEn<T>(_v);
  end GetEnumerator;
end Gen;
)BZL";

}  // namespace

// The issue's repro, widened to the operators it names, at T = string.
// RED on the base: the program does not compile (malformed IR).
BEZEL_TEST(user_generic_enumerable_linq_9810, class_receiver_at_string_element) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Pick(s: Gen<string>): string
    return s.First();
  end Pick;
  public static method Main(): int
    using var s := new Gen<string>("ab");
    Console.WriteLine(s.First());
    Console.WriteLine(s.Last());
    Console.WriteLine(s.Count());
    Console.WriteLine(s.ElementAt(1));
    Console.WriteLine(s.ToArray().Count);
    Console.WriteLine(s.Aggregate("", lambda(a: string, x: string): string => a + x));
    Console.WriteLine(Pick(s));
    Console.WriteLine(s.FirstOrNull() ?? "none");
    Console.WriteLine(s.Min());
    Console.WriteLine(s.Max());
    return 0;
  end Main;
end Program;
)BZL"),
        0, "ab\nab\n3\nab\n3\nababab\nab\nab\nab\nab\n");
}

// The same element read through the INTERFACE receiver `IG<string>`: the base
// compiled it and printed an empty line for `First()`.
BEZEL_TEST(user_generic_enumerable_linq_9810, interface_receiver_at_string_element) {
    expectClean(runAotChecked(R"BZL(
module P9810I;
import System;
import System.Collections;
public interface IG<T>: IEnumerable<T>
end IG;
public class GEn<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class Impl: IG<string>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new GEn<string>("ab");
  end GetEnumerator;
end Impl;
public class Program
  public static method Main(): int
    using var s: IG<string> := new Impl();
    Console.WriteLine(s.First());
    Console.WriteLine(s.Count());
    var acc := 0;
    for var i in 0..<200 do
      using var t: IG<string> := new Impl();
      acc := acc + t.First().Length + t.Count();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "ab\n3\n1000\n");
}

// string, class, `int?` and `string?` elements; the result stored, returned
// and discarded; 200x under ASan with no leak and no use-after-free.
BEZEL_TEST(user_generic_enumerable_linq_9810, string_class_nullable_elements_loop_200x) {
    expectClean(runAotChecked(std::string(kDecls) + R"BZL(
public class Node
  public readonly Id: int;
  public constructor(id: int) Id := id; end constructor;
end Node;
public class Program
  public static method Ret(s: Gen<string>): string
    return s.Last();
  end Ret;
  public static method RetN(s: Gen<Node>): int
    return s.First().Id + s.Single().Id;
  end RetN;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var s := new Gen<string>("ab");
      _ := s.First();
      _ := s.Count();
      acc := acc + Ret(s).Length;
      var mx := s.Max();
      acc := acc + mx.Length + s.ElementAt(2).Length;
      acc := acc + s.Select(lambda(x) => x).Last().Length;
      acc := acc + s.Where(lambda(x) => x.Length > 1).Count();
      using var n := new Node(i);
      using var g := new Gen<Node>(n);
      acc := acc + g.First().Id + g.Last().Id + g.ElementAt(1).Id + g.Count();
      using var q := new Gen<string?>(null);
      acc := acc + (q.First() ?? "z").Length;
      using var q2 := new Gen<string?>("hey");
      acc := acc + (q2.First() ?? "z").Length + (q2.LastOrNull() ?? "z").Length;
      using var iq := new Gen<int?>(3);
      acc := acc + (iq.First() ?? 0) + (iq.Last() ?? 0);
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL"),
        0, "65100\n");
}

// fix #9844 (stdlib section 4.12, spec section 14.1, v0.360): a DIRECT
// `d.GetEnumerator()` on a user `Gen<string>` followed by `e.Current` drove a
// SPECIALIZED MoveNext/Current over the ERASED GetEnumerator's object: `True`
// then an empty line, and `e.Current.Length` SEGV. A program the compiler
// cannot yet lower (the #9838 family: erased path rejected with an internal
// IR error) must not RUN with wrong output; if it runs it must be correct.
namespace {
void expectNeverWrongOrRejected(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    if (r.ran) {
        expectClean(r, 0, out);
    } else {
        // A run that died (the SEGV) is not a rejection.
        BEZEL_EXPECT_TRUE(diagnosticText(r).find("AddressSanitizer") ==
                          std::string::npos);
        BEZEL_EXPECT_TRUE(diagnosticText(r).find("SEGV") == std::string::npos);
    }
}
}  // namespace

BEZEL_TEST(user_generic_enumerable_linq_9810, direct_get_enumerator_current_9844) {
    expectNeverWrongOrRejected(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var d := new Gen<string>("ab");
    using var e := d.GetEnumerator();
    Console.WriteLine(e.MoveNext());
    Console.WriteLine(e.Current);
    return 0;
  end Main;
end Program;
)BZL"),
        "True\nab\n");
}

BEZEL_TEST(user_generic_enumerable_linq_9810, direct_get_enumerator_current_length_9844) {
    expectNeverWrongOrRejected(runAotChecked(std::string(kDecls) + R"BZL(
public class Program
  public static method Main(): int
    using var d := new Gen<string>("ab");
    using var e := d.GetEnumerator();
    Console.WriteLine(e.MoveNext());
    Console.WriteLine(e.Current.Length);
    return 0;
  end Main;
end Program;
)BZL"),
        "True\n2\n");
}
