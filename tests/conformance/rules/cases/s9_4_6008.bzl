//! case: s9_4_6008
//! doc: spec
//! section: 9.4
//! title: a by-value record parameter stays usable after two member calls and its field is read again
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 62460
//! notes: Harvested from the #10515 review (rev-m179, probe q05_held_after). The caller keeps using its own record
//!   after the calls: a member call on a by-value parameter must not consume the caller's payload.
module Conf;
// trace: Per i with L = len("r{i}"): Take(r) = L + i, twice: 2L + 2i; then r.S.Length = L and r.Len() = L + i: total
// per i = 4L + 3i. Sum L = 690, sum i = 19900: 4 * 690 + 3 * 19900 = 2760 + 59700 = 62460.

public record Rec(N: int, S: string)
  public method Len(): int
    return this.S.Length + this.N;
  end Len;
end Rec;

public class Program
  public static method Take(e: Rec): int
    return e.Len();
  end Take;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var r := new Rec(i, $"r{i}");
      total := total + Take(r);
      total := total + Take(r);
      total := total + r.S.Length + r.Len();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
