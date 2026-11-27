//! case: s26_5_9911
//! doc: spec
//! section: 26.5
//! title: an own function-typed field Count and an own function-typed property First win over
//!   extensions
//! rule: instance resolution is committed and extension blocks are **never consulted** for that name on
//!   that receiver
//! cites: 26.5, 27.7
//! expect: run
//! output: 42
//!   77
//! notes: Harvested from the #9491 review (r43-rev-c105-9491-ff3, probe d01b_fnfield_nosum). `Count`
//!   and `First` are names the stdlib extensions on IEnumerable<int> also use; the class declares its
//!   own function-typed members of those names, so resolution commits to them (27.7: a function-typed
//!   field or property is callable). Pre-FF3 the extension answered (1, 5).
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
  public readonly Count: () -> int;
  public property First: () -> int => lambda() => 77;
  public constructor() Count := lambda() => 42; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end My;
public class Program
  public static method Main()
    var m := new My();
    Console.WriteLine(m.Count());
    Console.WriteLine(m.First());
  end Main;
end Program;
