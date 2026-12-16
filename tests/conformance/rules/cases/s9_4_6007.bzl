//! case: s9_4_6007
//! doc: spec
//! section: 9.4
//! title: a one-hole interpolation of this.S returned from a by-value record member is kept
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! output: 690
//!   r199
//! notes: Harvested from the #10515 review (rev-m179, probe q04_interp_single_kept; unvetted file rewritten). A
//!   single-hole interpolation may be lowered to the hole's own string, so the result can alias the receiver's
//!   payload.
module Conf;
// trace: Tag returns the one-hole interpolation of this.S, whose text equals this.S. keep holds "r0" through "r199":
// lengths sum 690, keep[199] = "r199".

public record Rec(N: int, S: string)
  public method Tag(): string
    return $"{this.S}";
  end Tag;
end Rec;

public class Program
  public static method Take(e: Rec): string
    return e.Tag();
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
