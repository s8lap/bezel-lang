//! case: s22_2_9210
//! doc: spec
//! section: 22.2
//! title: a generic arrow over a temporary First() disposes the temporaries, through a forwarding arrow
//! rule: When the body is a single expression, `=> expression` replaces the block.
//! cites: 22.2, 28.9, 28.3.11
//! expect: run
//! output: 290
//!   gen 100 100 en 100 100
//! notes: Harvested from the #9874 review (r43-rev-c296-9874, probe probes5/nested_first; 100 iterations). Let
//!   L = 290, the sum over i in 0..99 of the length of the string built from i (one letter plus the
//!   digits of i: 10*2 + 90*3). First() is the string "g"+i, length 1+digits(i), summed to 290. Every
//!   iteration creates one SGen and one SEn as unbound owned temporaries of the arrow body, disposed at
//!   the end of the full expression (28.3.11), so the destructor counters read 100 100 100 100 once the
//!   loop is done; the first line is L.
module Conf;

public class Ctr
  public static GenNew: int := 0;
  public static GenDel: int := 0;
  public static EnNew: int := 0;
  public static EnDel: int := 0;
end Ctr;
public class SEn: IEnumerator<string>
  private _i: int := 0;
  private _n: int;
  private _v: string;
  public constructor(v: string, n: int)
    _v := v;
    _n := n;
    Ctr.EnNew := Ctr.EnNew + 1;
  end constructor;
  public method MoveNext(): bool
    if _i >= _n then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _v;
  destructor
    Ctr.EnDel := Ctr.EnDel + 1;
  end destructor;
end SEn;
public class SGen: IEnumerable<string>
  private _v: string;
  private _n: int;
  public constructor(v: string, n: int)
    _v := v;
    _n := n;
    Ctr.GenNew := Ctr.GenNew + 1;
  end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new SEn(_v, _n);
  end GetEnumerator;
  destructor
    Ctr.GenDel := Ctr.GenDel + 1;
  end destructor;
end SGen;

public class Program
  public static method Get<T>(i: int, t: T): string => new SGen("g" + i.ToString(), 2).First();
  public static method Outer<T>(i: int, t: T): string => Get<T>(i, t);
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      acc := acc + Outer<int>(i, 1).Length;
    end for;
    Console.WriteLine(acc);
    Console.WriteLine($"gen {Ctr.GenNew} {Ctr.GenDel} en {Ctr.EnNew} {Ctr.EnDel}");
  end Main;
end Program;
