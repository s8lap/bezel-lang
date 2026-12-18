//! case: s5_1_8809
//! doc: spec
//! section: 5.1
//! title: an int argument at ISerializer.WriteUInt(ulong) is rejected, as int does not convert to ulong
//! rule: | `int` | `long`, `float`, `double`, `decimal` |
//! cites: 5.1, stdlib 2.14
//! expect: reject
//! diagnostic: WriteUInt
//! notes: Harvested from rev-m41 (#10768): the non-constant int variable at the unsigned member.
module Conf;
import System.Serialization;

public class Program
  public static method Main(): int
    using var j0 := new JsonSerializer();
    var s0: ISerializer := j0;
    var v0: int := 5;
    s0.WriteUInt(v0);
    Console.WriteLine(j0.ToString());
    return 0;
  end Main;
end Program;
