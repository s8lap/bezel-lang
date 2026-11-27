//! case: s9_4_9941
//! doc: spec
//! section: 9.4
//! title: a lambda over the receiver of a generic record with a byte field returns the field
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.3, 14.1
//! expect: run
//! stdout: 7
//! notes: Harvested from the #9611 review (r43-rev-c140-9611, box_byte_lam). The receiver of a record
//!   member is a fixed value; the lambda that names `this` captures a copy of it (9.4), whose type is
//!   the generic record at its instance, so the call of the returned lambda yields the same field
//!   values. The byte field survives the copy: 7.
module Conf;

public record Box<T>(V: T)
  public method Self(): () -> Box<T> => lambda() => this;
end Box;

public class Program
  public static method Main()
    var a: byte := 7;
    var b := new Box<byte>(a);
    var r := b.Self()();
    Console.WriteLine(r.V);
  end Main;
end Program;
