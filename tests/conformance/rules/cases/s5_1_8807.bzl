//! case: s5_1_8807
//! doc: spec
//! section: 5.1
//! title: unsigned byte, ushort and uint values at ISerializer.WriteUInt(ulong) keep their value
//! rule: | `uint` | `long`, `ulong`, `float`, `double`, `decimal` |
//! cites: 5.1, stdlib 2.14, stdlib 2.15
//! expect: run
//! output: 200
//!   60000
//!   4000000000
//! notes: Harvested from rev-m41 (#10768): an unsigned source zero-extends into the ulong parameter on the
//!   binder path.
module Conf;
import System.Serialization;

public class Program
  public static method Main(): int
    using var j0 := new JsonSerializer();
    var s0: ISerializer := j0;
    var v0: byte := 200;
    s0.WriteUInt(v0);
    Console.WriteLine(j0.ToString());
    using var j1 := new JsonSerializer();
    var s1: ISerializer := j1;
    var v1: ushort := 60000;
    s1.WriteUInt(v1);
    Console.WriteLine(j1.ToString());
    using var j2 := new JsonSerializer();
    var s2: ISerializer := j2;
    var v2: uint := 4000000000;
    s2.WriteUInt(v2);
    Console.WriteLine(j2.ToString());
    return 0;
  end Main;
end Program;
