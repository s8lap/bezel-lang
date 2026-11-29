//! case: s26_5_9211
//! doc: spec
//! section: 26.5
//! title: a static property of a nested class is written through the nested and the inherited-nested type name
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 23.1
//! expect: run
//! output: 15
//! notes: Harvested from the #9870 review (r43-rev-c300-9884, probe ok_nested; loop removed). Trace:
//!   Outer.Inner.Count = 1, += 2 gives 3, ++ gives 4, K.Inner.Count++ (the nested type Inner is inherited
//!   by K, same static) gives 5; n.Size = 9 then ++ gives 10; 5 + 10 = 15.
module Conf;

public class Outer
  public class Inner
    public property Size: int;
    public static property Count: int;
  end Inner;
end Outer;

public class K: Outer
end K;

public class Program
  public static method Main()
    Outer.Inner.Count := 1;
    Outer.Inner.Count += 2;
    Outer.Inner.Count++;
    K.Inner.Count++;
    var n := new Outer.Inner();
    n.Size := 9;
    n.Size++;
    Console.WriteLine(Outer.Inner.Count + n.Size);
  end Main;
end Program;
