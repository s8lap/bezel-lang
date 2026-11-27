//! case: s9_4_9930
//! doc: spec
//! section: 9.4
//! title: a lambda whose body is the receiver of a record method returns the receiver value
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap capture cell
//! cites: 9.4, 27.3, 27.5
//! expect: run
//! output: z:1
//!   z
//!   1
//! notes: Harvested from the #9560 review (r43-rev-m246-9560, p1_record_str). `lambda() => this` in a record
//!   method names `this`, so the closure captures the fixed receiver value by copy (9.4), and the body
//!   expression's type, the record, is the lambda's return type (27.3). `g()` therefore yields a copy of
//!   `("z", 1)`: Desc is "z:1", then Name "z", then Age 1.
module Conf;

public record N(Name: string, Age: int)
  public method Outer(): () -> N => lambda() => this;
  public method Desc(): string => Name + ":" + Age.ToString();
end N;

public class Program
  public static method Main()
    var n := new N("z", 1);
    var g := n.Outer();
    var m := g();
    Console.WriteLine(m.Desc());
    Console.WriteLine(g().Name);
    Console.WriteLine(g().Age);
  end Main;
end Program;
