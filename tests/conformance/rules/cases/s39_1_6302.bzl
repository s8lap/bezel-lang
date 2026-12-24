//! case: s39_1_6302
//! doc: spec
//! section: 39.1
//! title: a borrow of a scope-bound local may not be stored into a field
//! rule: A borrow may be stored in a field of an object only if the borrow's source provably outlives that object.
//! cites: 39.1, 27.6
//! expect: reject
//! diagnostic: would outlive its source
//! notes: r49-10910c corpus-candidates/s39_1_ncref_field_store_builtin.bzl.
//!   The store is of a borrow of `c`, whose scope is the inner block; the field of `h` outlives it. §39.1's provenance clause 2 applies to the method reference `c?.Cancel`.

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Hk public F: (() -> ())? := null; end Hk;
public class Program
  public static method Main(): int
    using var h := new Hk();
    if true then
      using var c: CancellationTokenSource? := new CancellationTokenSource();
      h.F := c?.Cancel;
    end if;
    var g := h.F;
    if g <> null then g(); end if;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
