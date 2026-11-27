//! case: l4_4_9931
//! doc: stdlib
//! section: 4.4
//! title: user-declared settable properties named Count, Year, Ticks and Capacity accept assignment
//! rule: public pure readonly property Count: int;
//! cites: 4.4, 23.3, 17.6
//! expect: run
//! output: 7
//!   2000
//!   15
//!   3
//! notes: Harvested from the #9480 review (r43-rev-m214-9480, p_shadow_inst and p_admit1; accepting
//!   twin of l4_4_9930, l2_5_9930 and l2_5_9931). The read-only rule belongs to the library
//!   declarations, not to a property name: a user class declares its own settable Count, Year, Ticks
//!   and Capacity, and assignment, compound assignment and increment all compile and run. 5 then += 2
//!   is 7, 1999 then ++ is 2000, 10 then += 5 is 15, and Capacity stays 3.
module Conf;

public class Tally
  public property Count: int;
  public property Year: int;
  public property Ticks: long;
  public property Capacity: int;

  public constructor()
  end constructor;
end Tally;

public class Program
  public static method Main()
    var c := new Tally();
    c.Count := 5;
    c.Count += 2;
    c.Year := 1999;
    c.Year++;
    c.Ticks := 10;
    c.Ticks += 5;
    c.Capacity := 3;
    Console.WriteLine(c.Count);
    Console.WriteLine(c.Year);
    Console.WriteLine(c.Ticks);
    Console.WriteLine(c.Capacity);
  end Main;
end Program;
