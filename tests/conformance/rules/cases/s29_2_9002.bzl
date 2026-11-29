//! case: s29_2_9002
//! doc: spec
//! section: 29.2
//! title: an auto-property Current declared in a base enumerator class is read through a
//!   derived enumerator
//! rule: var x := __enumerator.Current;
//! cites: 29.2, 23.1
//! expect: run
//! stdout: 30 4 30 30
//! issue: 9903
module Conf;
// trace: BaseAuto.MoveNext assigns Current := _i * 3 and returns _i <= 4, so the elements are 3, 6, 9, 12
// trace: (sum 30, count 4); DerivedAuto adds nothing, and the IEnumerable<int> view, the for-in over the
// trace: class and the Sum agree.

public class BaseAuto: IEnumerator<int>
  protected _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    Current := _i * 3;
    return _i <= 4;
  end MoveNext;
  public property Current: int;
end BaseAuto;
public class DerivedAuto: BaseAuto
  private _pad: string := "pad";
  public constructor() end constructor;
end DerivedAuto;
public class Src: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new DerivedAuto();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var d: IEnumerable<int> := new Src();
    var n := 0;
    for var x in d do n := n + x; end for;
    var s := new Src();
    var m := 0;
    for var x in s do m := m + x; end for;
    Console.WriteLine(d.Sum().ToString() + " " + d.Count().ToString() + " " + n.ToString() + " " + m.ToString());
  end Main;
end Program;
