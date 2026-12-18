//! case: s5_1_8806
//! doc: spec
//! section: 5.1
//! title: signed sbyte, short and int values at ISerializer.WriteInt(long) keep their sign
//! rule: | `sbyte` | `short`, `int`, `long`, `float`, `double`, `decimal` |
//! cites: 5.1, stdlib 2.14, stdlib 2.15
//! expect: run
//! output: -5
//!   -7
//!   -9
//! notes: Harvested from rev-m41 (#10768, fix on r30-c1): a signed source sign-extends into the long
//!   parameter on the built-in serializer binder path.
module Conf;
import System.Serialization;

public class Program
  public static method Main(): int
    using var j0 := new JsonSerializer();
    var s0: ISerializer := j0;
    var v0: sbyte := -5;
    s0.WriteInt(v0);
    Console.WriteLine(j0.ToString());
    using var j1 := new JsonSerializer();
    var s1: ISerializer := j1;
    var v1: short := -7;
    s1.WriteInt(v1);
    Console.WriteLine(j1.ToString());
    using var j2 := new JsonSerializer();
    var s2: ISerializer := j2;
    var v2: int := -9;
    s2.WriteInt(v2);
    Console.WriteLine(j2.ToString());
    return 0;
  end Main;
end Program;
