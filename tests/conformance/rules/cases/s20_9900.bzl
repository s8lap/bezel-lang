//! case: s20_9900
//! doc: spec
//! section: 20
//! title: a case with a function arm and a null arm is a nullable function and is called after a null test
//! rule: A bare `null` branch likewise imposes no constraint of its own: it target-types to the **nullable form**
//!   of the other branches' common type
//! cites: 20, 19, 27.2, 7.4
//! expect: run
//! stdout: 101
//! notes: Harvested from the #9430 review (r43-rev-m181-9430, p01_issue, the issue's own repro). 19 types the case
//!   as the left-fold of its arm types under 20's common-type rule; the null arm target-types to the nullable
//!   form, so a has type ((int) -> int)?. k is 0, so the first arm is selected: a(1) is 1 + 100 = 101. The
//!   call sits in the true branch of a null test (7.4).
module Conf;

public class Program
  public static method Main()
    var k := 0;
    var f: (int) -> int := lambda(x: int): int => x + 100;
    var a := (case k of 0 => f, _ => null);
    if a <> null then
      Console.WriteLine(a(1));
    end if;
  end Main;
end Program;
