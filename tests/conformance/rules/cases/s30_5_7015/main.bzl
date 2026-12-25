//! case: s30_5_7015
//! doc: spec
//! section: 30.5
//! title: an IMPORTED `OwningTask<T>` awaited twice raises InvalidOperationException
//! rule: a second award reachable only at run time — through a field, a slot or
//!   another binding, or on a path the first award does not dominate — raises
//!   `InvalidOperationException`
//! cites: 30.5, 2.8.2
//! expect: run
//! issue: 11443
//! output: first
//!   caught=10
//! notes: Harvested from the #11443 review's corpus-candidates
//!   (s30_5_11443_imported_owning_task_await_twice). The task is reached
//!   through a property over a field, so the second award is reachable only at
//!   run time and raises InvalidOperationException; the catch arm counts it.
module Conf;
import Lib;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  public static async method Main(): Task<int>
    var caught: int := 0;
    using var b := new Bx();
    try
      using var c1 := await b.Value;
      Console.WriteLine("first");
    catch
      InvalidOperationException => do caught := caught + 1; end,
    end try;
    try
      using var c2 := await b.Value;
      Console.WriteLine("second");
    catch
      InvalidOperationException => do caught := caught + 10; end,
    end try;
    Console.WriteLine("caught=" + caught.ToString());
    return 0;
  end Main;
end Program;
