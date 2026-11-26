//! case: s22_5_9925
//! doc: spec
//! section: 22.5
//! title: a record method default that names no instance state is admitted and the body reads a component
//! rule: be a literal, constant, or `default(T)`
//! cites: 22.5, 9.1
//! expect: run
//! stdout: 10
//! notes: Written for the #9488 family from the probe r04 shape (r43-rev-m210-9488): the accepting twin of
//!   s22_5_9927 with the same record. 3 + 7 = 10.
module Conf;

public record P(X: int)
  public method M(a: int := 3): int => a + this.X;
end P;

public class Program
  public static method Main(): int
    var k := new P(7);
    Console.WriteLine(k.M());
    return 0;
  end Main;
end Program;
