//! case: s5_1_8808
//! doc: spec
//! section: 5.1
//! title: a ulong argument at ISerializer.WriteInt(long) is rejected, as ulong does not convert to long
//! rule: | `ulong` | `float`, `double`, `decimal` |
//! cites: 5.1, stdlib 2.14
//! expect: reject
//! diagnostic: WriteInt
//! notes: Harvested from rev-m41 (#10768): the rejection beside the signed admit.
module Conf;
import System.Serialization;

public class Program
  public static method Main(): int
    using var j0 := new JsonSerializer();
    var s0: ISerializer := j0;
    var v0: ulong := 5UL;
    s0.WriteInt(v0);
    Console.WriteLine(j0.ToString());
    return 0;
  end Main;
end Program;
