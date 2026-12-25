//! case: s7_11_7033
//! doc: spec
//! section: 7.11
//! title: an absent nullable operand compares unequal without the operator running
//! rule: `=` and `<>` are excepted, as this section's opening states: an overloaded
//!   equality operator is reached through §8.4's null-safe wrapper, which decides an
//!   absent operand before the overload runs. ... `null = nonNull` and
//!   `nonNull = null` are `false`.
//! cites: 7.11, 8.4
//! expect: run
//! output: False\nFalse\nTrue\nTrue
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (op_nullable_absent). The receiver is null, so the null-safe wrapper
//!   decides the comparison before the overload runs: `null = nonNull` is
//!   false and `<>` is its negation.
module Conf;
import System;
import System.Collections.Generic;
public record Bag(X: int)
  public static method operator =(a: Bag, b: Array<int>): bool => b.Count = a.X;
  public static method operator <>(a: Bag, b: Array<int>): bool => b.Count <> a.X;
end Bag;
public class Program
  public static method Main(): int
    var b: Bag? := null;
    Console.WriteLine((b = [1, 2]).ToString());
    Console.WriteLine((b = [1]).ToString());
    Console.WriteLine((b <> [1, 2]).ToString());
    Console.WriteLine((b <> [1]).ToString());
    return 0;
  end Main;
end Program;
