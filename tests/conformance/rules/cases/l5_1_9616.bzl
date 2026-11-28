//! case: l5_1_9616
//! doc: stdlib
//! section: 5.1
//! title: Select(selector).MaxOrNull() over an enum that states no order composes and finds the maximum
//! rule: There are deliberately no `MinOrNull`/`MaxOrNull` selector overloads — compose `Select(selector).MinOrNull()` for the null-signaled form.
//! cites: 5.1, 5
//! expect: run
//! stdout: 2
//! issue: 9520
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p17; the documented remedy of the Plain reject cases). Trace: elements [A, C, A] select to [0, 2, 0]; MaxOrNull is 2, read with `!`.
module Conf;

public enum Plain
  A, B, C;
end Plain;

public class Program
  public static method Main(): int
    using var a := new Array<Plain>(3, Plain.A);
    a[1] := Plain.C;
    var m := a.Select(lambda(x) => int(x)).MaxOrNull();
    Console.WriteLine(m!.ToString());
    return 0;
  end Main;
end Program;
