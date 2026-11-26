//! case: s9_5_9945
//! doc: spec
//! section: 9.5
//! title: with(Buffer := other) on a Span views the replacement buffer and keeps Start and Length
//! rule: All other fields keep their values from the source record.
//! cites: 9.5, stdlib 4.14
//! expect: run
//! output: 1 2 4
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, p04 and the b08 replacement shape). Buffer is
//!   the first positional component of Span<T> (stdlib 4.14). Trace: b[0] = 1 and c[0] = 2; `u` takes
//!   Buffer from `c` and keeps s's Start 0 and Length 4, so u[0] = c[0] = 2, u.Length = 4, and the source
//!   `s` still reads b: s[0] = 1. Both buffers are the owning locals; the spans only view them.
module Conf;

public class Program
  public static method Main()
    using var b := new OwningBuffer<int>(4);
    using var c := new OwningBuffer<int>(8);
    var s := b.AsSpan();
    var s2 := c.AsSpan();
    s[0] := 1;
    s2[0] := 2;
    var u := s with(Buffer := c);
    Console.WriteLine($"{s[0]} {u[0]} {u.Length}");
  end Main;
end Program;
