//! case: l2_2_8804
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over strings returns the value when it lies between the
//!   bounds
//! rule: `Clamp(value, low, high)` returns `low` when `value` compares less
//!   than `low`, `high` when it compares greater than `high`, and `value`
//!   otherwise
//! cites: 2.2, 14.2
//! expect: run
//! stdout: b
//! issue: 10442
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m23_admit_str_clamp).
module Conf;
// trace: string conforms to IComparable<string> (ordinal). "b" is not less than "a" and not greater than "c", and low "a" does not compare greater than high "c", so Clamp returns value "b".

public class Program
  public static method Main()
    Console.WriteLine(Math.Clamp<string>("b", "a", "c"));
  end Main;
end Program;
