//! case: s28_3_9995
//! doc: spec
//! section: 28.3
//! title: a Select selector that returns a fresh class instance is still rejected at the return site
//! rule: A fresh owned value, or a borrow of an owned local, a `using var`, an `owned` parameter, or a temporary, is rejected at the return site — the value would die with the callee or escape unowned
//! cites: 28.3
//! expect: reject
//! diagnostic: rejected at the return site
//! issue: 7170
//! notes: Harvested from the rev-c39 (#7170/#7215) review (probe p16_class_mint_still_rejected). The boundary of the string-selector admission: clause 7 gives the Select slot Bare-type-parameter returns' callee-side admission, whose clause 4 rejects a fresh owned class value. The accepting twins are s28_3_9992 to s28_3_9994 (a string result is runtime-managed, 4.6).
module Conf;
// trace: U is a bare type parameter at the Select slot, so the lambda is read under the callee-side rule; new Box(x) is a fresh owned value and is rejected at the lambda's return.
import System.Collections.Linq;

public class Box
  private _v: int;
  public constructor(v: int)
    _v := v;
  end constructor;
  public method V(): int => _v;
end Box;

public class Program
  public static method Main()
    var xs: Array<int> := [3, 1, 22];
    var t := 0;
    for var b in xs.Select(lambda(x) => new Box(x)) do
      t := t + b.V();
    end;
    Console.WriteLine(t);
  end Main;
end Program;
