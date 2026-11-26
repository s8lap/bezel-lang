//! case: s20_9903
//! doc: spec
//! section: 20
//! title: a case with a function arm and a null arm is returned as a nullable function
//! rule: A bare `null` branch likewise imposes no constraint of its own: it target-types to the **nullable form**
//!   of the other branches' common type
//! cites: 20, 19, 27.2, 7.4
//! expect: run
//! output: 101
//!   null
//! notes: Harvested from the #9430 review (r43-rev-m181-9430, p07_return). The case joins to ((int) -> int)?, the
//!   declared return type. Pick(h, 0) selects h.F (a(1) is 101); Pick(h, 1) selects the null arm (prints
//!   null).
module Conf;

public class Holder
  public F: (int) -> int;
  public NF: ((int) -> int)? := null;

  public constructor()
    F := lambda(x: int): int => x + 100;
  end constructor;
end Holder;

public class Program
  public static method Pick(h: Holder, k: int): ((int) -> int)?
    return (case k of 0 => h.F, _ => null);
  end Pick;

  public static method Main()
    var h := new Holder();
    var a := Pick(h, 0);
    var b := Pick(h, 1);
    if a <> null then
      Console.WriteLine(a(1));
    end if;
    if b = null then
      Console.WriteLine("null");
    end if;
  end Main;
end Program;
