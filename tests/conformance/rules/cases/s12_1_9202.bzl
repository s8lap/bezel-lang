//! case: s12_1_9202
//! doc: spec
//! section: 12.1
//! title: a non-virtual GetEnumerator inherited by a subclass stays the base's own (control)
//! rule: A method, property, or indexer is non-virtual unless marked `virtual`.
//! cites: 12.1, 29.2
//! expect: run
//! output: 6
//!   6
//!   2
//!   True
//! notes: Harvested from the #9868 review (probe p2_nonvirtual), an admitting control: the fix must
//!   not dispatch where nothing can be overridden. Green on the base.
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
public class BaseSrc: IEnumerable<int>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new EnA();
  end GetEnumerator;
end BaseSrc;
public class Sub: BaseSrc
  public constructor() end constructor;
end Sub;
public class Program
  public static method Main()
    for var k in 0..<100 do
      var a: BaseSrc := new Sub();
      var d: IEnumerable<int> := a;
      var n := 0;
      for var x in d do n := n + x; end for;
      if k = 0 then
        Console.WriteLine(d.Sum());
        Console.WriteLine(n);
        Console.WriteLine(d.Where(lambda(x) => x > 1).Count());
      else
        var s := d.Sum() + d.Count();
      end;
    end for;
    Console.WriteLine(Counts.made = Counts.freed);
  end Main;
end Program;
