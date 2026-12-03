//! case: s28_9_5401
//! doc: spec
//! section: 28.9
//! title: a callee that stores a string argument in a field leaves it valid for the caller after the call
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.3, 4.6
//! expect: run
//! output: 1380
//! issue: 9992
//! notes: Store(k) assigns k to this.Name and returns k. The caller reads
//!   `h.Store(...).Length` and `h.Name.Length` after the call, so the stored string must
//!   still be valid: each is the length of "q" + i.ToString(), and the sum over i in
//!   0..<200 of 2 * len is 2 * (10*2 + 90*3 + 100*4) = 2 * 690 = 1380.
module P;
class Program
  public Name: string;
  public constructor() this.Name := "init"; end constructor;
  public method Store(k: string): string
    this.Name := k;
    return k;
  end Store;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var h := new Program();
      acc := acc + h.Store("q" + i.ToString()).Length + h.Name.Length;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
