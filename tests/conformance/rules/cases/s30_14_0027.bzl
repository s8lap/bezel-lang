//! case: s30_14_0027
//! doc: spec
//! section: 30.14
//! title: the standard library's value records are sendable
//! rule: `DateTime`, `TimeSpan`, `DateOnly`, `TimeOnly`, `Guid` and `Range<T>` hold primitives and enums only and are sendable
//! cites: 30.14, 14.2
//! expect: run
//! stdout: ok
//! issue: 10002
module Conf;

public class K<T> where T: sendable
end K;

public class Program
  public static method Main()
    using var a := new K<DateTime>();
    using var b := new K<TimeSpan>();
    using var c := new K<DateOnly>();
    using var d := new K<TimeOnly>();
    using var e := new K<Guid>();
    using var f := new K<Range<int>>();
    Console.WriteLine("ok");
  end Main;
end Program;
