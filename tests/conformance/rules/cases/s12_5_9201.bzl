//! case: s12_5_9201
//! doc: spec
//! section: 12.5
//! title: an abstract GetEnumerator reached through an abstract intermediate runs the concrete override
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, 12.1, 29.2
//! expect: run
//! output: 3850
//!   True
//! notes: Harvested from the #9868 review (probe p7_abstract_chain_multiclass), loop trimmed to 100.
module Conf;
public class Counts
  public static made: int := 0;
  public static freed: int := 0;
end Counts;
public class EnA: IEnumerator<int>
  private _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end EnA;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  public constructor() Counts.made := Counts.made + 1; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
  destructor
    Counts.freed := Counts.freed + 1;
  end destructor;
end EnB;
public abstract class ASrc: IEnumerable<int>
  public constructor() end constructor;
  public abstract method GetEnumerator(): owned IEnumerator<int>;
end ASrc;
public abstract class AMid: ASrc
  public constructor() end constructor;
end AMid;
public class Leaf: AMid
  private _flip: bool;
  public constructor(flip: bool) _flip := flip; end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    if _flip then
      return new EnB();
    end;
    return new EnA();
  end GetEnumerator;
end Leaf;
public class Program
  public static method Use(m: AMid): int
    var t := 0;
    for var x in m do t := t + x; end for;
    var d: IEnumerable<int> := m;
    return t + d.Sum() + d.Count();
  end Use;
  public static method Main()
    var acc := 0;
    for var k in 0..<100 do
      acc := acc + Use(new Leaf(k mod 2 = 0));
    end for;
    Console.WriteLine(acc);
    Console.WriteLine(Counts.made = Counts.freed);
  end Main;
end Program;
