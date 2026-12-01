//! case: s2_7_9901
//! doc: spec
//! section: 2.7
//! title: a write to a positional record component through the type name is rejected
//! rule: If `A` resolves to a *type*, the rest of the chain resolves against that type's members
//! cites: 2.7, 26.5, 27.6
//! expect: reject
//! diagnostic: R.X
//! notes: Harvested from the gf2 review (r43-rev-c309-gf2, probe p2309). X is an instance property
//!   of the positional record R; R.X resolves against R's nested types, enum constants and
//!   static members only, so it names no member and the assignment is an error at the name.
//!   Delete test: without the R.X line the program compiles. Single error site: the R.X
//!   assignment.
module Conf;

public record R(X: int, Y: int);

public class Program
  public static method Main()
    var r := new R(1, 2);
    R.X := 99;
    Console.WriteLine(r.X);
  end Main;
end Program;
