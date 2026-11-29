//! case: s29_2_9003
//! doc: spec
//! section: 29.2
//! title: a long auto-property Current is read at long width by the for-in and the
//!   IEnumerable view
//! rule: var x := __enumerator.Current;
//! cites: 29.2, 23.1
//! expect: run
//! stdout: 15000000006 3 15000000006 15000000006
//! issue: 9903
module Conf;
// trace: LEn.MoveNext assigns Current := 5000000000L + _i and returns _i <= 3, so the elements are
// trace: 5000000001, 5000000002, 5000000003 (sum 15000000006, count 3).

public class LEn: IEnumerator<long>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    Current := 5000000000L + _i;
    return _i <= 3;
  end MoveNext;
  public property Current: long;
end LEn;
public class Src: IEnumerable<long>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<long>
    return new LEn();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var d: IEnumerable<long> := new Src();
    var n: long := 0;
    for var x in d do n := n + x; end for;
    var s := new Src();
    var m: long := 0;
    for var x in s do m := m + x; end for;
    Console.WriteLine(d.Sum().ToString() + " " + d.Count().ToString() + " " + n.ToString() + " " + m.ToString());
  end Main;
end Program;
