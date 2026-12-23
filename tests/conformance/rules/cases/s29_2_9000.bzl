//! case: s29_2_9000
//! doc: spec
//! section: 29.2
//! title: an enumerator Current overridden through a generic abstract base reads at the
//!   most-derived override
//! rule: var x := __enumerator.Current;
//! cites: 29.2, 29.11, 14.2
//! expect: run
//! stdout: 16000000010 4 16000000010 16000000010;24000000010 4 24000000010 24000000010;24000000010 4 24000000010 24000000010;14 2 14 14;
//! issue: 9903
module Conf;
// trace: the for-in and the IEnumerable<long> view both read Current through the enumerator object: Mid
// trace: yields 4000000000+i, Leaf<int> and Leaf<string> yield 6000000000+i, Plain yields 7; i runs 1..4
// trace: (4 elements), so sums are 16000000010, 24000000010, 24000000010 and 14 (2 elements).

public abstract class AbsG<T>: IEnumerator<long>
  protected _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 4;
  end MoveNext;
  public abstract readonly property Current: long;
end AbsG;
public class Mid: AbsG<string>
  public constructor() end constructor;
  public override property Current: long => 4000000000L + _i;
end Mid;
public class Leaf<U>: Mid
  public constructor() end constructor;
  public override property Current: long => 6000000000L + _i;
end Leaf;
public class Plain: IEnumerator<long>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: long => 7L;
end Plain;
public class Src: IEnumerable<long>
  private _k: int;
  public constructor(k: int) _k := k; end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<long>
    if _k = 0 then return new Mid(); end if;
    if _k = 1 then return new Leaf<int>(); end if;
    if _k = 2 then return new Leaf<string>(); end if;
    return new Plain();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    var line := "";
    for var k in 0..<4 do
      var d: IEnumerable<long> := new Src(k);
      var n: long := 0;
      for var x in d do n := n + x; end for;
      var s := new Src(k);
      var m: long := 0;
      for var x in s do m := m + x; end for;
      line := line + d.Sum().ToString() + " " + d.Count().ToString() + " " + n.ToString() + " " + m.ToString() + ";";
    end for;
    Console.WriteLine(line);
  end Main;
end Program;
