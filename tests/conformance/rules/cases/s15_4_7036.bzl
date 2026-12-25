//! case: s15_4_7036
//! doc: spec
//! section: 15.4
//! title: a collection literal at an operator's operand may hold an awaited element
//! rule: A collection literal has no standalone type. It is well-typed only in a
//!   context that provides the target type: a type annotation, or the parameter type of
//!   a method call.
//! cites: 15.4, 22.6, 25.2
//! expect: run
//! output: True
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (op_async_element). The literal's elements are typed at the candidate's
//!   element type in the awaiting body: the awaited element is an `int` of
//!   value 2, so the array has two elements and the operator answers true.
module Conf;
import System;
import System.Collections.Generic;
public record Bag(X: int)
  public static method operator =(a: Bag, b: Array<int>): bool => b.Count = a.X;
  public static method operator <>(a: Bag, b: Array<int>): bool => b.Count <> a.X;
end Bag;
public class A
  public static async method V(): Task<int>
    return 2;
  end V;
  public static async method Go(b: Bag): Task<bool>
    var x := 1;
    return b = [x, await A.V()];
  end Go;
end A;
public class Program
  public static async method Main(): Task<int>
    var r := await A.Go(new Bag(2));
    Console.WriteLine(r.ToString());
    return 0;
  end Main;
end Program;
