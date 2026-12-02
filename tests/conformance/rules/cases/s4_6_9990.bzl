//! case: s4_6_9990
//! doc: spec
//! section: 4.6
//! title: a named string local passed to a generic method that returns it reads correctly after the call
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 14.1
//! expect: run
//! stdout: p7p7
//! issue: 9912
//! notes: Harvested from the rev-c38 (#9912 narrow) review (probe generic_string_result_borrow_variants (Ident); a NAMED string local passed to a generic method whose result is string). Spec-decided by 4.6 (runtime-managed); the hand-traced output is what the corpus checks, the UAF half is not observable by the corpus runner. Does not exercise a T-typed formal (#10130).
module Conf;
// trace: p = "p" + "7" = "p7". Ident<int>(p, 1) returns its string argument, so r = "p7", and p is unchanged; r + p = "p7p7".
public class Program
  public static method Ident<T>(s: string, t: T): string => s;

  public static method Main()
    var n := 7;
    var p := "p" + n.ToString();
    var r := Ident<int>(p, 1);
    Console.WriteLine(r + p);
  end Main;
end Program;
