//! case: s28_3_6_9300
//! doc: spec
//! section: 28.3.6
//! title: an owned lazy-query parameter returned through an IEnumerable return is admitted and read safely
//! rule: every return path of a non-`async`, non-iterator method or lambda with such a return type must
//!   supply a fresh or owned frame
//! cites: 28.8, 29.11, 28.3.11
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9850 review (r43-rev-c277-9850, probe p/c16_9807_repro) as the literal repro of
//!   #9807, which #9850 fixed. Take(owned s) returns its owned parameter through the unmarked
//!   IEnumerable<int> return type, which clause 5 of 28.3.6 admits (an owned parameter is a source an
//!   owned return admits). The argument is a fresh lazy query xs.Where(x > 1) over [3, 1, 4], so every
//!   Take(...).Count() is 2 and the unbound temporaries are disposed at the full expression's end
//!   (28.3.11). bad counts the iterations whose Count() is not 2: it is 0. The pre-fix compiler freed the
//!   query frame at the call site and the read hit freed memory.
module M;

public static class Program
  public static method Take(owned s: IEnumerable<int>): IEnumerable<int> => s;

  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [3, 1, 4];
      if Take(xs.Where(lambda(x) => x > 1)).Count() <> 2 then bad += 1; end if;
    end for;
    Console.WriteLine(bad.ToString());
    return 0;
  end Main;
end Program;
