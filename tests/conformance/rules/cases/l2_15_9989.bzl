//! case: l2_15_9989
//! doc: stdlib
//! section: 2.15
//! title: a user exception class does not gain SerializationException's Offset
//! rule: `SerializationException` locates the fault through its declared surface — `Offset` for the binary format, `Line`/`Column` for JSON; the other format's properties are `null` on each instance
//! cites: 2.15, 2.17
//! expect: reject
//! diagnostic: Offset
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe
//!   l3_non_ser_rejects_offset. Offset is a declared member of SerializationException only; E1
//!   derives from Exception and declares none, so e.Offset on an E1 is an unknown member.
//!   Twin: reading e.Message compiles. Single error site: the e.Offset read.
module Conf;

public class E1: Exception
  public constructor(message: string) base(message);
  end constructor;
end E1;

public class Program
  public static method Main()
    try
      throw new E1("x");
    catch
      var e: E1 => Console.WriteLine(e.Offset = null)
    end;
  end Main;
end Program;
