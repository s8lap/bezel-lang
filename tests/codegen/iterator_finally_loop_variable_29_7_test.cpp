// Codegen: a `finally` of an abandoned iterator that reads the variable of a
// `for` around it (§29.7, v0.387).
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

void expectOutput(const std::string& source, const std::string& expected) {
    auto r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

BEZEL_TEST(IteratorFinallySpec_29_7, reads_the_loop_variable) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Seg
  public A: int;
  public constructor(a: int) A := a; end constructor;
end Seg;
public record Pt(X: long, Y: long, Z: long);
public class Chain
  public owned C: OwningArray<Seg> := new OwningArray<Seg>();
  public method Fill() C.Add(new Seg(1)); C.Add(new Seg(2)); end Fill;
  public method Points(): IEnumerable<int>
    for var s in C do
      try
        yield return 1; yield return 2;
      finally
        Console.WriteLine(s.A);
      end try;
    end for;
  end Points;
end Chain;
public class Program
  public static method Main(): int
    for var k in 1..2 do
    using var c := new Chain(); c.Fill();
    var t := 0; for var p in c.Points() do t := t + p; if t = 1 then break; end if; end for;
    if k = 2 then Console.WriteLine(t); end if;
    end for;
    return 0;
  end Main;
end Program;
)BZ",
                 "1\n1\n1\n");
}

BEZEL_TEST(IteratorFinallySpec_29_7, reads_a_string_loop_variable) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Seg
  public A: int;
  public constructor(a: int) A := a; end constructor;
end Seg;
public record Pt(X: long, Y: long, Z: long);
public class Chain
  public owned C: Array<string> := new Array<string>();
  public method Fill() C.Add("a1"); C.Add("b2"); C.Add("c3"); end Fill;
  public method Points(): IEnumerable<int>
    for var s in C do
      try
        yield return 1; yield return 2;
      finally
        Console.WriteLine(s);
      end try;
    end for;
  end Points;
end Chain;
public class Program
  public static method Main(): int
    for var k in 1..2 do
    using var c := new Chain(); c.Fill();
    var t := 0; for var p in c.Points() do t := t + p; if t = 1 then break; end if; end for;
    if k = 2 then Console.WriteLine(t); end if;
    end for;
    return 0;
  end Main;
end Program;
)BZ",
                 "a1\na1\n1\n");
}

BEZEL_TEST(IteratorFinallySpec_29_7, reads_a_record_loop_variable) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Seg
  public A: int;
  public constructor(a: int) A := a; end constructor;
end Seg;
public record Pt(X: long, Y: long, Z: long);
public class Chain
  public owned C: Array<Pt> := new Array<Pt>();
  public method Fill() C.Add(new Pt(1, 2, 3)); C.Add(new Pt(4, 5, 6)); end Fill;
  public method Points(): IEnumerable<int>
    for var s in C do
      try
        yield return 1; yield return 2;
      finally
        Console.WriteLine(s.Z);
      end try;
    end for;
  end Points;
end Chain;
public class Program
  public static method Main(): int
    for var k in 1..2 do
    using var c := new Chain(); c.Fill();
    var t := 0; for var p in c.Points() do t := t + p; if t = 1 then break; end if; end for;
    if k = 2 then Console.WriteLine(t); end if;
    end for;
    return 0;
  end Main;
end Program;
)BZ",
                 "3\n3\n1\n");
}

BEZEL_TEST(IteratorFinallySpec_29_7, reads_the_loop_variable_of_a_query) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Seg
  public A: int;
  public constructor(a: int) A := a; end constructor;
end Seg;
public record Pt(X: long, Y: long, Z: long);
public class Chain
  public owned C: Array<string> := new Array<string>();
  public method Fill() C.Add("a1"); C.Add("b2"); C.Add("c3"); end Fill;
  public method Points(): IEnumerable<int>
    for var s in C.Where(lambda(q) => true) do
      try
        yield return 1; yield return 2;
      finally
        Console.WriteLine(s);
      end try;
    end for;
  end Points;
end Chain;
public class Program
  public static method Main(): int
    for var k in 1..2 do
    using var c := new Chain(); c.Fill();
    var t := 0; for var p in c.Points() do t := t + p; if t = 4 then break; end if; end for;
    if k = 2 then Console.WriteLine(t); end if;
    end for;
    return 0;
  end Main;
