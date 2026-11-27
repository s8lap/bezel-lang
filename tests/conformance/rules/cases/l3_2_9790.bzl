//! case: l3_2_9790
//! doc: stdlib
//! section: 3.2
//! title: `Encoding.UTF8.GetBytes(s)` is an `owned Array<byte>` and is admitted into an `owned` field
//! rule: public abstract method GetBytes(s: string): owned Array<byte>;
//! cites: 3.2, 28.3.5, 28.6
//! expect: run
//! stdout: 2
//! notes: Harvested from the #9550 review (r43-rev-c161-9550, probe a21_encoding_getbytes_F
//!   (rewritten)). The stdlib declaration is `owned`, so the call is an owned production (28.3.5
//!   row 1) and the owned field accepts it. Base-green admit row.
module Conf;

import System.Text;

public class Holder
  private owned b: Array<byte>;

  public constructor()
    this.b := Encoding.UTF8.GetBytes("ab");
  end constructor;

  public method Size(): int => this.b.Count;
end Holder;

public class Program
  public static method Main(): int
    using var h := new Holder();
    Console.WriteLine(h.Size());
    return 0;
  end Main;
end Program;
