//! case: s4_6_9993
//! doc: spec
//! section: 4.6
//! title: a generic method that reassigns a ref string parameter and returns it leaves caller and result equal
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 22.3
//! expect: run
//! stdout: p7xp7x
//! issue: 9912
//! notes: Harvested from the rev-c38 (#9912 narrow) review (probe generic_string_result_borrow_variants (RefM); a NAMED string local passed to a generic method whose result is string). Spec-decided by 4.6 (runtime-managed); the hand-traced output is what the corpus checks, the UAF half is not observable by the corpus runner. Does not exercise a T-typed formal (#10130).
module Conf;
// trace: p = "p7". RefM<int>(ref p, 1) sets its ref parameter to "p7x", writing through to p, and returns it: r = "p7x" and p = "p7x". r + p = "p7xp7x".
public class Program
  public static method RefM<T>(ref s: string, t: T): string
    s := s + "x";
    return s;
  end RefM;

  public static method Main()
    var n := 7;
    var p := "p" + n.ToString();
    var r := RefM<int>(ref p, 1);
    Console.WriteLine(r + p);
  end Main;
end Program;
