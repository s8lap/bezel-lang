//! case: s39_1_6304
//! doc: spec
//! section: 39.1
//! title: a method reference over an owned parameter may not be returned
//! rule: While its source set is non-empty, a function value may not be stored in a field, in any collection, in a property or indexer, or through an `out` or `ref` parameter, may not be returned from the enclosing method (by `return`, or by `yield return` in an iterator, whose element type announces no source set either), and may not reach a set-erasing position.
//! cites: 39.1, 27.6
//! expect: reject
//! diagnostic: whose source is disposed at scope end
//! notes: r49-10910c corpus-candidates/s39_1_ref_over_owned_parameter_returned_builtin.bzl.
//!   The returned function value is the method reference `c.ToString`, whose source set is the owned parameter's -- §39.1's provenance clause 1, "a captured owned local its enclosing scope", read with clause 2 -- so the set is non-empty and the sink rule refuses the return.

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Program
  static method Mk(owned c: StringBuilder): () -> string return c.ToString; end Mk;
  public static method Main(): int
    var f := Program.Mk(new StringBuilder("a"));
    Console.WriteLine(f());
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
