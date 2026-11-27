//! case: s22_3_9741
//! doc: spec
//! section: 22.3
//! title: two out arguments naming one array element write back in textual order, the later winning
//! rule: Write-backs for multiple accessor-mediated arguments run in argument textual order — `Swap(ref
//!   a[i], ref a[i])` is defined, the textually later write-back winning
//! cites: 22.3, 28.9
//! expect: run
//! stdout: c199y
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r27_twice_out). Neither out slot calls
//!   the getter (for `out` no getter call occurs). The callee sets a := t + "x" and b := t + "y"; the
//!   later write-back is b's, so after the last call (i = 199, t = "c199") the element reads c199y.
module Conf;

public class Program
  public static method Two(out a: string, out b: string, t: string)
    a := t + "x";
    b := t + "y";
  end Two;

  public static method Main(): int
    var xs: Array<string> := ["a" + "b"];
    for var i in 0 ..< 200 do
      Two(out xs[0], out xs[0], "c" + i.ToString());
    end for;
    Console.WriteLine(xs[0]);
    return 0;
  end Main;
end Program;
