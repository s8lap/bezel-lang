//! case: s9_4_9945
//! doc: spec
//! section: 9.4
//! title: a lambda over the receiver of a generic record with an int, a string and a long field
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.3, 14.1
//! expect: run
//! output: 9
//!   mid
//!   555555555555
//! notes: Harvested from the #9611 review (r43-rev-c140-9611, wide_s_lam). The receiver of a record
//!   member is a fixed value; the lambda that names `this` captures a copy of it (9.4), whose type is
//!   the generic record at its instance, so the call of the returned lambda yields the same field
//!   values. All three fields survive the copy, including the string between the narrow and the wide
//!   field.
module Conf;

public record Wide<T>(A: int, V: T, Z: long)
  public method Self(): () -> Wide<T> => lambda() => this;
end Wide;

public class Program
  public static method Main()
    var b := new Wide<string>(9, "mid", 555555555555L);
    var r := b.Self()();
    Console.WriteLine(r.A);
    Console.WriteLine(r.V);
    Console.WriteLine(r.Z);
  end Main;
end Program;
