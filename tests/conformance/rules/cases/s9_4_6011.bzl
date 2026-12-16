//! case: s9_4_6011
//! doc: spec
//! section: 9.4
//! title: a generic method returning a by-value record member's payload keeps it alive
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! output: 690
//!   a199
//! notes: Harvested from the #10515 review (rev-m179, probe q29_generic_member_returns_payload_via_this; unvetted
//!   file rewritten).
module Conf;
// trace: keep holds "a0" through "a199": lengths 20 + 270 + 400 = 690; keep[199] = "a199".

public interface IGet
  method Get(): string;
end IGet;

public record Rec(N: int, S: string): IGet
  public method Get(): string
    return this.S;
  end Get;
end Rec;

public class Program
  public static method Take<T>(e: T): string where T: IGet
    return e.Get();
  end Take;

  public static method Main()
    var total := 0;
    using var keep := new Array<string>();
    for var i in 0..<200 do
      var r := new Rec(i, $"a{i}");
      keep.Add(Take<Rec>(r));
    end for;
    for var s in keep do
      total := total + s.Length;
    end for;
    Console.WriteLine(total);
    Console.WriteLine(keep[199]);
  end Main;
end Program;
