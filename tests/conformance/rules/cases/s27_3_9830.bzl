//! case: s27_3_9830
//! doc: spec
//! section: 27.3
//! title: a lambda returning the record receiver does not fit a function type returning int
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 9.4, 5.1
//! expect: reject
//! diagnostic: lambda
//! notes: Harvested from the #9560 review (r43-rev-m246-9560, p9_wrongtype). The body `this` has the record's
//!   type, which neither equals nor implicitly converts to `int` (5.1), so the lambda is a compile error at
//!   the position. Accepting twin: s9_4_9930, the same body at the matching return type.
module Conf;

public record N(Age: int)
  public method Bad(): () -> int => lambda() => this;
end N;

public class Program
  public static method Main()
    Console.WriteLine(1);
  end Main;
end Program;
