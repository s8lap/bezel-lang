//! case: s26_5_9912
//! doc: spec
//! section: 26.5
//! title: own function-typed fields named Where and ToArray win over the lazy-operator extensions
//! rule: instance resolution is committed and extension blocks are **never consulted** for that name on
//!   that receiver
//! cites: 26.5, 27.7
//! expect: run
//! output: 101
//!   3
//! notes: Harvested from the #9491 review (r43-rev-c105-9491-ff3, probe d04_fnfield_lazy). The lazy-arm
//!   twin of s26_5_9911: `Where` and `ToArray` are stdlib extension names; the class's own
//!   function-typed fields take them. Pre-FF3 this aborted the compiler (IR verification failure).
module Conf;

public class OneShot: IEnumerator<int>
  private _started: bool := false;
  public constructor() end constructor;
  public method MoveNext(): bool
    if _started then return false; end;
    _started := true;
    return true;
  end MoveNext;
  public property Current: int => 5;
end OneShot;
public class My: IEnumerable<int>
  public readonly Where: (int) -> int;
  public readonly ToArray: () -> int;
  public constructor() Where := lambda(n) => n + 100; ToArray := lambda() => 3; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end My;
public class Program
  public static method Main()
    var m := new My();
    Console.WriteLine(m.Where(1));
    Console.WriteLine(m.ToArray());
  end Main;
end Program;
