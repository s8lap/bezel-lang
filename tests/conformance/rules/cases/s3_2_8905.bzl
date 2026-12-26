//! case: s3_2_8905
//! doc: spec
//! section: 3.2
//! title: a record with a [2]string component returned from a method keeps
//!   its strings readable
//! rule: A **value type** is copied on assignment; each variable holds an
//!   independent value.
//! cites: 3.2, 9.7, 15.1, 28.9
//! expect: run
//! output: n=890
//! issue: 10238
//! notes: Harvested from the r45-c-elemown-ff2 probes (corpus-candidates,
//!   wp_direct (record returned from a method)). Guards the over-release
//!   family of #10238 ([N]string inside a record): the printed sum reads
//!   the strings after the copy, so a freed or double-released string
//!   changes or aborts the output; a leak is not observable here, the
//!   corpus has no leak oracle.
module Conf;
// trace: Mk returns a record holding [s, "w"]; the result is a value, copied to r (the quoted rule), and the strings it holds stay alive while a copy references them (28.9). r.Tags[0] = "s{k}" and r.Tags[1] = "w". Over k = 0..199 the string "X{k}" has length 2 for k < 10, 3 for 10 <= k < 100 and 4 for 100 <= k < 200, so the lengths sum to 10*2 + 90*3 + 100*4 = 690, plus 200 * 1 for "w": n = 890.

public record R(Tags: [2]string);

public class Program
  public static method Mk(s: string): R
    return new R([s, "w"]);
  end Mk;

  public static method Main()
    var n := 0;
    for var k in 0..<200 do
      var r := Mk($"s{k}");
      n := n + r.Tags[0].Length + r.Tags[1].Length;
    end;
    Console.WriteLine($"n={n}");
  end Main;
end Program;
