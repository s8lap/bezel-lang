// Codegen: the strings that an operator copies out of an enumerable (§37.8,
// §29.1, stdlib §5, v0.387; #11073, #11074). `Current` lends its string, so each
// copy holds a reference of its own.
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

BEZEL_TEST(EnumerableStringsSpec_37_8, join_over_a_user_class) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class En: IEnumerator<string>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: string => "s" + _i.ToString();
end En;
public class Src: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string> => new En();
end Src;
public class Gen: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end GetEnumerator;
end Gen;
public class Program
  static method F(a: string, b: string, c: string): string => a + b + c;
  public static method Each(): owned IEnumerable<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end Each;
  public static method Main(): int
    using var s := new Src();
    using var g := new Gen();
    for var k in 0..<50 do
      var t := String.Join(",", s); if k = 0 then Console.WriteLine(t); end;
    end;
    return 0;
  end Main;
end Program;
)BZ",
                 "s1,s2,s3\n");
}

BEZEL_TEST(EnumerableStringsSpec_37_8, add_range_from_a_user_class) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class En: IEnumerator<string>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: string => "s" + _i.ToString();
end En;
public class Src: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string> => new En();
end Src;
public class Gen: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end GetEnumerator;
end Gen;
public class Program
  static method F(a: string, b: string, c: string): string => a + b + c;
  public static method Each(): owned IEnumerable<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end Each;
  public static method Main(): int
    using var s := new Src();
    using var g := new Gen();
    for var k in 0..<50 do
      using var a := new Array<string>(); a.AddRange(s); if k = 0 then Console.WriteLine(a[0] + a[2]); end;
    end;
    return 0;
  end Main;
end Program;
)BZ",
                 "s1s3\n");
}

BEZEL_TEST(EnumerableStringsSpec_37_8, where_over_an_iterator_class) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class En: IEnumerator<string>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: string => "s" + _i.ToString();
end En;
public class Src: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string> => new En();
end Src;
public class Gen: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end GetEnumerator;
end Gen;
public class Program
  static method F(a: string, b: string, c: string): string => a + b + c;
  public static method Each(): owned IEnumerable<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end Each;
  public static method Main(): int
    using var s := new Src();
    using var g := new Gen();
    for var k in 0..<50 do
      using var a := g.Where(lambda(x) => true).ToArray(); if k = 0 then Console.WriteLine(a[0] + a[2]); end;
    end;
    return 0;
  end Main;
end Program;
)BZ",
                 "s1s3\n");
}

BEZEL_TEST(EnumerableStringsSpec_37_8, where_over_a_user_enumerator) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class En: IEnumerator<string>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: string => "s" + _i.ToString();
end En;
public class Src: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string> => new En();
end Src;
public class Gen: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end GetEnumerator;
end Gen;
public class Program
  static method F(a: string, b: string, c: string): string => a + b + c;
  public static method Each(): owned IEnumerable<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end Each;
  public static method Main(): int
    using var s := new Src();
    using var g := new Gen();
    for var k in 0..<50 do
      using var a := s.Where(lambda(x) => true).ToArray(); if k = 0 then Console.WriteLine(a[0] + a[2]); end;
    end;
    return 0;
  end Main;
end Program;
)BZ",
                 "s1s3\n");
}

BEZEL_TEST(EnumerableStringsSpec_37_8, where_over_an_iterator_method) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class En: IEnumerator<string>
  private _i: int := 0;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: string => "s" + _i.ToString();
end En;
public class Src: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string> => new En();
end Src;
public class Gen: IEnumerable<string>
  public method GetEnumerator(): owned IEnumerator<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end GetEnumerator;
end Gen;
public class Program
  static method F(a: string, b: string, c: string): string => a + b + c;
  public static method Each(): owned IEnumerable<string>
    var i := 1;
    while i <= 3 do yield return $"s{i}"; i := i + 1; end;
  end Each;
  public static method Main(): int
    using var s := new Src();
    using var g := new Gen();
    for var k in 0..<50 do
      using var a := Program.Each().Where(lambda(x) => true).ToArray(); if k = 0 then Console.WriteLine(a[0] + a[2]); end;
    end;
    return 0;
  end Main;
end Program;
)BZ",
                 "s1s3\n");
}

BEZEL_TEST(EnumerableStringsSpec_37_8, sorted_set_passed) {
    expectOutput(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Main
  public static method Mk(n: int): string => $"item{n}";
  public static method Su(e: IEnumerable<string>): int
    var t := 0; for var x in e do t := t + x.Length; end for; return t;
  end Su;
  public static method Main(): int
    var t := 0;
    for var i in 0..<100 do
      using var s := new SortedSet<string>(); s.Add(Mk(1)); s.Add(Mk(2)); t := t + Su(s);
    end for;
    Console.WriteLine(t); return 0;
  end Main;
end Main;
)BZ",
                 "1000\n");
}
