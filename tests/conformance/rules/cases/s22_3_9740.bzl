//! case: s22_3_9740
//! doc: spec
//! section: 22.3
//! title: two ref arguments naming one array element write back in textual order, the later winning
//! rule: Write-backs for multiple accessor-mediated arguments run in argument textual order — `Swap(ref
//!   a[i], ref a[i])` is defined, the textually later write-back winning
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 402
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r05_twice). Both formals copy in the
//!   element's value s; the callee's a becomes s + "x" and b becomes s + "yy". Write-backs run in
//!   textual order, so the second (b) lands last: the element grows by 2 per call, 2 + 400 = 402. If
//!   the first write-back won it would grow by 1 per call (202), and a true alias would differ again.
module Conf;

public class Program
  public static method Two(ref a: string, ref b: string)
    a := a + "x";
    b := b + "yy";
  end Two;

  public static method Main(): int
    var xs: Array<string> := ["a" + "b"];
    for var i in 0 ..< 200 do
      Two(ref xs[0], ref xs[0]);
    end for;
    Console.WriteLine(xs[0].Length);
    return 0;
  end Main;
end Program;
