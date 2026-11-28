//! case: s26_5_9711
//! doc: spec
//! section: 26.5
//! title: static properties of built-in types stay reachable through the type name
//! rule: the rest of the chain resolves against that type's members, declared or inherited (a nested
//!   type, an enum constant, a static member
//! cites: 2.7, 26.5, stdlib 2.4, 2.5, 6.4
//! expect: run
//! output: 0
//!   True
//!   True
//!   True
//!   False
//! notes: Harvested from the #9541 review (r43-rev-c238-9541, probe s01, trimmed to the statics whose
//!   values the stdlib pins: TimeSpan.Zero is FromTicks(0); MaxValue/MinValue are
//!   FromTicks(long.MaxValue/long.MinValue); CancellationToken.None is a token no one cancelled).
//!   Boundary of the #9541 refusal: every static readonly property of the affected built-in heads
//!   must stay admitted.
module Conf;

public class Program
  public static method Main()
    Console.WriteLine(TimeSpan.Zero.Ticks);
    Console.WriteLine(TimeSpan.MaxValue.Ticks > 0);
    Console.WriteLine(TimeSpan.MinValue.Ticks < 0);
    Console.WriteLine(DateTime.MinValue.CompareTo(DateTime.MaxValue) < 0);
    Console.WriteLine(CancellationToken.None.IsCancellationRequested);
  end Main;
end Program;
