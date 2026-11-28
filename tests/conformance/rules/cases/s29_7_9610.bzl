//! case: s29_7_9610
//! doc: spec
//! section: 29.7
//! title: an iterator abandoned by break after its first yield, with no capture, completes the enclosing loop
//! rule: When a consumer stops iterating early — `break`, exception, or `using var` ending before exhaustion — the iterator is disposed.
//! cites: 29.7, 29.3, 28.9
//! expect: run
//! stdout: 200
//! issue: 9714
//! notes: Harvested from the #9714 review (control i13): an iterator abandoned by `break` with a string local but no
//!   capturing lambda, the abandonment control beside the #9714 capture shapes (which are not harvested for the
//!   abandoned form: that family is #3541). The consumer takes only the first value, 1, per pass.
module Conf;

public class Program
  public static method Gen(s0: string, n: int): IEnumerable<int>
    var t := s0 + "x";
    yield return 1;
    yield return t.Length;
    yield return 0;
  end Gen;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      for var v in Gen("zz" + j.ToString(), 3) do
        total := total + v;
        break;
      end for;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
