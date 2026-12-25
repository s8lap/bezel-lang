//! case: s41_1_6401
//! doc: spec
//! section: 41.1
//! title: Drain yields owned values, so the drained element may be disposed
//! rule: `Drain(): IOwningEnumerable<T>` returns an iterable that drains the source as it is iterated ... Its static type selects §29.2's owning path ... yields owned values and the §37.5 discharge rules apply in the loop body
//! cites: 41.1, 29.2
//! expect: run
//! stdout: drop
//! notes: r49-m78-11325 corpus-candidates/drain_iteration_owned_element_11325.bzl.
//!   The drained element is owned, so the disposal inside the loop body is
//!   admitted; the element's destructor prints "drop", which is the first
//!   line of standard output.

module Conf;
import System;
import System.Collections.Generic;
public class I
  public N: int := 7;
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;
public class Program
  public static method Main(): int
    using var a := new OwningArray<I>();
    a.Add(new I());
    for var x in a.Drain() do x.Dispose(); end for;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
