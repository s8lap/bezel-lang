//! case: s9_4_9922
//! doc: spec
//! section: 9.4
//! title: assigning Length of a Span reached through a property chain is rejected
//! rule: Properties auto-generated from positional fields are read-only.
//! cites: 9.4, 4.14, 23.1
//! expect: reject
//! diagnostic: read-only
//! issue: 9271
module Conf;

public class Holder
  public property Sp: Span<byte>;

  public constructor(b: OwningBuffer<byte>)
    Sp := b.AsSpan();
  end constructor;

  public method Grow()
    this.Sp.Length := 3;
  end Grow;
end Holder;

public class Program
  public static method Main()
  end Main;
end Program;
