//! case: s9_4_9944
//! doc: spec
//! section: 9.4
//! title: a lambda over the receiver of a two-parameter generic record with long and byte fields
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.3, 14.1
//! expect: run
//! output: 88888888888
//!   4
//! notes: Harvested from the #9611 review (r43-rev-c140-9611, pair_lb_lam). The receiver of a record
//!   member is a fixed value; the lambda that names `this` captures a copy of it (9.4), whose type is
//!   the generic record at its instance, so the call of the returned lambda yields the same field
//!   values. Both fields survive the copy: 88888888888 and 4.
module Conf;

public record Pair<A, B>(X: A, Y: B)
  public method Self(): () -> Pair<A, B> => lambda() => this;
end Pair;

public class Program
  public static method Main()
    var a: byte := 4;
    var b := new Pair<long, byte>(88888888888L, a);
    var r := b.Self()();
    Console.WriteLine(r.X);
    Console.WriteLine(r.Y);
  end Main;
end Program;
