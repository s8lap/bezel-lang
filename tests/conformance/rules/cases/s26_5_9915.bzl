//! case: s26_5_9915
//! doc: spec
//! section: 26.5
//! title: with no own member of the name, the stdlib extensions answer Count, First and Sum on a user
//!   class
//! rule: If the receiver's type declares no instance member of that name, the compiler searches the
//!   current module and all imported modules
//! cites: 26.5, 5
//! expect: run
//! output: 1
//!   5
//!   5
//! notes: Harvested from the #9491 review (r43-rev-c105-9491-ff3, probe e08_plain). The control of
//!   s26_5_9911 .. 9914: the same class shape without own members, so rule 2 applies.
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
public class Program
  public static method Main()
    var m := new My();
    Console.WriteLine(m.Count());
    Console.WriteLine(m.First());
    Console.WriteLine(m.Sum());
  end Main;
end Program;
