//! case: s29_1_9201
//! doc: spec
//! section: 29.1
//! title: terminals over a Current that is a block getter, a field on two paths and a fresh string on one
//! rule: Multiple reads between `MoveNext` calls produce additional borrows of the same value.
//! cites: 29.1, 28.9, 28.3.11
//! expect: run
//! stdout: 5490
//! notes: Harvested from the #9829 review (r43-rev-c292-9829, probe zz_rev9829_cg.block_mixed; 100 iterations
//!   instead of 200). Let L = 290, the sum over i in 0..99 of the length of the string built from i (one
//!   letter plus the digits of i: 10*2 + 90*3). Each of the three enumerator positions yields Current;
//!   per receiver (v at FGen, w at IEnumerable<string>) the terminals add Count 3, First, Last,
//!   ElementAt(1), Min and Max (each the length of the yielded string), ToArray().Count 3, and 1 each for
//!   Contains and Any: 5n + 8 for plain lengths n. Over both receivers plus f1.Length (n) and f2.Count
//!   (3) that is 11n + 19 per iteration, so 11L + 1900 for the plain case. Element index 1 is read at _i
//!   = 2 and is tag+"x" (n+1); First and Last read the plain tag. ElementAt(1) and Max ("fN" is a prefix
//!   of "fNx", so the longer string is greater) each gain 1 per receiver: +4 per iteration, so 5090 + 400
//!   = 5490. A leak or double release is invisible to a corpus run: this row pins the accepted program
//!   and its printed value.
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
  public property Current: string
    get => do
      if _i = 2 then return _p + "x"; end;
      return _p;
    end;
  end Current;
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
      var tag := "f" + i.ToString();
      var v: FGen := new FGen(tag);
      acc := acc + v.Count() + v.First().Length + v.Last().Length + v.ElementAt(1).Length;
      acc := acc + v.Min().Length + v.Max().Length + v.ToArray().Count;
      if v.Contains(tag) then acc := acc + 1; end;
      if v.Any() then acc := acc + 1; end;
      var w: IEnumerable<string> := new FGen(tag);
      acc := acc + w.Count() + w.First().Length + w.Last().Length + w.ElementAt(1).Length;
      acc := acc + w.Min().Length + w.Max().Length + w.ToArray().Count;
      if w.Contains(tag) then acc := acc + 1; end;
      if w.Any() then acc := acc + 1; end;
      var f1 := v.First();
      var f2 := w.ToArray();
      acc := acc + f1.Length + f2.Count;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
