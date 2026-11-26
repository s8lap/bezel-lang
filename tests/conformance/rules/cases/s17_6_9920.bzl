//! case: s17_6_9920
//! doc: spec
//! section: 17.6
//! title: decrementing Span.Length is rejected: it is a read-only location
//! rule: Read-only locations cannot be incremented.
//! cites: 17.6, 9.4, 4.14
//! expect: reject
//! diagnostic: read-only
//! issue: 9271
module Conf;

public class Program
  public static method Main()
    using var b := new OwningBuffer<byte>(4);
    var s := b.AsSpan();
    s.Length--;
  end Main;
end Program;
