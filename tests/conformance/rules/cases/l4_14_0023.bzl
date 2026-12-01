//! case: l4_14_0023
//! doc: stdlib
//! section: 4.14
//! title: reading IsEmpty on Span and ReadOnlySpan over an empty and a non-empty buffer
//! rule: public property IsEmpty: bool => Length = 0;
//! cites: 4.14, 23.2
//! expect: run
//! output: True
//!   False
//!   True
//!   False
//! notes: Admitting twin of l4_14_0021 and l4_14_0022, from the #9465 review (probe a01_read_span_isempty).
//!   Trace. A buffer of length 0 gives a span of Length 0, so IsEmpty = (0 = 0) is True; a buffer of length 4
//!   gives False. Lines: Span over the empty buffer, Span over the 4-buffer, ReadOnlySpan over the empty
//!   buffer, ReadOnlySpan over the 4-buffer.
module Conf;

public class Program
  public static method Main()
    using var e := new OwningBuffer<byte>(0);
    using var f := new OwningBuffer<byte>(4);
    var s0 := e.AsSpan();
    var s4 := f.AsSpan();
    var r0 := e.AsReadOnlySpan();
    var r4 := f.AsReadOnlySpan();
    Console.WriteLine(s0.IsEmpty);
    Console.WriteLine(s4.IsEmpty);
    Console.WriteLine(r0.IsEmpty);
    Console.WriteLine(r4.IsEmpty);
  end Main;
end Program;
