//! case: s26_5_9916
//! doc: spec
//! section: 26.5
//! title: a user extension on the class wins over the stdlib extension of its name; other names stay
//!   stdlib
//! rule: Extensions on the most specific type are preferred
//! cites: 26.5
//! expect: run
//! output: 99
//!   5
//! notes: Harvested from the #9491 review (r43-rev-c105-9491-ff3, probe e07_ext; the #7969 guard). Rule
//!   1 does not fire (the extension is not an instance member); rule 3 prefers the extension on the
//!   most specific type.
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
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new OneShot();
  end GetEnumerator;
end My;
public extension My
  public method Count(): int return 99; end Count;
end extension;
public class Program
  public static method Main()
    var m := new My();
    Console.WriteLine(m.Count());
    Console.WriteLine(m.Sum());
  end Main;
end Program;
