//! case: s23_4_6601
//! doc: spec
//! section: 23.4
//! title: a type parameter bound to a type that declares an indexer reads the element
//! rule: An indexer is a property whose name is replaced by a
//!   parameter list in square brackets. ... public property [i:
//!   int]: T;
//! cites: 23.4, 4.4
//! expect: run
//! stdout: 7
module Conf;
// trace: The bound the monomorphization binds T to is Array<int>, which declares the indexer property [i: int]: T; the index resolves and reads the element 7.
import System.Collections.Generic;

public class Program
  public static method At<T>(x: T): int
    var v: int := x[0];
    return v;
  end At;
  public static method Main()
    Console.WriteLine(At<Array<int>>([7, 8, 9]));
  end Main;
end Program;
