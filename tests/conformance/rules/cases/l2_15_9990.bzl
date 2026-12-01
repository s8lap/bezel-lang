//! case: l2_15_9990
//! doc: stdlib
//! section: 2.15
//! title: the built-in Exception does not gain SerializationException's Line
//! rule: `SerializationException` locates the fault through its declared surface — `Offset` for the binary format, `Line`/`Column` for JSON; the other format's properties are `null` on each instance
//! cites: 2.15, 2.17
//! expect: reject
//! diagnostic: Line
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe
//!   l4_exception_rejects_line. Line is a declared member of SerializationException only; the
//!   built-in Exception declares none, so e.Line on an Exception is an unknown member. Single
//!   error site: the e.Line read.
module Conf;

public class Program
  public static method Main()
    try
      throw new Exception("x");
    catch
      var e: Exception => Console.WriteLine(e.Line = null)
    end;
  end Main;
end Program;
