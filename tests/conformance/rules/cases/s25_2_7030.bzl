//! case: s25_2_7030
//! doc: spec
//! section: 25.2
//! title: a collection literal at an equality operator's operand calls the operator
//! rule: For `a <op> b` on non-primitive operands, the candidate set is the union
//!   of the `operator <op>` overloads declared on the static types of both operands
//!   ... Parameters match operands in order — there is no automatic commutation
//! cites: 25.2, 22.6, 15.4, 8.4
//! expect: run
//! output: True
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (op_equality_literal). The record declares an `=` overload taking an
//!   `Array<int>`, so the literal is typed at that parameter type and the
//!   operator runs: the array has one element and the record's X is 1, so the
//!   operator answers true.
module Conf;
import System;
import System.Collections.Generic;
public record Bag(X: int)
  public static method operator =(a: Bag, b: Array<int>): bool => b.Count = a.X;
  public static method operator <>(a: Bag, b: Array<int>): bool => b.Count <> a.X;
end Bag;
public class Program
  public static method Main(): int
    var b := new Bag(1);
    Console.WriteLine((b = [1]).ToString());
    return 0;
  end Main;
end Program;
