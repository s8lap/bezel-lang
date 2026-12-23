//! case: l4_14_9990
//! doc: stdlib
//! section: 4.14
//! title: an imported read-only span cannot be written through its indexer
//! rule: The declaration's surface mirrors `Span<T>`'s but exposes only the
//!   read-side operations.
//! cites: 4.14
//! expect: reject
//! diagnostic: cannot assign through a read-only span indexer
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: ReadOnlySpan declares a get-only indexer, and Get returns one across the module boundary.
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
import System.Threading;
import System.Interop;
import Lib;
public class C
  public static method Main(): int
    using var h := new Lib.H0();
    var v := h.Get();
    v[0] := 99;
    Console.WriteLine(h.Get()[0]);
    return 0;
  end Main;
end C;
