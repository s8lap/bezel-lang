//! case: l2_2_8802
//! doc: stdlib
//! section: 2.2
//! title: Math.Min over two char values returns the smaller by Char.CompareTo
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 14.2
//! expect: run
//! stdout: True
//! issue: 10442
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m23_admit_char_min).
module Conf;
// trace: char conforms to IComparable<char> (stdlib Char declaration). 'a'.CompareTo('b') < 0 <= 0, so Min returns a = 'a'; 'a' = 'a' is true, rendered True.

public class Program
  public static method Main()
    Console.WriteLine(Math.Min('a', 'b') = 'a');
  end Main;
end Program;
