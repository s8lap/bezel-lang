//! case: s22_6_7031
//! doc: spec
//! section: 22.6
//! title: the exact-rank selection picks the operator whose element type the literal is exact at
//! rule: The candidate is exact at the position when every element is exact at that
//!   type, and converting otherwise, each element graded as this section grades an
//!   argument, a nested literal by this paragraph.
//!   So `F([5, 6])` against `F(xs: Array<double>)` beside `F(xs: Array<int>)`
//!   selects the second, where both constants are exact.
//! cites: 22.6, 15.4, 5.1
//! expect: run
//! output: int\nyes
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (op_rank_exact). The record declares an `=` overload over `Array<double>`
//!   and one over `Array<int>`; the literal `[1, 2]` is exact at `int` and
//!   converting at `double`, so the `Array<int>` candidate is the exact one
//!   and its body runs.
module Conf;
import System;
import System.Collections.Generic;
public record Bag(X: int)
  public static method operator =(a: Bag, b: Array<double>): bool
    Console.WriteLine("double");
    return true;
  end operator =;
  public static method operator <>(a: Bag, b: Array<double>): bool => false;
  public static method operator =(a: Bag, b: Array<int>): bool
    Console.WriteLine("int");
    return true;
  end operator =;
  public static method operator <>(a: Bag, b: Array<int>): bool => false;
end Bag;
public class Program
  public static method Main(): int
    var b := new Bag(1);
    if b = [1, 2] then Console.WriteLine("yes"); end if;
    return 0;
  end Main;
end Program;
