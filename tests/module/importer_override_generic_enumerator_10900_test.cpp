// Regression tests for #10900 and #9879: an enumerator whose class one of the two
// modules cannot name. The last row is a loop over an imported interface that
// declares `GetEnumerator` again.
//
// #10900: an importer overrides `GetEnumerator` of an imported generic source and
// returns a generic enumerator. Per §12.1 (v0.366) the override runs, and per
// §29.2 the loop drives the object that it returns. Base (staging 5fc50384b):
// stops at run time, since #10055 dropped the importer's own classes from the
// list of classes that the source can return. The objects now name their
// `MoveNext` and `Current` themselves, and there is no such list.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::ModuleSource;

namespace {

const char* const kLib = R"bzl(module XLib;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;
public class EnT<T>: IEnumerator<int>
  private _v: T;
  private _i: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnT;
public class GSrc<T>: IEnumerable<int>
  protected _tag: T;
  public constructor(tag: T) _tag := tag; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new EnB();
  end GetEnumerator;
end GSrc;
public class Tools
  public static method Total(s: GSrc<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end Total;
end Tools;
)bzl";

// `enumerator` is what the importer's override returns.
void expectSix(const std::string& declarations, const std::string& enumerator) {
    const std::string app = "module XApp;\nimport XLib;\n" + declarations +
        R"bzl(public class CDer: GSrc<int>
  public constructor(tag: int) base(tag); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return )bzl" + enumerator + R"bzl(;
  end GetEnumerator;
end CDer;
public class Program
  public static method F(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end F;
  public static method Main()
    for var turn in 0..<200 do
      var b: GSrc<int> := new CDer(1);
      var n := 0;
      for var x in b do n := n + x; end for;
      if turn = 0 then
        Console.WriteLine($"{n} {b.Sum()} {F(b)} {Tools.Total(b)}");
      end if;
    end for;
  end Main;
end Program;
)bzl";
    auto r = bezel::test::runAotModulesChecked(
        {ModuleSource{"XLib", kLib}, ModuleSource{"XApp", app}}, "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6 6 6 6\n");
}

}  // namespace

// The enumerator class is the library's.
BEZEL_TEST(importer_override_generic_enumerator_10900, imported_generic_enumerator) {
    expectSix("", "new EnT<int>(3)");
}

// The enumerator class is the importer's own, unknown to the library.
BEZEL_TEST(importer_override_generic_enumerator_10900, local_generic_enumerator) {
    expectSix(R"bzl(public class EnC<T>: IEnumerator<int>
  private _v: T;
  private _i: int := 0;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnC;
)bzl",
              "new EnC<string>(\"a\")");
}

// #9879, §29.2: the library's source returns an enumerator of a class that the
// library does not export. Base: stops at run time.
BEZEL_TEST(importer_override_generic_enumerator_10900, class_that_is_not_exported_9879) {
    auto r = bezel::test::runAotModulesChecked(
        {ModuleSource{"XLib", R"bzl(module XLib;
class PrivEn: IEnumerator<int>
  private _i: int := 0;
  private _s: string := "lib-private-enumerator-state";
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end PrivEn;
public class LSrc: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new PrivEn();
  end GetEnumerator;
end LSrc;
)bzl"},
         ModuleSource{"XApp", R"bzl(module XApp;
import XLib;
public class LocEn: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end LocEn;
public class Program
  public static method Main()
    var a: IEnumerable<int> := new LSrc();
    Console.WriteLine(a.Sum());
    var n := 0;
    for var x in new LSrc() do n := n + x; end for;
    Console.WriteLine(n);
  end Main;
end Program;
)bzl"}},
        "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n6\n");
}

// Review rv-10009-r3, F2. §11.2 lets an interface declare an inherited member
// again, and one `GetEnumerator` of the class satisfies both; per §29.2 the
// loop runs it. Both interfaces of the library declare `GetEnumerator()` again,
// `IBoth` beside an overload. An importer has a declaration of an interface
// member that nothing defines, so the loop goes to the class. Base: the loop
// over `IBoth` is "not yet implemented". When the loop calls the interface's
// member itself, the program does not link ("undefined symbol:
// bz$XLib.IRe$GetEnumerator").
BEZEL_TEST(importer_override_generic_enumerator_10900,
           imported_interface_declares_get_enumerator_again_spec_11_2) {
    auto r = bezel::test::runAotModulesChecked(
        {ModuleSource{"XLib", R"bzl(module XLib;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;
public class En3: IEnumerator<int>
  private _pad: string := "pad";
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end En3;
public interface IRe: IEnumerable<int>
  method Tag(): string;
  method GetEnumerator(): owned IEnumerator<int>;
end IRe;
public interface IBoth: IEnumerable<int>
  method Tag(): string;
  method GetEnumerator(tag: string): owned IEnumerator<int>;
  method GetEnumerator(): owned IEnumerator<int>;
end IBoth;
public class AO: IRe
  public constructor() end constructor;
  public method Tag(): string => "AO";
  public method GetEnumerator(tag: string): owned IEnumerator<int> => new EnB();
  public method GetEnumerator(): owned IEnumerator<int> => new En3();
end AO;
public class BO: IBoth
  public constructor() end constructor;
  public method Tag(): string => "BO";
  public method GetEnumerator(tag: string): owned IEnumerator<int> => new EnB();
  public method GetEnumerator(): owned IEnumerator<int> => new En3();
end BO;
)bzl"},
         ModuleSource{"XApp", R"bzl(module XApp;
import XLib;
public class U
  public static method L(s: IRe): string
    var t := s.Tag() + " ";
    for var x in s do t := t + $"{x} "; end for;
    return t;
  end L;
  public static method M(s: IBoth): string
    var t := s.Tag() + " ";
    for var x in s do t := t + $"{x} "; end for;
    return t;
  end M;
end U;
public class Program
  public static method Main()
    for var turn in 0..<200 do
      using var a := new AO();
      using var b := new BO();
      var i: IRe := a;
      var n := 0;
      for var x in i do n := n + x; end for;
      var line := $"{U.L(a)}{U.M(b)}{n}";
      if turn = 0 then Console.WriteLine(line); end if;
    end for;
  end Main;
end Program;
)bzl"}},
        "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "AO 1 2 3 BO 1 2 3 6\n");
}
