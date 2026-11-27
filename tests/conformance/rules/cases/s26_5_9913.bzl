//! case: s26_5_9913
//! doc: spec
//! section: 26.5
//! title: an own function-typed field inherited from a generic base class wins over the Count extension
//! rule: instance resolution is committed and extension blocks are **never consulted** for that name on
//!   that receiver
//! cites: 26.5, 27.7
//! expect: run
//! stdout: 42
//! notes: Harvested from the #9491 review (r43-rev-c105-9491-ff3, probe e01_generic_base). Rule 1 reads
//!   the declared type 'or any base type'; here the base is the generic GB<int>. Pre-FF3 the extension
//!   answered (1).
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
public class GB<T>
  public readonly Count: () -> int;
  public constructor() Count := lambda() => 42; end constructor;
end GB;
public class My: GB<int>, IEnumerable<int>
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
