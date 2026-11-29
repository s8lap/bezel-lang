//! case: s26_5_9212
//! doc: spec
//! section: 26.5
//! title: a static property is written through a type alias, an instance property through a value
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 23.1
//! expect: run
//! output: 9
//! notes: Harvested from the #9870 review (r43-rev-c300-9884, probe ok_alias). Twin of s26_5_9202. Trace:
//!   BA.Count = 5, ++ gives 6; b.Size = 2, ++ gives 3; 6 + 3 = 9.
module Conf;

public class Box
  public property Size: int;
  public static property Count: int;
end Box;

type BA := Box;

public class Program
  public static method Main()
    BA.Count := 5;
    BA.Count++;
    var b: BA := new Box();
    b.Size := 2;
    b.Size++;
    Console.WriteLine(BA.Count + b.Size);
  end Main;
end Program;
