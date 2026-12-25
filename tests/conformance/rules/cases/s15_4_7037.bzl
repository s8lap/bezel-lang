//! case: s15_4_7037
//! doc: spec
//! section: 15.4
//! title: a collection literal at an operator's operand in an iterator body is typed at the parameter type
//! rule: A collection literal has no standalone type. It is well-typed only in a
//!   context that provides the target type: a type annotation, or the parameter type of
//!   a method call.
//! cites: 15.4, 22.6, 25.2
//! expect: run
//! output: True\nFalse
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (op_iterator). The literal is typed at the candidate's parameter type in
//!   the iterator body: the two-element array equals the record's X of 2 and
//!   the one-element array does not.
module Conf;
import System;
import System.Collections.Generic;
public record Bag(X: int)
  public static method operator =(a: Bag, b: Array<int>): bool => b.Count = a.X;
  public static method operator <>(a: Bag, b: Array<int>): bool => b.Count <> a.X;
end Bag;
public class A
  public static method It(): owned IEnumerable<bool>
    yield return new Bag(2) = [1, 2];
    yield return new Bag(2) = [1];
  end It;
end A;
public class Program
  public static method Main(): int
    for var v in A.It() do Console.WriteLine(v.ToString()); end for;
    return 0;
  end Main;
end Program;
