//! case: s8_3_9922
//! doc: spec
//! section: 8.3
//! title: a choice method that calls this.Equals is true exactly for the same case with equal payloads
//! rule: The generated `=` is true exactly when both operands have the same active case and every
//!   corresponding payload compares equal by its type's `=`
//! cites: 35.7, 8.3
//! expect: run
//! output: True
//!   False
//!   False
//! notes: Harvested from the #9403 review (r43-rev-m209-9403, probe d_dictkey). Same case and equal payload
//!   gives True; a different payload or a different case gives False.
module Conf;

public choice Ch
  One(v: int), Two;

  public method Same(o: Ch): bool => this.Equals(o);
end Ch;

public class Program
  public static method Main(): int
    var a: Ch := Ch.One(1);
    Console.WriteLine(a.Same(Ch.One(1)));
    Console.WriteLine(a.Same(Ch.One(2)));
    Console.WriteLine(a.Same(Ch.Two));
    return 0;
  end Main;
end Program;
