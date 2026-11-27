//! case: s9_4_9942
//! doc: spec
//! section: 9.4
//! title: a lambda over the receiver of a generic record with a function-typed field returns a callable
//!   field
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.3, 14.1
//! expect: run
//! stdout: 105
//! notes: Harvested from the #9611 review (r43-rev-c140-9611, box_fn_lam). The receiver of a record
//!   member is a fixed value; the lambda that names `this` captures a copy of it (9.4), whose type is
//!   the generic record at its instance, so the call of the returned lambda yields the same field
//!   values. The function-typed field is copied as a function value, and calling it with 5 gives 105.
module Conf;

public record Box<T>(V: T)
  public method Self(): () -> Box<T> => lambda() => this;
end Box;

public class Program
  public static method Main()
    var b := new Box<(int) -> int>(lambda(x: int) => x + 100);
    var r := b.Self()();
    Console.WriteLine(r.V(5));
  end Main;
end Program;
