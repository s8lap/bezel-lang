//! case: s7_11_7034
//! doc: spec
//! section: 7.11
//! title: a present nullable operand reaches the overload, which decides the comparison
//! rule: `=` and `<>` are excepted, as this section's opening states: an overloaded
//!   equality operator is reached through §8.4's null-safe wrapper, which decides an
//!   absent operand before the overload runs.
//! cites: 7.11, 8.4
//! expect: run
//! output: True\nFalse\nFalse\nTrue
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (op_nullable_present). The receiver is present, so the wrapper lets the
//!   overload run: the array of two elements equals the record's X of 2, and
//!   the one-element array does not.
module Conf;
import System;
import System.Collections.Generic;
public record Bag(X: int)
  public static method operator =(a: Bag, b: Array<int>): bool => b.Count = a.X;
  public static method operator <>(a: Bag, b: Array<int>): bool => b.Count <> a.X;
end Bag;
public class Program
  public static method Main(): int
    var b: Bag? := new Bag(2);
    Console.WriteLine((b = [1, 2]).ToString());
    Console.WriteLine((b = [1]).ToString());
    Console.WriteLine((b <> [1, 2]).ToString());
    Console.WriteLine((b <> [1]).ToString());
    return 0;
  end Main;
end Program;
