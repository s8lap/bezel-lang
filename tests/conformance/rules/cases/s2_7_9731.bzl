//! case: s2_7_9731
//! doc: spec
//! section: 2.7
//! title: the own module's name qualifies a generic class, nested type, record, interface and enum
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's full
//!   name** (or the current module's). The remainder then resolves against that module's public
//!   declarations
//! cites: 2.7, 11.6
//! expect: run
//! output: 13
//!   1
//! notes: Harvested from rev-m93-ff1 (admit_own_module_qualifier_every_kind; #10625 and #10626 shapes
//!   excluded). The source's choice local and enum rendering are dropped (enum rendering is
//!   unpinned).
module ModX;
// trace: `ModX` resolves as no bare name (no local, member, declaration, import or alias of that name), so rule 2 matches the longest dotted prefix against the current module's name `ModX`; the remainder resolves against the module's public declarations, continuing as in rule 1. `ModX.Outer<int>.In.F()` is 4, `o.V()` is 2, `p.X` is 1, `f.Foo()` is 6: 4 + 2 + 1 + 6 = 13. The enum constant `ModX.Color.Green` is the second constant, underlying value 1 (§10.1): 1.
public class Outer<T>
  public class In
    public static method F(): int => 4;
  end In;
  public method V(): int => 2;
end Outer;
public enum Color Red, Green; end Color;
public interface IFoo
  method Foo(): int;
end IFoo;
public class Impl: IFoo
  public method Foo(): int => 6;
end Impl;
public record P(X: int, Y: int);
public class Program
  public static method Main(): int
    using var o := new ModX.Outer<string>();
    var p: ModX.P := new ModX.P(1, 2);
    using var impl := new ModX.Impl();
    var f: ModX.IFoo := impl;
    var n := ModX.Outer<int>.In.F() + o.V() + p.X + f.Foo();
    Console.WriteLine(n.ToString());
    var cc := ModX.Color.Green;
    Console.WriteLine(int(cc).ToString());
    return 0;
  end Main;
end Program;
