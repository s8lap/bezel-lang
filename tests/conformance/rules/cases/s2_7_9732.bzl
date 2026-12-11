//! case: s2_7_9732
//! doc: spec
//! section: 2.7
//! title: the own module's name qualifies a base list, a where clause, type arguments and ascriptions
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's full
//!   name** (or the current module's). The remainder then resolves against that module's public
//!   declarations
//! cites: 2.7, 2.2
//! expect: run
//! output: 17
//! notes: Harvested from rev-m93-ff1 (admit_own_module_qualifier_every_type_position; #10625 and #10626
//!   shapes excluded). Declaration-side half: base class and interface list, a `where` bound, a
//!   generic argument and ascriptions.
module ModX;
// trace: Each `ModX.X` is the own-module qualifier (rule 2). g.Run(sq) calls Area on the Sq: 4; s.Area() is 4; bs.Name() is "sq", Length 2; b.Value is 7. 4 + 4 + 2 + 7 = 17.
public interface IShape
  method Area(): int;
end IShape;
public abstract class Base
  public abstract method Name(): string;
end Base;
public class Sq: ModX.Base, ModX.IShape
  public override method Name(): string => "sq";
  public method Area(): int => 4;
end Sq;
public class Gen<T> where T: ModX.IShape
  public method Run(t: T): int => t.Area();
end Gen;
public class Box<T>
  public Value: T;
  public constructor(v: T)
    Value := v;
  end constructor;
end Box;
public class Program
  public static method Main(): int
    using var sq := new ModX.Sq();
    using var g := new ModX.Gen<ModX.Sq>();
    using var b := new ModX.Box<int>(7);
    var s: ModX.IShape := sq;
    var bs: ModX.Base := sq;
    Console.WriteLine((g.Run(sq) + s.Area() + bs.Name().Length + b.Value).ToString());
    return 0;
  end Main;
end Program;
