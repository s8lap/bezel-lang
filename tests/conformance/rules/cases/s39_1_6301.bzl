//! case: s39_1_6301
//! doc: spec
//! section: 39.1
//! title: a method reference over a scope-bound local may not be assigned to an enclosing local
//! rule: A borrow may not be assigned to a local whose scope strictly encloses the borrow's source's scope
//! cites: 39.1, 27.6
//! expect: reject
//! diagnostic: would outlive its source
//! notes: r49-10910c corpus-candidates/s39_1_ncref_outer_local_builtin.bzl.
//!   The source set is read off the form the flow analysis traces it to: §39.1's provenance clause 2, "A method reference contributes its bound receiver's source, as a capture", and §27.6's "the instance is captured at formation -- by reference for class- or interface-typed receivers", so `c?.Cancel` carries `c`, whose scope is the inner block; `f` is declared in the enclosing block, which strictly encloses it.

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    var f: (() -> ())? := null;
    if true then
      using var c: CancellationTokenSource? := new CancellationTokenSource();
      f := c?.Cancel;
    end if;
    if f <> null then f(); end if;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
