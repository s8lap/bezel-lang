//! case: s39_1_6303
//! doc: spec
//! section: 39.1
//! title: a capture-bearing function value may not be written through an out parameter
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a property or indexer, or through an `out` or `ref` parameter, may not be returned from the enclosing method (by `return`, or by `yield return` in an iterator, whose element type announces no source set either), and may not reach a set-erasing position.
//! cites: 39.1, 27.6
//! expect: reject
//! diagnostic: would outlive its source
//! notes: r49-10910c corpus-candidates/s39_1_ncref_out_parameter_builtin.bzl.
//!   The function value written through the `out` parameter is the method reference `c?.Cancel`, whose source set is `c`'s (provenance clause 2), so the set is non-empty and the sink rule refuses the write.

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Program
  static method Mk(out f: (() -> ())?) using var c := new CancellationTokenSource(); f := c?.Cancel; end Mk;
  public static method Main(): int
    Program.Mk(out var g);
    if g <> null then g(); end if;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
