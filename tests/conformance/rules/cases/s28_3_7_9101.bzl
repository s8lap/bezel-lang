//! case: s28_3_7_9101
//! doc: spec
//! section: 28.3.7
//! title: a borrow out recipient declared in the lambda is no capture, so moving another owned local is legal
//! rule: a local or parameter, in any state, that a lambda in the body captures
//! cites: 27.5, 28.3.8
//! expect: run
//! output: True
//!   4
//! notes: Harvested from the #9795 review (r43-rev-c275-9795, probe v3 / producer
//!   accept_lambda_local_out_recipient_is_not_a_capture). b is declared inside the lambda body, so it
//!   is the lambda's own local and not a captured binding; the clause that counts a lambda's writes to
//!   a captured binding does not reach it. The unrelated owned local c is not captured and is moved
//!   into y, so the program is accepted. f() returns True and y.v is 4.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var c := new Pt(4);
    var f := lambda() => do
      var b: Pt? := null;
      return d.TryGetValue("k", out b);
    end;
    var ok := f();
    using var y := move c;
    Console.WriteLine(ok.ToString());
    Console.WriteLine(y.v.ToString());
    return 0;
  end Main;
end Program;
