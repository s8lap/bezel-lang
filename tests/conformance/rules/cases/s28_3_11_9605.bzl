//! case: s28_3_11_9605
//! doc: spec
//! section: 28.3.11
//! title: a fresh-string terminal throws mid-drain and the exception is caught
//! rule: Multiple reads between `MoveNext` calls produce additional borrows of the same value.
//! cites: 29.1, 28.3.11, 28.9
//! expect: run
//! stdout: 180
//! notes: Harvested from the #9829 review (r43-rev-c292-9829, probe zz_rev9829_cg.k8_throw_mid_drain; 100
//!   iterations). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one
//!   letter plus the digits of i: 10*2 + 90*3). Current builds a fresh string _p + _i.ToString() on every
//!   read, so each read is an unbound owned temporary of the full expression and has length n+1 where n =
//!   len("f"+i); the sum of n+1 over the loop is L + 100 = 390 =: F. MoveNext throws when _i = 2 and
//!   _p.Length > 2, i.e. when the tag has 3 or more characters (i >= 10). For i < 10 nothing throws:
//!   w.Last and v.Last have length 3 each and ToArray().Count is 3: 9 per iteration, 90 in all. For i >=
//!   10 the first terminal (w.Last()) throws before the assignment stores, the handler adds 1: 90
//!   iterations give 90. Total 180. A leak or double release is invisible to a corpus run: this row pins
//!   the accepted program and its printed value.
module Conf;

public class FEn: IEnumerator<string>
  private _i: int := 0;
  private _p: string;
  public constructor(p: string)
    _p := p;
  end constructor;
  public method MoveNext(): bool
    if _i = 2 and _p.Length > 2 then throw new InvalidOperationException("boom"); end;
    if _i >= 3 then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: string => _p + _i.ToString();
end FEn;
public class FGen: IEnumerable<string>
  private _p: string;
  public constructor(p: string)
    _p := p;
  end constructor;
  public method GetEnumerator(): owned IEnumerator<string>
    return new FEn(_p);
  end GetEnumerator;
end FGen;

public class Program
  public static method Bump(ref a: int)
    a := a + 1;
  end Bump;
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      var w: IEnumerable<string> := new FGen("f" + i.ToString());
      var v: FGen := new FGen("f" + i.ToString());
      try
        acc := acc + w.Last().Length + v.Last().Length + w.ToArray().Count;
      catch
        InvalidOperationException => Bump(ref acc)
      end try;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
