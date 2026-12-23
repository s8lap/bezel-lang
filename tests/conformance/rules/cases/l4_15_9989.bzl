//! case: l4_15_9989
//! doc: stdlib
//! section: 4.15
//! title: Count is not a member of a span
//! rule: public record ReadOnlySpan<T>(Buffer: OwningBuffer<T>, Start: int, Length: int)
//! cites: 4.15
//! expect: reject
//! diagnostic: no member `Count`
//! issue: 11125
//! notes: Harvested by R49 harvest4 from rv-10917. Trace: a span declares Length and no Count.
module Conf;
import System;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    using var buf := new OwningBuffer<int>(4);
    var sp := buf.AsSpan();
    Console.WriteLine(sp.Count);
    return 0;
  end Main;
end Program;
