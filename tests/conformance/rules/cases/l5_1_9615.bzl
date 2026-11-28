//! case: l5_1_9615
//! doc: stdlib
//! section: 5.1
//! title: Min with a selector over an enum that states no order is admitted
//! rule: There are deliberately no `MinOrNull`/`MaxOrNull` selector overloads — compose `Select(selector).MinOrNull()` for the null-signaled form.
//! cites: 5.1, 5
//! expect: run
//! stdout: 0
//! issue: 9520
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p04; the admitting twin of the Plain reject cases s14_2_9610..9612). The selector form compares `int` results, not the enum, so the enum's missing IComparable is not consulted. Trace: both elements are Plain.A (0), the minimum of [0, 0] is 0.
module Conf;

public enum Plain
  A, B, C;
end Plain;

public class Program
  public static method Main(): int
    using var a := new Array<Plain>(2, Plain.A);
    var m := a.Min(lambda(x) => int(x));
    Console.WriteLine(m.ToString());
    return 0;
  end Main;
end Program;
