//! case: s28_9_9101
//! doc: spec
//! section: 28.9
//! title: a by-value record parameter reassigned on both arms of an if reads back the new string and field
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 22.3, 17.6, 9.7
//! expect: run
//! stdout: 1190
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r22_do_block_read_only). Put
//!   reassigns r on both arms of an if and returns r.s.Length + r.k. Over i = 0..199 the lengths sum to
//!   690 (as in s28_9_9100); k is 2 on the 100 even passes and 3 on the 100 odd passes, which adds 500,
//!   so the total is 1190.
module Conf;

public record RS(s: string, k: int);

public class Program
  public static method Put(s: string, r: RS, b: bool): int
    if b then
      r := new RS(s, 2);
    else
      r := new RS(s, 3);
    end;
    return r.s.Length + r.k;
  end Put;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Put("p" + i.ToString(), new RS("", 0), i mod 2 = 0);
    end for;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
