//! case: s20_9902
//! doc: spec
//! section: 20
//! title: a case over a nullable function arm, a function arm and a null arm is a nullable function
//! rule: A bare `null` branch likewise imposes no constraint of its own: it target-types to the **nullable form**
//!   of the other branches' common type
//! cites: 20, 19, 27.2, 7.4
//! expect: run
//! output: null
//!   201
//! notes: Harvested from the #9430 review (r43-rev-m181-9430, p06_nullablearm). Arm types ((int) -> int)?, (int)
//!   -> int and bare null fold to ((int) -> int)?. First case: k is 0, so arm 0 selects h.NF, which is null:
//!   prints null. Then h.NF is assigned a function adding 200 and the second case selects it again: 1 + 200 =
//!   201.
module Conf;

public class Holder
  public F: (int) -> int;
  public NF: ((int) -> int)? := null;

  public constructor()
    F := lambda(x: int): int => x + 100;
  end constructor;
end Holder;

public class Program
  public static method Main()
    var k := 0;
    var h := new Holder();
    var a := (case k of 0 => h.NF, 1 => h.F, _ => null);
    if a <> null then
      Console.WriteLine(a(1));
    else
      Console.WriteLine("null");
    end if;
    h.NF := lambda(x: int): int => x + 200;
    var b := (case k of 0 => h.NF, _ => null);
    if b <> null then
      Console.WriteLine(b(1));
    else
      Console.WriteLine("null");
    end if;
  end Main;
end Program;
