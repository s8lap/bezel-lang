// Regression tests for a value of an IMPORTED interface that extends
// `IEnumerable<T>`, enumerated by a loop or converted to `IEnumerable<T>`.
//
// Per §29.2 (v0.368) the loop calls `GetEnumerator` of its source, and per §11.2
// the member that runs is the one of the object's own class. The compiler does
// not know that class: a library can keep an implementer to itself, an importer
// can add one, and a generic class is one class for each type argument. So each
// class that is a source names its `GetEnumerator` in its interface table, and
// every consumer of a value of an interface type asks the object (#1779,
// #10056, #9813; review rv-10009-r3, round 4, F5 and F6).
//
// Each row asks through `IRe`, which declares `GetEnumerator` again (§11.2
// allows it), and through `IPl`, which does not. Staging runs the `IRe` half of
// a loop in an importer, through the interface's own member, and refuses the
// `IPl` half or runs the wrong class's member for it; so every row is red there.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::ModuleSource;

namespace {

// The library's enumerators and its two interfaces.
const char* const kInterfaces = R"bzl(module XLib;
public class En3: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end En3;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;
public class EnF: IEnumerator<int>
  private _k: int;
  private _i: int := 0;
  public constructor(k: int) _k := k; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _k + _i;
end EnF;
public interface IRe: IEnumerable<int>
  method Tag(): string;
  method GetEnumerator(): owned IEnumerator<int>;
end IRe;
public interface IPl: IEnumerable<int>
  method Tag(): string;
end IPl;
)bzl";

// The importer's loops over a value of each interface.
const char* const kLoops = R"bzl(public class U
  public static method L(s: IRe): string
    var t := s.Tag() + " ";
    for var x in s do t := t + $"{x} "; end for;
    return t;
  end L;
  public static method P(s: IPl): string
    var t := s.Tag() + " ";
    for var x in s do t := t + $"{x} "; end for;
    return t;
  end P;
end U;
)bzl";

// `app` is the importer's `Program`, after `kLoops` unless it brings its own
// class `U`.
void expectOut(const std::string& lib, const std::string& app,
               const std::string& out, bool loopsOnly = true) {
    auto r = bezel::test::runAotModulesChecked(
        {ModuleSource{"XLib", lib},
         ModuleSource{"XApp", "module XApp;\nimport XLib;\n" +
                                  std::string(loopsOnly ? kLoops : "") + app}},
        "XApp");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// Two exported implementers with different `GetEnumerator` methods (x_redecl2).
// Without the source table: "for-in over interface ... is polymorphic" (#1779).
BEZEL_TEST(imported_interface_source_1779, two_implementers_with_distinct_get_enumerator_spec_29_2) {
    expectOut(std::string(kInterfaces) + R"bzl(public class AO: IRe, IPl
  public constructor() end constructor;
  public method Tag(): string => "AO";
  public method GetEnumerator(): owned IEnumerator<int> => new En3();
end AO;
public class CO: IRe, IPl
  public constructor() end constructor;
  public method Tag(): string => "CO";
  public method GetEnumerator(): owned IEnumerator<int> => new EnB();
end CO;
)bzl",
              R"bzl(public class Program
  public static method Main()
    for var turn in 0..<200 do
      using var a := new AO();
      using var c := new CO();
      var line := $"{U.L(a)}{U.L(c)}| {U.P(a)}{U.P(c)}";
      if turn = 0 then Console.WriteLine(line); end if;
    end for;
  end Main;
end Program;
)bzl",
              "AO 1 2 3 CO 10 20 | AO 1 2 3 CO 10 20 \n");
}

// The only implementer is a class that the library does not export (x_hidden);
// the importer sees no implementing class. Without the source table: "not yet
// implemented: codegen for this for statement".
BEZEL_TEST(imported_interface_source_1779, implementer_that_the_library_does_not_export_spec_29_2) {
    expectOut(std::string(kInterfaces) + R"bzl(class Hid: IRe, IPl
  public constructor() end constructor;
  public method Tag(): string => "Hid";
  public method GetEnumerator(): owned IEnumerator<int> => new En3();
end Hid;
public class Fac
  public static method Make(): owned IRe => new Hid();
  public static method MakeP(): owned IPl => new Hid();
end Fac;
)bzl",
              R"bzl(public class Program
  public static method Main()
    for var turn in 0..<200 do
      using var h := Fac.Make();
      using var p := Fac.MakeP();
      var line := $"{U.L(h)}| {U.P(p)}";
      if turn = 0 then Console.WriteLine(line); end if;
    end for;
  end Main;
end Program;
)bzl",
              "Hid 1 2 3 | Hid 1 2 3 \n");
}

// Review round 4, F5: the importer sees ONE implementer, and the object is of
// another class that the library keeps to itself. Each `GetEnumerator` reads its
// own fields. Taking the one class in sight for the object's class ran `AO`'s
// member on a `Hid`: a wrong sum, or a read past the object.
BEZEL_TEST(imported_interface_source_1779, unexported_implementer_beside_an_exported_one_spec_11_2) {
    expectOut(std::string(kInterfaces) + R"bzl(public class AO: IRe, IPl
  private _s: string := "abcdefgh";
  private _t: string := "xyz";
  public constructor() end constructor;
  public method Tag(): string => "AO";
  public method GetEnumerator(): owned IEnumerator<int> => new EnF(_s.Length + _t.Length);
end AO;
class Hid: IRe, IPl
  private _f: int := 500;
  public constructor() end constructor;
  public method Tag(): string => "Hid";
  public method GetEnumerator(): owned IEnumerator<int> => new EnF(_f);
end Hid;
public class Fac
  public static method Make(): owned IRe => new Hid();
  public static method MakeP(): owned IPl => new Hid();
end Fac;
)bzl",
              R"bzl(public class Program
  public static method Main()
    for var turn in 0..<200 do
      using var a := new AO();
      using var h := Fac.Make();
      using var p := Fac.MakeP();
      var line := $"{U.L(a)}{U.L(h)}| {U.P(a)}{U.P(p)}";
      if turn = 0 then Console.WriteLine(line); end if;
    end for;
  end Main;
end Program;
)bzl",
              "AO 12 13 Hid 501 502 | AO 12 13 Hid 501 502 \n");
}

