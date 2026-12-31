// Codegen: every way out of a `for` over a lazy query (§29.2, §29.11, v0.387;
// #9477). The loop disposes the query's enumerator, also where the loop stands in
// an iterator that is abandoned or in an async method.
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

BEZEL_TEST(LazyQueryLoopSpec_29_11, return_from_the_body) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  static method Boom(i: int): int
    if i = 2 then throw new InvalidOperationException("x"); end if;
    return i;
  end Boom;
  static method Go(xs: Array<int>, k: int): int
    var t := 0;
    
    for var x in xs.Where(lambda(x) => x > 0) do t := t + x; if t > 1 then return t; end if; end for;
    return t;
  end Go;

  public static method Main(): int
    var xs := new Array<int>(); xs.Add(1); xs.Add(2); xs.Add(3);
    var t := 0;
    for var i in 1..60 do
      try
        t := t + Go(xs, i);
      catch
        InvalidOperationException => do t := t + 1000; end
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ",
                 "180\n");
}

BEZEL_TEST(LazyQueryLoopSpec_29_11, exception_from_the_body) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  static method Boom(i: int): int
    if i = 2 then throw new InvalidOperationException("x"); end if;
    return i;
  end Boom;
  static method Go(xs: Array<int>, k: int): int
    var t := 0;
    var g := xs.Where(lambda(x) => x > 0);
    for var x in g do t := t + Boom(x + 1); end for;
    return t;
  end Go;

  public static method Main(): int
    var xs := new Array<int>(); xs.Add(1); xs.Add(2); xs.Add(3);
    var t := 0;
    for var i in 1..60 do
      try
        t := t + Go(xs, i);
      catch
        InvalidOperationException => do t := t + 1000; end
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ",
                 "60000\n");
}

BEZEL_TEST(LazyQueryLoopSpec_29_11, exception_from_the_query) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  static method Boom(i: int): int
    if i = 2 then throw new InvalidOperationException("x"); end if;
    return i;
  end Boom;
  static method Go(xs: Array<int>, k: int): int
    var t := 0;
    
    for var x in xs.Select(lambda(x) => $"{Boom(x)}") do t := t + x.Length; end for;
    return t;
  end Go;

  public static method Main(): int
    var xs := new Array<int>(); xs.Add(1); xs.Add(2); xs.Add(3);
    var t := 0;
    for var i in 1..60 do
      try
        t := t + Go(xs, i);
      catch
        InvalidOperationException => do t := t + 1000; end
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ",
                 "60000\n");
}

BEZEL_TEST(LazyQueryLoopSpec_29_11, abandoned_in_an_iterator) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  static method Boom(i: int): int
    if i = 2 then throw new InvalidOperationException("x"); end if;
    return i;
  end Boom;
  static method Go(xs: Array<int>, k: int): int
    var t := 0;
    
    for var q in It(xs) do t := t + q; if t > 2 then break; end if; end for;
    return t;
  end Go;
  static method It(xs: Array<int>): IEnumerable<int>
    var g := xs.Where(lambda(x) => x > 0);
    for var x in g do yield return x; yield return 7; end for;
  end It;
  public static method Main(): int
    var xs := new Array<int>(); xs.Add(1); xs.Add(2); xs.Add(3);
    var t := 0;
    for var i in 1..60 do
      try
        t := t + Go(xs, i);
      catch
        InvalidOperationException => do t := t + 1000; end
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ",
                 "480\n");
}

BEZEL_TEST(LazyQueryLoopSpec_29_11, abandoned_in_an_iterator_over_strings) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  static method Boom(i: int): int
    if i = 2 then throw new InvalidOperationException("x"); end if;
    return i;
  end Boom;
  static method Go(xs: Array<string>, k: int): int
    var t := 0;
    
    for var q in It(xs) do t := t + q; if t > 2 then break; end if; end for;
    return t;
  end Go;
  static method It(xs: Array<string>): IEnumerable<int>
    var g := xs.Where(lambda(x) => x.Length > 0);
    for var x in g do yield return x.Length; yield return 7; end for;
  end It;
  public static method Main(): int
    var xs := new Array<string>(); xs.Add("a" + "1"); xs.Add("b" + "2"); xs.Add("c" + "3");
    var t := 0;
    for var i in 1..60 do
      try
        t := t + Go(xs, i);
      catch
        InvalidOperationException => do t := t + 1000; end
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZ",
                 "540\n");
}

BEZEL_TEST(LazyQueryLoopSpec_29_11, await_in_the_body) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  static async method Go(xs: Array<int>, k: int): Task<int>
    var t := 0; 
    for var x in xs.Where(lambda(x) => x > 0) do t := t + x; await Task.Delay(0); t := t + x;  end for;
    return t;
  end Go;
  public static async method Main(): Task<int>
    var xs := new Array<int>(); xs.Add(1); xs.Add(2); xs.Add(3);
    var t := 0;
    for var i in 1..20 do t := t + await Go(xs, i); end for;
    Console.WriteLine(t); return 0;
  end Main;
end Program;
)BZ",
                 "240\n");
}

BEZEL_TEST(LazyQueryLoopSpec_29_11, await_then_return) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Program
  static async method Go(xs: Array<string>, k: int): Task<int>
    var t := 0; var g := xs.Where(lambda(x) => x.Length > 0);
    for var x in g do t := t + x.Length; await Task.Delay(0); t := t + x.Length; if t > 3 then return t; end if; end for;
    return t;
  end Go;
  public static async method Main(): Task<int>
    var xs := new Array<string>(); xs.Add("a" + "1"); xs.Add("b" + "2"); xs.Add("c" + "3");
    var t := 0;
    for var i in 1..20 do t := t + await Go(xs, i); end for;
    Console.WriteLine(t); return 0;
  end Main;
end Program;
)BZ",
                 "80\n");
}
