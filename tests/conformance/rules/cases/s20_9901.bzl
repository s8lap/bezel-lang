//! case: s20_9901
//! doc: spec
//! section: 20
//! title: a case whose FIRST arm is null still joins to the nullable function type
//! rule: A bare `null` branch likewise imposes no constraint of its own: it target-types to the **nullable form**
//!   of the other branches' common type
//! cites: 20, 19, 27.2, 7.4
//! expect: run
//! output: null
//!   101
//! notes: Harvested from the #9430 review (r43-rev-m181-9430, p05_nullfirst). The null arm leads, then a function
//!   arm: the left-fold still gives ((int) -> int)?. k is 0: the first case selects the null arm (prints
//!   null); the second (arm patterns 1 and _) selects the `_` arm h.F, and h.F(1) is 101. Only the selected
//!   arm is evaluated (19).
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
    var a := (case k of 0 => null, _ => h.F);
    if a <> null then
      Console.WriteLine(a(1));
    else
      Console.WriteLine("null");
    end if;
    var b := (case k of 1 => null, _ => h.F);
    if b <> null then
      Console.WriteLine(b(1));
    else
      Console.WriteLine("null");
    end if;
  end Main;
end Program;
