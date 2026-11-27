//! case: s9_4_9931
//! doc: spec
//! section: 9.4
//! title: a lambda whose body is the receiver of a choice method returns the receiver whichever case it holds
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap capture cell
//! cites: 9.4, 27.3, 35.5
//! expect: run
//! output: A7
//!   Bhi
//!   C
//! notes: Harvested from the #9560 review (r43-rev-m246-9560, p2_choice). `Tag` is a copyable choice (an int
//!   and a string payload), so its method's `lambda() => this` captures the receiver by copy and returns a
//!   `Tag`. The three closures return the cases `A(7)`, `B("hi")` and `C`, and Show renders them "A7",
//!   "Bhi" and "C".
module Conf;

public choice Tag
  A(n: int),
  B(s: string),
  C;
  public method Self(): () -> Tag => lambda() => this;
  public method Show(): string
    return (case this of A(n) => "A" + n.ToString(), B(s) => "B" + s, C => "C");
  end Show;
end Tag;

public class Program
  public static method Main()
    var a := Tag.A(7);
    var b := Tag.B("hi");
    var c := Tag.C;
    var ga := a.Self();
    var gb := b.Self();
    var gc := c.Self();
    Console.WriteLine(ga().Show());
    Console.WriteLine(gb().Show());
    Console.WriteLine(gc().Show());
  end Main;
end Program;
