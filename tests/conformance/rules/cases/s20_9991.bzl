//! case: s20_9991
//! doc: spec
//! section: 20
//! title: an unnarrowed nullable branch makes the common type nullable (int return rejected)
//! rule: the common type of branch types A and B is whichever of the two the other implicitly converts into
//! cites: 20, 5.1, 7.4
//! expect: reject
//! diagnostic: common type
//! issue: 6698
//! notes: Harvested from the rev-m73 (#6698) review (probe c02_if_unnarrowed_param_reject). Spec-decided from 20 and 7.4 v0.361. Accepting twin: s7_11_9990 (the same shape under an enclosing null test).
module Conf;
// trace: q is an int? parameter that no null test has narrowed, so its branch type is int?; int converts into int? and not the reverse, so the common type is int?; the method returns int, so int? is rejected.
public class Program
  public static method F(q: int?): int
    return (if true then q else 7);
  end F;

  public static method Main()
    Console.WriteLine(F(1));
  end Main;
end Program;
