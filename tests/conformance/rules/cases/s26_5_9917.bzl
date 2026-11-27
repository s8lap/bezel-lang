//! case: s26_5_9917
//! doc: spec
//! section: 26.5
//! title: a private own function-typed field Count makes m.Count() an error, with no extension fall
//!   back
//! rule: instance resolution is committed and extension blocks are **never consulted** for that name on
//!   that receiver
//! cites: 26.5, 13.1
//! expect: reject
//! diagnostic: private
//! notes: Harvested from the #9491 review (r43-rev-c105-9491-ff3, probe e06_private). Rule 1 blocks by
//!   name regardless of accessibility, and the failed committed lookup 'does not fall back to an
//!   extension'. Accepting twin: s26_5_9911 (the same field public).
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
  private readonly Count: () -> int;
  public constructor() Count := lambda() => 42; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end My;
public class Program
  public static method Main()
    var m := new My();
    Console.WriteLine(m.Count());
  end Main;
end Program;
