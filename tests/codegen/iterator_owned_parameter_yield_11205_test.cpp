// Codegen: an iterator that gives away its `owned` parameter with `yield return`
// (§29.8, v0.387; #11205, #11206). The frame disposes only the parameters that
// the body has not moved out of.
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

BEZEL_TEST(OwnedParameterIteratorSpec_29_8, enumerator_form) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Item
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
end Item;
public class Program
  static method Y(owned i: Item): IOwningEnumerator<Item>
    yield return i;
  end Y;
  static method Work(p: bool)
    using var q := Y(new Item(7));
    while q.MoveNext() do using var t := q.TakeCurrent(); if p then Console.WriteLine(t.N); end; end while;
  end Work;
  public static method Main(): int
    for var k in 0..<50 do Program.Work(k = 0); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "7\nlive 0\n");
}

BEZEL_TEST(OwnedParameterIteratorSpec_29_8, nullable_parameter) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Item
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
end Item;
public class Program
  static method Y(owned i: Item?): IOwningEnumerable<Item>
    yield return i!;
  end Y;
  static method Work(p: bool)
    for var x in Y(new Item(7)) do if p then Console.WriteLine(x.N); end; end for;
  end Work;
  public static method Main(): int
    for var k in 0..<50 do Program.Work(k = 0); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "7\nlive 0\n");
}

BEZEL_TEST(OwnedParameterIteratorSpec_29_8, two_parameters_and_an_early_stop) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Item
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
end Item;
public class Program
  static method Y(owned i: Item, owned j: Item?, stop: bool): IOwningEnumerable<Item>
    if stop then yield break; end if;
    yield return j!;
    yield return i;
  end Y;
  static method Take(n: int, stop: bool, p: bool)
    var c := 0;
    for var x in Y(new Item(1), new Item(2), stop) do
      if p then Console.Write(x.N); end;
      c := c + 1;
      if c = n then break; end if;
    end for;
  end Take;
  static method Work(p: bool)
    Take(1, false, p); Take(2, false, p); Take(3, false, p); Take(3, true, p);
    if p then Console.WriteLine(); end;
  end Work;
  public static method Main(): int
    for var k in 0..<50 do Program.Work(k = 0); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "22121\nlive 0\n");
}

// The rows below read the parameter, or use an expression of another kind,
// beside the `yield return` that gives it away.
BEZEL_TEST(OwnedParameterIteratorSpec_29_8, read_in_a_finally) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public interface INamed
  method Q(): int;
end INamed;
public class Item: INamed
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
  public method Q(): int => N;
end Item;
public class Program
  private static t: int := 0;
  static method Y(owned i: Item, owned j: Item): IOwningEnumerable<Item>
    try yield return j; finally t := t + i.N; end try; yield return i;
  end Y;
  static method Work(k: int)
    using var e := Y(new Item(1), new Item(2));
    var n := k mod 4;
    if n < 3 then
      for var x in e do
        if n = 0 then break; end if;
        n := n - 1;
      end for;
    end if;
  end Work;
  public static method Main(): int
    for var k in 0..<60 do Program.Work(k); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "live 0\n");
}

BEZEL_TEST(OwnedParameterIteratorSpec_29_8, beside_a_lambda) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public interface INamed
  method Q(): int;
end INamed;
public class Item: INamed
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
  public method Q(): int => N;
end Item;
public class Program
  private static t: int := 0;
  static method Y(owned i: Item, owned j: Item): IOwningEnumerable<Item>
    var f := lambda(x: int) => x + 1; t := t + f(i.N); yield return j; yield return i;
  end Y;
  static method Work(k: int)
    using var e := Y(new Item(1), new Item(2));
    var n := k mod 4;
    if n < 3 then
      for var x in e do
        if n = 0 then break; end if;
        n := n - 1;
      end for;
    end if;
  end Work;
  public static method Main(): int
    for var k in 0..<60 do Program.Work(k); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "live 0\n");
}

BEZEL_TEST(OwnedParameterIteratorSpec_29_8, beside_a_collection_literal) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public interface INamed
  method Q(): int;
end INamed;
public class Item: INamed
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
  public method Q(): int => N;
end Item;
public class Program
  private static t: int := 0;
  static method Y(owned i: Item, owned j: Item): IOwningEnumerable<Item>
    using var z: Array<int> := [i.N, 4]; t := t + z.Count; yield return j; yield return i;
  end Y;
  static method Work(k: int)
    using var e := Y(new Item(1), new Item(2));
    var n := k mod 4;
    if n < 3 then
      for var x in e do
        if n = 0 then break; end if;
        n := n - 1;
      end for;
    end if;
  end Work;
  public static method Main(): int
    for var k in 0..<60 do Program.Work(k); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "live 0\n");
}

BEZEL_TEST(OwnedParameterIteratorSpec_29_8, beside_a_case) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public interface INamed
  method Q(): int;
end INamed;
public class Item: INamed
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
  public method Q(): int => N;
end Item;
public class Program
  private static t: int := 0;
  static method Y(owned i: Item, owned j: Item): IOwningEnumerable<Item>
    t := t + (case i.N of 1 => 1, _ => 0); yield return j; yield return i;
  end Y;
  static method Work(k: int)
    using var e := Y(new Item(1), new Item(2));
    var n := k mod 4;
    if n < 3 then
      for var x in e do
        if n = 0 then break; end if;
        n := n - 1;
      end for;
    end if;
  end Work;
  public static method Main(): int
    for var k in 0..<60 do Program.Work(k); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "live 0\n");
}

BEZEL_TEST(OwnedParameterIteratorSpec_29_8, beside_a_cast) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public interface INamed
  method Q(): int;
end INamed;
public class Item: INamed
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
  public method Q(): int => N;
end Item;
public class Program
  private static t: int := 0;
  static method Y(owned i: Item, owned j: Item): IOwningEnumerable<Item>
    t := t + (i as INamed)!.Q(); yield return j; yield return i;
  end Y;
  static method Work(k: int)
    using var e := Y(new Item(1), new Item(2));
    var n := k mod 4;
    if n < 3 then
      for var x in e do
        if n = 0 then break; end if;
        n := n - 1;
      end for;
    end if;
  end Work;
  public static method Main(): int
    for var k in 0..<60 do Program.Work(k); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "live 0\n");
}

BEZEL_TEST(OwnedParameterIteratorSpec_29_8, inside_a_null_test) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public interface INamed
  method Q(): int;
end INamed;
public class Item: INamed
  public N: int;
  public static Live: int := 0;
  public constructor(n: int) N := n; Live := Live + 1; end constructor;
  destructor Live := Live - 1; end destructor;
  public method Q(): int => N;
end Item;
public class Program
  private static t: int := 0;
  static method Y(owned i: Item, owned j: Item): IOwningEnumerable<Item>
    if i <> null then yield return i; end if; yield return j;
  end Y;
  static method Work(k: int)
    using var e := Y(new Item(1), new Item(2));
    var n := k mod 4;
    if n < 3 then
      for var x in e do
        if n = 0 then break; end if;
        n := n - 1;
      end for;
    end if;
  end Work;
  public static method Main(): int
    for var k in 0..<60 do Program.Work(k); end;
    Console.WriteLine($"live {Item.Live}");
    return 0;
  end Main;
end Program;
)BZ",
                 "live 0\n");
}