// Review round 4, F5: one generic class at `string` and at `int`. One method
// in sight is not one layout (§14.1): the field was read at the wrong offset.
BEZEL_TEST(imported_interface_source_1779, generic_class_at_two_type_arguments_spec_14_1) {
    expectOut(std::string(kInterfaces) + R"bzl(public class GC<T>: IRe, IPl
  private _v: T;
  private _n: int;
  public constructor(v: T, n: int) _v := v; _n := n; end constructor;
  public method Tag(): string => "GC";
  public method GetEnumerator(): owned IEnumerator<int> => new EnF(_n);
end GC;
public class Fac
  public static method A(): owned IRe => new GC<string>("q", 30);
  public static method B(): owned IRe => new GC<int>(7, 40);
  public static method AP(): owned IPl => new GC<string>("q", 30);
  public static method BP(): owned IPl => new GC<int>(7, 40);
end Fac;
)bzl",
              R"bzl(public class Program
  public static method Main()
    for var turn in 0..<200 do
      using var a := Fac.A();
      using var b := Fac.B();
      using var c := Fac.AP();
      using var d := Fac.BP();
      var line := $"{U.L(a)}{U.L(b)}| {U.P(c)}{U.P(d)}";
      if turn = 0 then Console.WriteLine(line); end if;
    end for;
  end Main;
end Program;
)bzl",
              "GC 31 32 GC 41 42 | GC 31 32 GC 41 42 \n");
}

// Review round 4 (w_abs_re): an imported abstract base and its one concrete
// subclass counted as two implementers and the loop was refused.
BEZEL_TEST(imported_interface_source_1779, abstract_base_and_its_one_subclass_spec_12_1) {
    expectOut(std::string(kInterfaces) + R"bzl(public abstract class Ab: IRe, IPl
  public constructor() end constructor;
  public method Tag(): string => "Ab";
  public abstract method GetEnumerator(): owned IEnumerator<int>;
end Ab;
public class S1: Ab
  public constructor() end constructor;
  public override method GetEnumerator(): owned IEnumerator<int> => new En3();
end S1;
)bzl",
              R"bzl(public class Program
  public static method Main()
    for var turn in 0..<200 do
      using var a := new S1();
      var line := $"{U.L(a)}| {U.P(a)}";
      if turn = 0 then Console.WriteLine(line); end if;
    end for;
  end Main;
end Program;
)bzl",
              "Ab 1 2 3 | Ab 1 2 3 \n");
}

// Review round 4, F6: the value is converted to `IEnumerable<int>` (§5.1), at
// an argument and at a local. The view asks the object as the loop does. Before:
// the raw object was passed for a view and the program crashed.
BEZEL_TEST(imported_interface_source_1779, interface_value_converted_to_enumerable_spec_5_1) {
    expectOut(std::string(kInterfaces) + R"bzl(public class AO: IRe, IPl
  private _s: string := "abcdefgh";
  private _t: string := "xyz";
  public constructor() end constructor;
  public method Tag(): string => "AO";
  public method GetEnumerator(): owned IEnumerator<int> => new EnF(_s.Length + _t.Length);
end AO;
class Hid: IRe, IPl
  private _f: int := 500;
  public constructor() end constructor;
  public method Tag(): string => "Hid";
  public method GetEnumerator(): owned IEnumerator<int> => new EnF(_f);
end Hid;
public class Fac
  public static method Make(): owned IRe => new Hid();
  public static method MakeP(): owned IPl => new Hid();
end Fac;
)bzl",
              R"bzl(public class U
  public static method L(s: IRe): string
    var t := s.Tag() + " ";
    for var x in s do t := t + $"{x} "; end for;
    return t;
  end L;
  public static method P(s: IPl): string
    var t := s.Tag() + " ";
    for var x in s do t := t + $"{x} "; end for;
    return t;
  end P;
  public static method S(e: IEnumerable<int>): int
    var n := 0;
    for var x in e do n := n + x; end for;
    return n;
  end S;
  public static method V(s: IRe): int => U.S(s);
  public static method VL(s: IRe): int
    var e: IEnumerable<int> := s;
    var n := 0;
    for var x in e do n := n + x; end for;
    return n;
  end VL;
  public static method W(s: IPl): int => U.S(s);
end U;
public class Program
  public static method Main()
    for var turn in 0..<200 do
      using var a := new AO();
      using var h := Fac.Make();
      using var p := Fac.MakeP();
      var line := $"{U.V(a)} {U.V(h)} {U.VL(a)} {U.VL(h)} | {U.W(a)} {U.W(p)}";
      if turn = 0 then Console.WriteLine(line); end if;
    end for;
  end Main;
end Program;
)bzl",
              "25 1003 25 1003 | 25 1003\n", /*loopsOnly=*/false);
}
