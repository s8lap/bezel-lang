//! case: s27_5_9960
//! doc: spec
//! section: 27.5
//! title: a closure over a dictionary-entry parameter keeps its key after the closure's frame is gone
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 4600
//! notes: Harvested from the #9533 review (r43-rev-m231-9533, r2/probes/c10_issue_repro_loop). A dictionary entry is a
//!   record value (stdlib DictionaryEntry) whose key is a runtime-managed string; a closure that
//!   captures the entry parameter holds its key and value for the closure's own lifetime (27.5), and the
//!   runtime-managed key is discharged exactly once (28.9). Per iteration: g() = 2 + 9 = 11, fe.Key.Length = 2, the unrelated junk entry's key length = 10; 23 x 200 = 4600.
module Conf;

public class Program
  public static method Make(fe: DictionaryEntry<string, int>): () -> int
    return lambda() => fe.Key.Length + fe.Value;
  end Make;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var d := new Dictionary<string, int>();
      d.Add("xy", 9);
      var fe := d.First();
      var r := 0;
      do
        var g := Make(fe);
        r := g();
      end do;
      var junk := new Dictionary<string, int>();
      junk.Add("zzzzzzzzzz", 1);
      var jf := junk.First();
      total := total + r + fe.Key.Length + jf.Key.Length;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
