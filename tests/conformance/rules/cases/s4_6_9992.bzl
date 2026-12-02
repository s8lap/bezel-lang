//! case: s4_6_9992
//! doc: spec
//! section: 4.6
//! title: a generic method with a string? result returns a string argument or null
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 14.1
//! expect: run
//! stdout: null|pppp7
//! issue: 9912
//! notes: Harvested from the rev-c38 (#9912 narrow) review (probe generic_string_result_borrow_variants (Opt); a NAMED string local passed to a generic method whose result is string). Spec-decided by 4.6 (runtime-managed); the hand-traced output is what the corpus checks, the UAF half is not observable by the corpus runner. Does not exercise a T-typed formal (#10130). A null hole renders as the four characters null (18.5).
module Conf;
// trace: p = "p7" has Length 2, not above 3, so Opt returns null; q = "pppp7" has Length 5 and is returned. The interpolation renders the null hole as null: "null|pppp7".
public class Program
  public static method Opt<T>(s: string, t: T): string?
    if s.Length > 3 then
      return s;
    end;
    return null;
  end Opt;

  public static method Main()
    var n := 7;
    var p := "p" + n.ToString();
    var q := "pppp" + n.ToString();
    var o1 := Opt<int>(p, 1);
    var o2 := Opt<int>(q, 1);
    Console.WriteLine($"{o1}|{o2}");
  end Main;
end Program;
