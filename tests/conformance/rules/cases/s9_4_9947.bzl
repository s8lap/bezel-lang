//! case: s9_4_9947
//! doc: spec
//! section: 9.4
//! title: a lambda over the receiver of a generic choice method reads the same case
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 35.5, 14.1
//! expect: run
//! output: 1
//!   0
//! notes: Harvested from the #9611 review (r43-rev-c140-9611, choice_twin). The receiver of a record
//!   member is a fixed value; the lambda that names `this` captures a copy of it (9.4), whose type is
//!   the generic record at its instance, so the call of the returned lambda yields the same field
//!   values. The receiver is a value-like choice (9.4's value receivers include choices). The lambda
//!   returns the copy of Some(9) for the first receiver, whose case matches the Some arm (1), and the
//!   copy of None for the second, which matches the wildcard (0).
module Conf;

public choice Opt<T> Some(v: T), None;
  public method Show(): int
    var f := lambda() => this;
    var c := f();
    return (case c of Some(var s) => 1, _ => 0);
  end Show;
end Opt;

public class Program
  public static method Main()
    var o := Opt<long>.Some(9L);
    Console.WriteLine(o.Show());
    var n := Opt<long>.None;
    Console.WriteLine(n.Show());
  end Main;
end Program;
