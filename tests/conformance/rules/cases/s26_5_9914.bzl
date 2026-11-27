//! case: s26_5_9914
//! doc: spec
//! section: 26.5
//! title: an inherited function-typed field Count wins over the extension; Sum stays an extension
//! rule: instance resolution is committed and extension blocks are **never consulted** for that name on
//!   that receiver
//! cites: 26.5, 27.7
//! expect: run
//! output: 42
//!   5
//! notes: Harvested from the #9491 review (r43-rev-c105-9491-ff3, probe e02_base_fnfield). The
//!   name-keyed rule: Count is blocked by the base's field, Sum (no instance member of that name) still
//!   reaches the stdlib extension and sums the one element 5. Pre-FF3 Count answered 1.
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
public class B
  public readonly Count: () -> int;
  public constructor() Count := lambda() => 42; end constructor;
end B;
public class My: B, IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end My;
public class Program
  public static method Main()
    var m := new My();
    Console.WriteLine(m.Count());
    Console.WriteLine(m.Sum());
  end Main;
end Program;
