//! case: s5_1_6421
//! doc: spec
//! section: 5.1
//! title: a string element does not convert to the int element type of a literal
//! rule: A value of one type implicitly converts to another when no programmer-visible
//!   information is lost — or, for the floating-point cases noted below, when
//!   the operation is universally safe enough that explicit casts would create
//!   unjustified noise.
//! cites: 5.1, 15.4
//! expect: reject
//! diagnostic: implicitly convertible
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's harvest list,
//!   program g09. The literal's target type is [3]int, taken from the
//!   inline-array operand of the comparison, so every element expression must
//!   convert to int by §5.1's table; the table has no row from string to int,
//!   so the third element is not well-typed there and the literal is a
//!   compile error.
module Conf;

public class Program
  public static method Main()
    var x: [3]int := [1, 2, 3];
    Console.WriteLine(x = [1, 2, "three"]);
  end Main;
end Program;
