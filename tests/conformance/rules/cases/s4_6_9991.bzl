//! case: s4_6_9991
//! doc: spec
//! section: 4.6
//! title: a string stored into a class field by a generic method stays valid beside the returned string
//! rule: `string` is **runtime-managed**: its memory is reclaimed automatically.
//! cites: 4.6, 14.1
//! expect: run
//! stdout: p7kp7
//! issue: 9912
//! notes: Harvested from the rev-c38 (#9912 narrow) review (probe generic_string_result_stored_in_callee (Keep); a NAMED string local passed to a generic method whose result is string). Spec-decided by 4.6 (runtime-managed); the hand-traced output is what the corpus checks, the UAF half is not observable by the corpus runner. Does not exercise a T-typed formal (#10130).
module Conf;
// trace: p = "p7". Keep<int>(p, 1, h) stores p into h.S and returns "k" + "p7" = "kp7"; h.S + r = "p7" + "kp7" = "p7kp7".
public class H
  public S: string := "";
  public constructor()
  end constructor;
end H;

public class Program
  public static method Keep<T>(s: string, t: T, h: H): string
    h.S := s;
    return "k" + s;
  end Keep;

  public static method Main()
    var n := 7;
    var p := "p" + n.ToString();
    var h := new H();
    var r := Keep<int>(p, 1, h);
    Console.WriteLine(h.S + r);
  end Main;
end Program;
