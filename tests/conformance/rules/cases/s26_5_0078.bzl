//! case: s26_5_0078
//! doc: spec
//! section: 26.5
//! title: instance fields reached through a value, a static field through the type name, are admitted
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 2.7, 22.12
//! expect: run
//! output: 8
//!   2
//!   16
//! notes: Admitting twin of s26_5_0075 and s26_5_0076, from the #9915 review (probes a08_inherited_static,
//!   a01). Trace. `Box.count := 7;` writes a static field through the type name (a static member), then
//!   `b.field := Box.count + 1` is the instance field through a value: 8. `d.inst := 2` writes an
//!   inherited instance field through a Derived VALUE: 2. `Derived.shared := 8` writes the inherited
//!   STATIC through the derived type name (declared or inherited), and `Derived.shared + Base.shared`
//!   is 8 + 8 = 16, the one storage.
module Conf;

public class Box
  public static count: int := 0;
  public field: int;
end Box;

public class Base
  public static shared: int := 4;
  public inst: int;
end Base;

public class Derived: Base
end Derived;

public class Program
  public static method Main()
    Box.count := 7;
    var b := new Box();
    b.field := Box.count + 1;
    Console.WriteLine(b.field);
    var d := new Derived();
    d.inst := 2;
    Console.WriteLine(d.inst);
    Derived.shared := 8;
    Console.WriteLine(Derived.shared + Base.shared);
  end Main;
end Program;
