//! case: s9_4_6006
//! doc: spec
//! section: 9.4
//! title: a string a by-value record member returns is kept in a collection past the call
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! output: 690
//!   r199
//! notes: Harvested from the #10515 review (rev-m179, probe q02_returns_payload_kept, whose README.txt is unvetted;
//!   rewritten). The collection keeps every payload string past the record locals' scope ends.
module Conf;
// trace: keep holds "r0" through "r199". Lengths sum to 690 (20 + 270 + 400 as in s9_4_6005). keep[199] is the string
// built for i = 199: "r199".

public record Rec(N: int, S: string)
  public method Get(): string
    return this.S;
  end Get;
end Rec;

public class Program
  public static method Take(e: Rec): string
    return e.Get();
  end Take;

  public static method Main()
    var total := 0;
    using var keep := new Array<string>();
    for var i in 0..<200 do
      var r := new Rec(i, $"r{i}");
      keep.Add(Take(r));
    end for;
    for var s in keep do
      total := total + s.Length;
    end for;
    Console.WriteLine(total);
    Console.WriteLine(keep[199]);
  end Main;
end Program;
