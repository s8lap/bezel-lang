//! case: s27_5_9961
//! doc: spec
//! section: 27.5
//! title: a closure over a dictionary-entry parameter with a record value keeps both key and value
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! stdout: 5200 2
//! notes: Harvested from the #9533 review (r43-rev-m231-9533, r2/probes/c4_recval). A dictionary entry is a
//!   record value (stdlib DictionaryEntry) whose key is a runtime-managed string; a closure that
//!   captures the entry parameter holds its key and value for the closure's own lifetime (27.5), and the
//!   runtime-managed key is discharged exactly once (28.9). Per iteration g() = 2 + 9 + 2 = 13 and g2() = 13; 26 x 200 = 5200; last is the key length 2.
module Conf;

public record P(A: int, S: string);
public class Program
  public static method Make(fe: DictionaryEntry<string, P>): () -> int
    return lambda() => fe.Key.Length + fe.Value.A + fe.Value.S.Length;
  end Make;
  public static method Main(): int
    var total := 0;
    var last := 0;
    for var j in 0 ..< 200 do
      var d := new Dictionary<string, P>();
      d.Add("xy", new P(9, "ss"));
      var fe := d.First();
      var r := 0;
      do
        var g := Make(fe);
        r := g();
      end do;
      var g2 := Make(d.First());
      total := total + r + g2();
      last := fe.Key.Length;
    end for;
    Console.WriteLine($"{total} {last}");
    return 0;
  end Main;
end Program;
