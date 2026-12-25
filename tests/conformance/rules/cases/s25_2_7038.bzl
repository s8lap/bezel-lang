//! case: s25_2_7038
//! doc: spec
//! section: 25.2
//! title: a collection literal at the FIRST operand of an operator is typed at the first parameter type
//! rule: At least one parameter of an operator overload must be the declaring type; a
//!   binary overload may pair the declaring type with any other type in either position
//!   ... Parameters match operands in order — there is no automatic commutation
//! cites: 25.2, 22.6, 15.4
//! expect: run
//! output: 2\nTrue
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (rv-11319c's operator-in-either-position shape). The overload pairs the
//!   declaring type with the collection type in the FIRST position, and the
//!   parameters match the operands in order, so the literal is typed at the
//!   first parameter type.
module Conf;
import System;
import System.Collections.Generic;
public record Bag(X: int)
  public static method operator =(a: Array<int>, b: Bag): bool
    Console.WriteLine(a.Count.ToString());
    return a.Count = b.X;
  end operator =;
  public static method operator <>(a: Array<int>, b: Bag): bool => a.Count <> b.X;
end Bag;
public class Program
  public static method Main(): int
    var b := new Bag(2);
    Console.WriteLine(([1, 2] = b).ToString());
    return 0;
  end Main;
end Program;
