//! case: s27_5_9962
//! doc: spec
//! section: 27.5
//! title: closures made in a for-in body over each dictionary entry see that iteration's entry
//! rule: For `for` loop variables, each iteration produces a fresh binding. A lambda captured inside the body sees that iteration's value.
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 4000 3000
//! notes: Harvested from the #9533 review (r43-rev-m231-9533, r2/probes/c3_forin). A dictionary entry is a
//!   record value (stdlib DictionaryEntry) whose key is a runtime-managed string; a closure that
//!   captures the entry parameter holds its key and value for the closure's own lifetime (27.5), and the
//!   runtime-managed key is discharged exactly once (28.9). Entries in insertion order (stdlib Dictionary iteration): (xy,9) gives g() = 11 and key length 2, so 13; (abc,1) gives 4 and 3, so 7; 20 per outer iteration, 4000 over 200. The 400 kept closures each read their own entry: 11 + 4 = 15 per outer iteration, 3000.
module Conf;

public class Program
  public static method Make(fe: DictionaryEntry<string, int>): () -> int
    return lambda() => fe.Key.Length + fe.Value;
  end Make;
  public static method Main(): int
    var total := 0;
    var keep := new Array<() -> int>();
    for var j in 0 ..< 200 do
      var d := new Dictionary<string, int>();
      d.Add("xy", 9);
      d.Add("abc", 1);
      for var e in d do
        var g := Make(e);
        total := total + g() + e.Key.Length;
        keep.Add(g);
      end for;
    end for;
    var s := 0;
    for var k in keep do
      s := s + k();
    end for;
    Console.WriteLine($"{total} {s}");
    return 0;
  end Main;
end Program;
