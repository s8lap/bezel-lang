//! case: s9_4_9920
//! doc: spec
//! section: 9.4
//! title: a compound assignment to Span.Length is rejected: positional-record properties are read-only
//! rule: Properties auto-generated from positional fields are read-only.
//! cites: 9.4, 6.6, 4.14
//! expect: reject
//! diagnostic: read-only
//! issue: 9271
module Conf;

public class Program
  public static method Main()
    using var b := new OwningBuffer<byte>(4);
    var s := b.AsSpan();
    s.Length += 1;
  end Main;
end Program;
