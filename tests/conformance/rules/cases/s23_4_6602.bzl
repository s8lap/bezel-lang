//! case: s23_4_6602
//! doc: spec
//! section: 23.4
//! title: a type parameter bound to a type that declares no indexer names no member at the index
//! rule: An indexer is a property whose name is replaced by a
//!   parameter list in square brackets. ... Where neither rule 1
//!   nor this search supplies the name, nothing supplies it: the
//!   access names no member and is a compile error at the name,
//!   the diagnostic naming the receiver's static type
//! cites: 23.4, 26.5, 4.11
//! expect: reject
//! diagnostic: indexer
module Conf;
// trace: The bound is Stack<Box>, which declares no indexer; the access names no member and is a compile error at the name.
import System.Collections.Generic;

public class Box
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Box;

public class Program
  public static method At<T>(x: T): int
    var v: int := x[0].V;
    return v;
  end At;
  public static method Main()
    var a: Stack<Box> := [new Box(7)];
    Console.WriteLine(At<Stack<Box>>(a));
  end Main;
end Program;
