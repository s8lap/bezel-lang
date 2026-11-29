//! case: s28_3_11_9602
//! doc: spec
//! section: 28.3.11
//! title: a fresh-string Current read by ToArray is stored into an owned field through a method
//! rule: Multiple reads between `MoveNext` calls produce additional borrows of the same value.
//! cites: 29.1, 28.3.11, 28.9
//! expect: run
//! stdout: 780
//! notes: Harvested from the #9829 review (r43-rev-c292-9829, probe zz_rev9829_cg.k8_toarray_into_field; 100
//!   iterations). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one
//!   letter plus the digits of i: 10*2 + 90*3). Current builds a fresh string _p + _i.ToString() on every
//!   read, so each read is an unbound owned temporary of the full expression and has length n+1 where n =
//!   len("f"+i); the sum of n+1 over the loop is L + 100 = 390 =: F. Fill stores g.ToArray(); elements 0
//!   and 2 each have length n+1: 2F = 780. A leak or double release is invisible to a corpus run: this
//!   row pins the accepted program and its printed value.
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
public class Holder
  public owned _a: Array<string>;
  public constructor()
    _a := new Array<string>(0);
  end constructor;
  public method Fill(g: IEnumerable<string>)
    _a := g.ToArray();
  end Fill;
end Holder;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0..<100 do
      var w: IEnumerable<string> := new FGen("f" + i.ToString());
      var h := new Holder();
      h.Fill(w);
      acc := acc + h._a[0].Length + h._a[2].Length;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
