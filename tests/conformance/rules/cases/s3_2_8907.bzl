//! case: s3_2_8907
//! doc: spec
//! section: 3.2
//! title: a record with a [2]string component stored in a dictionary value
//!   keeps its strings readable
//! rule: A **value type** is copied on assignment; each variable holds an
//!   independent value.
//! cites: 3.2, 9.7, 15.1, 28.9
//! expect: run
//! output: n=1380
//! issue: 10238
//! notes: Harvested from the r45-c-elemown-ff2 probes (corpus-candidates,
//!   wq_dictAdd (record stored in a dictionary)). Guards the over-release
//!   family of #10238 ([N]string inside a record): the printed sum reads
//!   the strings after the copy, so a freed or double-released string
//!   changes or aborts the output; a leak is not observable here, the
//!   corpus has no leak oracle.
module Conf;
// trace: Add stores a copy of the record (the quoted rule), which holds the string "s{k}" next to "w". d[1].Tags[0] = "s{k}" and s.Length is the same length. Over k = 0..199 the string "s{k}" has length 2 for k < 10, 3 for 10 <= k < 100 and 4 for 100 <= k < 200, so the lengths sum to 10*2 + 90*3 + 100*4 = 690 each, so n = 690 + 690 = 1380.

record R(Tags: [2]string);

public class Program
  public static method Main()
    var n := 0;
    for var k in 0..<200 do
      var s := $"s{k}";
      var d := new Dictionary<int, R>();
      d.Add(1, new R([s, "w"]));
      n := n + d[1].Tags[0].Length + s.Length;
    end;
    Console.WriteLine($"n={n}");
  end Main;
end Program;
