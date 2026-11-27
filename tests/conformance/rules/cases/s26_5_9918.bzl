//! case: s26_5_9918
//! doc: spec
//! section: 26.5
//! title: an own int field Count makes m.Count() an error, with no fall back to the Count extension
//! rule: instance resolution is committed and extension blocks are **never consulted** for that name on
//!   that receiver
//! cites: 26.5, 27.7
//! expect: reject
//! diagnostic: cannot call
//! notes: Harvested from the #9491 review (r43-rev-c105-9491-ff3, probe e09_int_field; the probe's
//!   m.Count field read is dropped). The member exists with the name, so extension blocks are never
//!   consulted, and an int is not callable. Accepting twin: s26_5_9911 (the field function-typed).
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
  public Count: int := 3;
  public constructor() end constructor;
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
