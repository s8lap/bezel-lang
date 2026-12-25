//! case: s30_5_7014
//! doc: spec
//! section: 30.5
//! title: an IMPORTED `OwningTask<T>` awaited into a `using var` is admitted and runs
//! rule: the owned binding forms are `using var x := await ...` (the canonical form;
//!   `await using var x := await ...` for an asynchronously-disposable result) and
//!   `var x := await ...`, which introduces an owned local of class type T under
//!   §37.5's standard discharge rules from the binding point forward
//! cites: 30.5, 2.8.2, 37.5
//! expect: run
//! issue: 11443
//! output: 1
//! notes: Harvested from the #11443 review's corpus-candidates
//!   (s30_5_11443_imported_owning_task_using_var). The canonical owned binding
//!   form of the Pattern B await, at the imported spelling: the await mints the
//!   owned result and the `using var` binding discharges it.
module Conf;
import Lib;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Program
  public static async method Main(): Task<int>
    using var b := new Bx();
    using var c := await b.Value;
    Console.WriteLine(c.N);
    return 0;
  end Main;
end Program;
