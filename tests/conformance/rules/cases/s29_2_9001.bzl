//! case: s29_2_9001
//! doc: spec
//! section: 29.2
//! title: an auto-property Current written by the base MoveNext dispatches to the
//!   derived override
//! rule: var x := __enumerator.Current;
//! cites: 29.2, 23.1
//! expect: run
//! stdout: 6 3 6 6;600 3 600 600;
//! issue: 9903
module Conf;
// trace: BaseV.MoveNext assigns Current := _i (virtual setter); for OverV the override stores value into
// trace: _v and the getter returns _v * 100: 100, 200, 300 sum 600, count 3; for BaseV the auto-property
// trace: yields 1, 2, 3 sum 6; the IEnumerable<int> view and the for-in over the class agree.

public class BaseV: IEnumerator<int>
  protected _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    Current := _i;
    return _i <= 3;
  end MoveNext;
  public virtual property Current: int;
end BaseV;
public class OverV: BaseV
  public constructor() end constructor;
  private _v: int := 0;
  public override property Current: int
    get => _v * 100;
    set => do _v := value; end;
  end Current;
end OverV;
public class Src: IEnumerable<int>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    if _k = 0 then return new BaseV(); end if;
    return new OverV();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var k in 0..<2 do
      var d: IEnumerable<int> := new Src(k);
      var n := 0;
      for var x in d do n := n + x; end for;
      var s := new Src(k);
      var m := 0;
      for var x in s do m := m + x; end for;
      line := line + d.Sum().ToString() + " " + d.Count().ToString() + " " + n.ToString() + " " + m.ToString() + ";";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
