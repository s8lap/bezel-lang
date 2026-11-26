//! case: s20_9904
//! doc: spec
//! section: 20
//! title: a case with a generic function arm and a null arm joins to the nullable generic function type
//! rule: A bare `null` branch likewise imposes no constraint of its own: it target-types to the **nullable form**
//!   of the other branches' common type
//! cites: 20, 19, 27.2, 7.4
//! expect: run
//! stdout: 103
//! notes: Harvested from the #9430 review (r43-rev-m181-9430, p12_generic). Inside Apply<T> the case's arms are a
//!   (T) -> T parameter and null, so a has type ((T) -> T)?; k is 0, so the function arm is selected. At T =
//!   int, Apply<int>(h.F, 3) is 3 + 100 = 103 (returned as int?, then printed).
module Conf;

public class Holder
  public F: (int) -> int;
  public NF: ((int) -> int)? := null;

  public constructor()
    F := lambda(x: int): int => x + 100;
  end constructor;
end Holder;

public class Program
  public static method Apply<T>(f: (T) -> T, x: T): T?
    var k := 0;
    var a := (case k of 0 => f, _ => null);
    if a <> null then
      return a(x);
    end if;
    return null;
  end Apply;

  public static method Main()
    var h := new Holder();
    var r := Apply<int>(h.F, 3);
    if r <> null then
      Console.WriteLine(r);
    end if;
  end Main;
end Program;
