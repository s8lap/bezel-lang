//! case: s28_9_9931
//! doc: spec
//! section: 28.9
//! title: strings stored from a Dictionary key view into a longer-lived object survive the dictionary
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 4.8
//! expect: run
//! output: alpha0
//!   alpha50
//!   alpha100
//!   alpha150
//!   alpha199
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe n9). Only the key alpha<j> is longer
//!   than 4 (beta has 4). The array takes it for j = 0, 50, 100, 150; the object ends holding alpha199.
//!   The strings are copies of runtime-managed values (28.9) and outlive the dictionary that was
//!   replaced.
module Conf;

public class Bag
  public last: string := "";
end Bag;

public class Program
  public static method Main(): int
    using var keep := new Array<string>();
    using var bag := new Bag();
    for var j in 0 ..< 200 do
      var d := new Dictionary<string, int>();
      d["alpha" + j.ToString()] := 1; d["beta"] := 2;
      for var k in d.Keys.Where(lambda(x) => x.Length > 4) do
        if j mod 50 = 0 then keep.Add(k); end if;
        bag.last := k;
      end for;
      d := new Dictionary<string, int>();
    end for;
    for var s in keep do Console.WriteLine(s); end for;
    Console.WriteLine(bag.last);
    return 0;
  end Main;
end Program;
