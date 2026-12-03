//! case: s28_11_9932
//! doc: spec
//! section: 28.11
//! title: a record stored into a Dictionary by Add is copied in: the dictionary holds it and counts it
//! rule: copies the value in
//! cites: 28.11, 9.7, 28.9
//! expect: run
//! output: 200
//! notes: Harvested from the #10177 review (rev-m118). The deciding sentence is the §28.11 element-slot table row for stores: a record value is
//!     copied in. Trace: each pass adds one entry (Count 1), 200 passes, so 200. This case pins the printed value only; the leak the fix
//!     closed is not visible to a corpus row.
module Conf;

public record P(X: int, S: string);

public class Program
  public static method Main()
    var t := 0;
    for var k in 0..<200 do
      var d := new Dictionary<int, P>();
      var a := new P(k, $"x{k}");
      d.Add(k, a);
      t := t + d.Count;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
