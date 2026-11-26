//! case: s31_4_9922
//! doc: spec
//! section: 31.4
//! title: a record implementing an interface two levels below IFailure is rejected
//! rule: Only an `Exception`-derived class: a record, an enum, a choice, or a class outside
//!   the `Exception` family that lists `IFailure`, or an interface extending it, is a
//!   compile error at the declaration.
//! cites: 31.4
//! expect: reject
//! diagnostic: exception-derived class
//! issue: 8416
module Conf;

public interface IT: IFailure
end IT;

public interface IT2: IT
end IT2;

public record Reading(Value: int): IT2;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
