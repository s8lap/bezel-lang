//! case: l2_15_9991
//! doc: stdlib
//! section: 2.15
//! title: a bare Line inside a user exception subclass does not resolve to SerializationException's
//!   property
//! rule: `SerializationException` locates the fault through its declared surface — `Offset` for the binary format, `Line`/`Column` for JSON; the other format's properties are `null` on each instance
//! cites: 2.15, 2.17
//! expect: reject
//! diagnostic: Line
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe
//!   l6_bare_in_non_ser_subclass. E1 derives from Exception, not SerializationException, so
//!   the bare name Line in its method body resolves to nothing. Single error site: the bare
//!   Line.
module Conf;

public class E1: Exception
  public constructor(message: string) base(message);
  end constructor;
  public method L(): bool
    return Line = null;
  end L;
end E1;

public class Program
  public static method Main()
    Console.WriteLine(new E1("x").L());
  end Main;
end Program;
