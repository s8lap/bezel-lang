//! case: s3_2_8906
//! doc: spec
//! section: 3.2
//! title: a [2]string record component read out of a class field into a
//!   local stays readable
//! rule: A **value type** is copied on assignment; each variable holds an
//!   independent value.
//! cites: 3.2, 9.7, 15.1, 28.9
//! expect: run
//! output: n=890
//! issue: 10238
//! notes: Harvested from the r45-c-elemown-ff2 probes (corpus-candidates,
//!   wq_classfield (record read out of a class field)). Guards the
//!   over-release family of #10238 ([N]string inside a record): the printed
//!   sum reads the strings after the copy, so a freed or double-released
//!   string changes or aborts the output; a leak is not observable here,
//!   the corpus has no leak oracle.
module Conf;
// trace: c.Rv is a record holding ["c{k}", "f"]; var r := c.Rv copies the value (the quoted rule). r.Tags[0] = "c{k}" and r.Tags[1] = "f". Over k = 0..199 the string "c{k}" has length 2 for k < 10, 3 for 10 <= k < 100 and 4 for 100 <= k < 200, so the lengths sum to 10*2 + 90*3 + 100*4 = 690, plus 200 * 1 for "f": n = 890.

record R(Tags: [2]string);

class C(a: string)
  public Rv: R := new R([a, "f"]);
end C;

public class Program
  public static method Main()
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"c{k}");
      var r := c.Rv;
      n := n + r.Tags[0].Length + r.Tags[1].Length;
    end;
    Console.WriteLine($"n={n}");
  end Main;
end Program;