end Program;
)BZ",
                 "a1\nb2\na1\nb2\n4\n");
}

BEZEL_TEST(IteratorFinallySpec_29_7, reads_the_loop_variable_of_an_iterator) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Seg
  public A: int; public B: int;
  public constructor(a: int, b: int) A := a; B := b; end constructor;
end Seg;
public class Chain
  public owned Head: Seg := new Seg(1, 9);
  public method Segs(): IEnumerable<Seg>
    yield return Head;
  end Segs;
  public method Points(): IEnumerable<int>
    for var s in Segs() do
      try
        for var i in s.A..s.B do yield return i; end for;
      finally
        Console.WriteLine(s.A);
      end try;
    end for;
  end Points;
end Chain;
public class Program
  public static method Main(): int
    using var c := new Chain();
    var t := 0; for var p in c.Points() do t := t + p; if p = 3 then break; end if; end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ",
                 "1\n6\n");
}

BEZEL_TEST(IteratorFinallySpec_29_7, reads_an_inline_array_loop_variable) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  private static log: int := 0;
  static method It(a: Array<int>): IEnumerable<int>
    var ar: [3]int := [1, 2, 3]; for var x in ar do try yield return x; finally log := log + x; end try; end for;
  end It;
  static method Work(k: int)
    using var a := new Array<int>(); a.Add(1); a.Add(2); a.Add(3);
    var n := k mod 5;
    for var x in It(a) do
      if n = 0 then break; end if;
      n := n - 1;
    end for;
  end Work;
  public static method Main(): int
    for var k in 0..<100 do Program.Work(k); end;
    Console.WriteLine(log);
    return 0;
  end Main;
end Program;
)BZ",
                 "440\n");
}

BEZEL_TEST(IteratorFinallySpec_29_7, reads_an_inline_array_string_loop_variable) {
    // The strings of an inline array that an iterator holds leak, with or without a
    // loop, so this row reads the output only.
    auto r = bezel::test::runAot(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  private static log: int := 0;
  static method It(a: Array<int>): IEnumerable<int>
    var ar: [3]string := ["a" + "b", "cd" + "e", "f" + "ghi"]; for var x in ar do try yield return 1; finally log := log + x.Length; end try; end for;
  end It;
  static method Work(k: int)
    using var a := new Array<int>(); a.Add(1); a.Add(2); a.Add(3);
    var n := k mod 5;
    for var x in It(a) do
      if n = 0 then break; end if;
      n := n - 1;
    end for;
  end Work;
  public static method Main(): int
    for var k in 0..<100 do Program.Work(k); end;
    Console.WriteLine(log);
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "680\n");
}

BEZEL_TEST(IteratorFinallySpec_29_7, reads_a_captured_loop_variable) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  private static log: int := 0;
  static method It(a: Array<int>): IEnumerable<int>
    for var x in a do try var f := lambda(): int => x + 1; yield return f(); finally log := log + x; end try; end for;
  end It;
  static method Work(k: int)
    using var a := new Array<int>(); a.Add(1); a.Add(2); a.Add(3);
    var n := k mod 5;
    for var x in It(a) do
      if n = 0 then break; end if;
      n := n - 1;
    end for;
  end Work;
  public static method Main(): int
    for var k in 0..<100 do Program.Work(k); end;
    Console.WriteLine(log);
    return 0;
  end Main;
end Program;
)BZ",
                 "440\n");
}

BEZEL_TEST(IteratorFinallySpec_29_7, reads_a_captured_string_loop_variable) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  private static log: int := 0;
  static method It(a: Array<int>): IEnumerable<int>
    using var w := new Array<string>(); w.Add("a" + "b"); w.Add("cd" + "e"); w.Add("f" + "ghi"); for var s in w do try var f := lambda(): int => s.Length; yield return f(); finally log := log + s.Length; end try; end for;
  end It;
  static method Work(k: int)
    using var a := new Array<int>(); a.Add(1); a.Add(2); a.Add(3);
    var n := k mod 5;
    for var x in It(a) do
      if n = 0 then break; end if;
      n := n - 1;
    end for;
  end Work;
  public static method Main(): int
    for var k in 0..<100 do Program.Work(k); end;
    Console.WriteLine(log);
    return 0;
  end Main;
end Program;
)BZ",
                 "680\n");
}
