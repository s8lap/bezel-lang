//! case: s26_5_9210
//! doc: spec
//! section: 26.5
//! title: an instance property written through a value receiver is ordinary property access
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 23.1
//! expect: run
//! output: 6
//!   12
//! notes: Harvested from the #9870 review (r43-rev-c300-9884, probe ok_value; loop and holder removed). Twin
//!   of the type-name rejects: the receiver is a value (a local, or this), not a type name. Trace: b.Size
//!   = 4, += 1 gives 5, ++ gives 6 (first line). SetSelf(10): 10, 11, 12 (second line).
module Conf;

public class Box
  public property Size: int;
  public method SetSelf(v: int)
    this.Size := v;
    this.Size += 1;
    this.Size++;
  end SetSelf;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    b.Size := 4;
    b.Size += 1;
    b.Size++;
    Console.WriteLine(b.Size);
    b.SetSelf(10);
    Console.WriteLine(b.Size);
  end Main;
end Program;
