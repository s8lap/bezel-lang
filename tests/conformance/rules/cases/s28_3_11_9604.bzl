//! case: s28_3_11_9604
//! doc: spec
//! section: 28.3.11
//! title: a fresh-string terminal in a while condition is read on every test
//! rule: Multiple reads between `MoveNext` calls produce additional borrows of the same value.
//! cites: 29.1, 28.3.11, 28.9
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9829 review (r43-rev-c292-9829, probe zz_rev9829_cg.k8_while_condition; 100
//!   iterations). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one
//!   letter plus the digits of i: 10*2 + 90*3). Current builds a fresh string _p + _i.ToString() on every
//!   read, so each read is an unbound owned temporary of the full expression and has length n+1 where n =
//!   len("f"+i); the sum of n+1 over the loop is L + 100 = 390 =: F. The loop stops at the first k with
//!   (n+1) + k >= 8, i.e. k = 8 - (n+1), so k + First().Length = 8 in every iteration: 800. A leak or
//!   double release is invisible to a corpus run: this row pins the accepted program and its printed
//!   value.
module Conf;

public class FEn: IEnumerator<string>
  private _i: int := 0;
  private _p: string;
  public constructor(p: string)
    _p := p;
  end constructor;
  public method MoveNext(): bool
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
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      var w: IEnumerable<string> := new FGen("f" + i.ToString());
      var k := 0;
      while w.First().Length + k < 8 do k := k + 1; end while;
      acc := acc + k + w.First().Length;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
