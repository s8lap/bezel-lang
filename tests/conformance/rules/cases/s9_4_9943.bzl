//! case: s9_4_9943
//! doc: spec
//! section: 9.4
//! title: a lambda over the receiver of a generic record whose field is itself a generic record
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.3, 14.1
//! expect: run
//! stdout: 42
//! notes: Harvested from the #9611 review (r43-rev-c140-9611, box_box_lam). The receiver of a record
//!   member is a fixed value; the lambda that names `this` captures a copy of it (9.4), whose type is
//!   the generic record at its instance, so the call of the returned lambda yields the same field
//!   values. The nested record field is copied with the receiver, so r.V.V is 42.
module Conf;

public record Box<T>(V: T)
  public method Self(): () -> Box<T> => lambda() => this;
end Box;

public class Program
  public static method Main()
    var b := new Box<Box<int>>(new Box<int>(42));
    var r := b.Self()();
    Console.WriteLine(r.V.V);
  end Main;
end Program;
